#include "DetailRenderer.h"
#include "SpawnMap.h"
#include "Style.h"
#include "core/Catalog.h"
#include "core/GameData.h"
#include "core/SearchSchema.h"
#include "core/Settings.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QLocale>
#include <QScreen>
#include <cmath>

namespace wcx::render {

namespace {

QString tr(const char *s) { return QCoreApplication::translate("DetailRenderer", s); }
QString esc(const QString &s) { return s.toHtmlEscaped(); }
QString locale() { return Settings::instance().locale(); }

bool has(const QJsonObject &o, const QString &k) { return o.contains(k) && !o.value(k).isNull(); }
qint64 i64(const QJsonValue &v) { return static_cast<qint64>(v.toDouble()); }
QString num(double v) { return QLocale().toString(v, 'f', std::fmod(v, 1.0) == 0 ? 0 : 2); }

QString page(const QString &body) {
    return QStringLiteral("<html><head><style>%1</style></head><body>%2</body></html>").arg(style::detailCss(), body);
}

// Collects the tabs of a page; tabs without content are left out. head (the record's title) is
// repeated on top of every tab that asks for it.
class Tabs {
public:
    explicit Tabs(QString head) : m_head(std::move(head)) {}
    void add(const QString &key, const QString &label, const QString &body, int count = -1, bool withHead = true) {
        if (body.isEmpty())
            return;
        const QString l = count >= 0 ? QStringLiteral("%1 (%2)").arg(label).arg(count) : label;
        m_tabs.append({key, l, page((withHead ? m_head : QString()) + body)});
    }
    void into(DetailPage &p) {
        if (m_tabs.size() == 1)
            p.html = m_tabs.first().html;
        else
            p.tabs = m_tabs;
    }

private:
    QString m_head;
    QList<DetailTab> m_tabs;
};

QString link(const QString &target, const QString &text, const QColor &color = {}) {
    if (color.isValid())
        return QStringLiteral("<a href=\"wcx:%1\"><span style='color:%2'>%3</span></a>")
            .arg(target, color.name(), text);
    return QStringLiteral("<a href=\"wcx:%1\">%2</a>").arg(target, text);
}

// Item link from an embedded item object (may be null) and the id.
QString itemLink(const QJsonObject &item, qint64 id) {
    QString name = schema::displayName(item, locale());
    if (name.isEmpty())
        name = tr("Item #%1").arg(id);
    QColor color;
    if (has(item, "quality"))
        color = game::qualityColor(item.value("quality").toInt());
    return link(QStringLiteral("item/%1").arg(id), esc(name), color);
}

// type: a drop's source_type ("mob", "quest", "profession", "container")
QString sourceLink(const QString &type, const QJsonObject &src) {
    QString name = schema::displayName(src, locale());
    if (name.isEmpty())
        name = src.value("key").toString();
    return link(QStringLiteral("%1/%2").arg(type).arg(i64(src.value("id"))), esc(name));
}

QString facts(const QList<QPair<QString, QString>> &rows) {
    QString h = "<table class='facts'>";
    for (const auto &[label, value] : rows)
        if (!value.isEmpty())
            h += QStringLiteral("<tr><td class='muted'>%1</td><td>%2</td></tr>").arg(esc(label), value);
    return h + "</table>";
}

QString tableHead(const QStringList &cols) {
    QString h = "<table class='grid'><tr>";
    for (const auto &c : cols)
        h += "<th>" + esc(c) + "</th>";
    return h + "</tr>";
}

QString td(const QString &v, bool numeric = false) {
    return numeric ? "<td class='num'>" + v + "</td>" : "<td>" + v + "</td>";
}

QString section(const QString &title, int count = -1) {
    const QString gem = QStringLiteral("<img src='wcxres:gem' width='12' height='12'>&nbsp;&nbsp;");
    return count >= 0 ? QStringLiteral("<h2>%1%2 <span class='muted'>(%3)</span></h2>").arg(gem, esc(title)).arg(count)
                      : QStringLiteral("<h2>%1%2</h2>").arg(gem, esc(title));
}

QString ornamentImg() { return QStringLiteral("<p><img src='wcxres:ornament' width='560' height='14'></p>"); }

QString capitalize(QString s) {
    if (!s.isEmpty())
        s[0] = s[0].toUpper();
    return s;
}

QString pct(double v) { return QLocale().toString(v * 100, 'f', v < 0.01 ? 2 : 1) + "%"; }

// Rate with its 95% Wilson interval and sample size; never a bare percentage.
QStringList rateCells(const QJsonObject &drop) {
    const QJsonObject r = drop.value("drop_rate").toObject();
    const qint64 samples = i64(drop.value("samples"));
    if (drop.value("is_quest_item").toBool() && samples == 0)
        return {td("<span class='muted'>" + tr("drops (no rate yet)") + "</span>"), td(""), td("–", true)};
    QString rate = pct(r.value("rate").toDouble());
    if (samples < 20)
        rate = "<span class='warn' title='few samples'>" + rate + "</span>";
    const QString ci = QStringLiteral("<span class='muted'>%1 – %2</span>")
                           .arg(pct(r.value("low").toDouble()), pct(r.value("high").toDouble()));
    return {td(rate, true), td(ci, true), td(QLocale().toString(samples), true)};
}

QString avgQty(const QJsonObject &drop) {
    const double dropped = drop.value("dropped").toDouble();
    if (dropped <= 0)
        return {};
    const double q = drop.value("quantity").toDouble() / dropped;
    return QLocale().toString(q, 'f', q == std::floor(q) ? 0 : 1);
}

QString spawnsSection(const QJsonArray &spawns, const QJsonArray &zones, QHash<QUrl, QImage> &images,
                      const QString &title = {}, const QString &mapPrefix = QStringLiteral("wcxmap")) {
    if (spawns.isEmpty() && zones.isEmpty())
        return {};
    QString h = section(title.isEmpty() ? tr("Locations") : title);
    const auto groups = groupSpawns(spawns);
    const qreal dpr = qApp && qApp->primaryScreen() ? qApp->primaryScreen()->devicePixelRatio() : 1.0;
    int shown = 0;
    for (const auto &[mapId, points] : groups) {
        if (++shown > 6) {
            h += "<p class='muted'>" + tr("…and %1 more maps").arg(groups.size() - 6) + "</p>";
            break;
        }
        int total = 0;
        for (const auto &p : points)
            total += p.count;
        const QUrl url(QStringLiteral("%1:%2-%3").arg(mapPrefix).arg(mapId).arg(shown));
        images.insert(url, renderSpawnMap(points, QSize(360, 240), style::isDark(), dpr));
        QList<SpawnPoint> top = points;
        std::sort(top.begin(), top.end(), [](const auto &a, const auto &b) { return a.count > b.count; });
        QStringList coords;
        for (int i = 0; i < top.size() && i < 8; ++i)
            coords << QStringLiteral("%1, %2 <span class='muted'>×%3</span>")
                          .arg(top[i].x)
                          .arg(top[i].y)
                          .arg(top[i].count);
        h += QStringLiteral("<p><b>%1</b> <span class='muted'>(%2 records, %3 positions)</span></p>"
                            "<table><tr><td><img src='%4' width='360' height='240'></td>"
                            "<td style='padding-left:12px; vertical-align:top'>%5</td></tr></table>")
                 .arg(esc(game::mapName(mapId)))
                 .arg(total)
                 .arg(points.size())
                 .arg(url.toString(), coords.join("<br>"));
    }
    if (!zones.isEmpty()) {
        QStringList z;
        for (const auto &v : zones) {
            const QJsonObject o = v.toObject();
            const int map = o.value("map_id").toInt();
            z << QStringLiteral("%1 <span class='muted'>×%2</span>")
                     .arg(esc(game::mapName(map)))
                     .arg(o.value("count").toInt());
        }
        h += "<p><span class='muted'>" + tr("Also seen in (no position):") + "</span> " + z.join(", ") + "</p>";
    }
    return h;
}

// Value of a { locale: value } object in the user's language, else English, else any.
QJsonValue localized(const QJsonObject &byLocale) {
    for (const QString &l : {locale(), QStringLiteral("enUS"), QStringLiteral("enGB")})
        if (byLocale.contains(l) && !byLocale.value(l).isNull())
            return byLocale.value(l);
    return byLocale.isEmpty() ? QJsonValue() : byLocale.begin().value();
}

// A record from the downloaded catalog by its id; empty when the catalog does not have it.
QJsonObject catalogRecord(EntityType type, qint64 id) {
    if (!Catalog::instance().isAvailable(schema::entity(type).endpoint))
        return {};
    SearchCriteria c;
    c.values.insert("search", QString::number(id));
    for (const auto &o : Catalog::instance().search(type, c, 50))
        if (i64(o.value("id")) == id)
            return o;
    return {};
}

QString itemLinkById(qint64 id) { return itemLink(catalogRecord(EntityType::Item, id), id); }

QString questLink(qint64 id) {
    QString name = schema::displayName(catalogRecord(EntityType::Quest, id), locale());
    return link(QStringLiteral("quest/%1").arg(id), esc(name.isEmpty() ? tr("Quest %1").arg(id) : name));
}

QString spellLink(qint64 id) {
    QString name = schema::displayName(catalogRecord(EntityType::Spell, id), locale());
    return link(QStringLiteral("spell/%1").arg(id), esc(name.isEmpty() ? tr("Spell %1").arg(id) : name));
}

QString npcLink(qint64 npcId) {
    const QString key = QString::number(npcId);
    for (const auto &o : [&] {
             if (!Catalog::instance().isAvailable(schema::entity(EntityType::Npc).endpoint))
                 return QList<QJsonObject>();
             SearchCriteria c;
             c.values.insert("search", key);
             return Catalog::instance().search(EntityType::Npc, c, 50);
         }())
        if (o.value("key").toString() == key && !o.value("name").toString().isEmpty())
            return link("npckey/" + key, esc(o.value("name").toString()));
    return link("npckey/" + key, tr("NPC %1").arg(npcId));
}

// How killing or turning in the source changes the standing with factions.
QString reputationSection(const QJsonArray &changes, bool quest) {
    if (changes.isEmpty())
        return {};
    QString h = section(tr("Reputation"), static_cast<int>(changes.size())) +
                tableHead({tr("Faction"), quest ? tr("Per turn-in") : tr("Per kill"), tr("Changes"), tr("Total")});
    for (const auto &v : changes) {
        const QJsonObject r = v.toObject();
        const double n = r.value("changes").toDouble();
        const double total = r.value("total").toDouble();
        const auto signedNum = [](double x) {
            QString t = num(std::abs(x) < 0.005 ? 0 : x);
            if (x > 0)
                return "<span class='good'>+" + t + "</span>";
            if (x < 0)
                return "<span class='warn'>" + t + "</span>";
            return t;
        };
        h += "<tr>" + td(esc(game::factionName(r.value("faction_id").toInt()))) +
             td(n > 0 ? signedNum(std::round(total / n * 100) / 100) : QString(), true) +
             td(QLocale().toString(i64(r.value("changes"))), true) + td(signedNum(total), true) + "</tr>";
    }
    return h + "</table>";
}

// Quest objective kills: which NPC advanced which objective of which quest. forQuest: the quest page
// (rows name the NPCs), otherwise the NPC page (rows name the quests).
QString objectiveKillsTable(const QJsonArray &kills, bool forQuest, const QStringList &objectiveTexts = {}) {
    QString h = tableHead({forQuest ? tr("NPC") : tr("Quest"), tr("Objective"), tr("Kills")});
    for (const auto &v : kills) {
        const QJsonObject k = v.toObject();
        const int obj = k.value("objective").toInt();
        QString objective = QString::number(obj);
        if (obj >= 1 && obj <= objectiveTexts.size() && !objectiveTexts[obj - 1].isEmpty())
            objective = esc(objectiveTexts[obj - 1]);
        h += "<tr>" +
             td(forQuest ? npcLink(i64(k.value("npc_id"))) : questLink(i64(k.value("quest_id")))) +
             td(objective) + td(QLocale().toString(i64(k.value("kills"))), true) + "</tr>";
    }
    return h + "</table>";
}

// { "<mapId>": { "<cell>": count } } with cell = x * 100 + y, as spawn points.
QJsonArray spotsAsSpawns(const QJsonObject &spots) {
    QJsonArray out;
    for (auto m = spots.begin(); m != spots.end(); ++m) {
        const QJsonObject cells = m.value().toObject();
        for (auto c = cells.begin(); c != cells.end(); ++c) {
            const int cell = c.key().toInt();
            out.append(QJsonObject{{"map_id", m.key().toInt()},
                                   {"x", cell / 100},
                                   {"y", cell % 100},
                                   {"count", c.value().toInt()}});
        }
    }
    return out;
}

QString localizedNamesSection(const QJsonArray &names) {
    if (names.isEmpty())
        return {};
    QString h = section(tr("Other languages")) + tableHead({tr("Locale"), tr("Name")});
    for (const auto &v : names) {
        const QJsonObject o = v.toObject();
        h += "<tr>" + td(esc(o.value("locale").toString())) + td(esc(o.value("name").toString())) + "</tr>";
    }
    return h + "</table>";
}

QString itemCosts(const QJsonObject &costs) {
    QStringList parts;
    for (auto it = costs.begin(); it != costs.end(); ++it)
        parts << QStringLiteral("%1× %2").arg(it.value().toInt()).arg(itemLinkById(it.key().toLongLong()));
    return parts.join(", ");
}

QString recipeReagents(const QJsonArray &reagents) {
    QStringList parts;
    for (const auto &v : reagents) {
        const QJsonObject r = v.toObject();
        parts << QStringLiteral("%1× %2")
                     .arg(r.value("count").toInt())
                     .arg(itemLink(r.value("item").toObject(), i64(r.value("item_id"))));
    }
    return parts.join("<br>");
}

QString made(const QJsonObject &recipe) {
    const int a = recipe.value("made_min").toInt(1);
    const int b = recipe.value("made_max").toInt(1);
    return a == b ? QString::number(a) : QStringLiteral("%1–%2").arg(a).arg(b);
}

QString header(const QString &name, const QColor &color, const QString &sub) {
    const QString n =
        color.isValid() ? QStringLiteral("<span style='color:%1'>%2</span>").arg(color.name(), esc(name)) : esc(name);
    return QStringLiteral("<h1>%1</h1><div class='sub'>%2</div>").arg(n, sub) + ornamentImg();
}

// Slot as the tooltip names it (the search labels tell robes and wands apart, the game does not).
QString tooltipSlot(const QString &inv) {
    static const QHash<QString, QString> game{{"INVTYPE_ROBE", "Chest"},
                                              {"INVTYPE_SHIELD", "Off Hand"},
                                              {"INVTYPE_RANGEDRIGHT", "Ranged"},
                                              {"INVTYPE_BAG", ""},
                                              {"INVTYPE_QUIVER", ""}};
    if (game.contains(inv))
        return tr(game.value(inv).toUtf8().constData());
    return game::equipSlotLabel(inv);
}

// Right side of the slot line: the armor type or weapon kind, nothing for rings, cloaks, trinkets.
QString tooltipSubclass(const QJsonObject &it) {
    if (!has(it, "class_id") || !has(it, "subclass_id"))
        return {};
    const int cls = it.value("class_id").toInt();
    const int sub = it.value("subclass_id").toInt();
    if (cls == 4 && sub == 0) // Miscellaneous armor
        return {};
    if (cls != 2 && cls != 4)
        return {};
    return game::itemSubclassName(cls, sub);
}

// The item as the game's tooltip shows it: near-black box, the game's colors, in both themes.
QString itemTooltip(const QJsonObject &it, const QString &name, int quality) {
    namespace tt = style::tooltip;
    const auto line = [](const QString &html, const QColor &c = tt::white) {
        return QStringLiteral("<tr><td colspan='2' style='color:%1'>%2</td></tr>").arg(c.name(), html);
    };
    const auto split = [](const QString &l, const QString &r) {
        return QStringLiteral(
                   "<tr><td style='color:#ffffff'>%1</td><td align='right' style='color:#ffffff'>%2</td></tr>")
            .arg(l, r);
    };
    QString rows;
    rows += QStringLiteral("<tr><td colspan='2' style='color:%1; font-size:13.5pt'>%2</td></tr>")
                .arg(tt::quality(quality).name(), esc(name));
    if (has(it, "item_level") && it.value("item_level").toInt() > 0)
        rows += line(tr("Item Level %1").arg(it.value("item_level").toInt()), tt::yellow);
    if (has(it, "bind_type") && it.value("bind_type").toInt() > 0)
        rows += line(esc(game::bindTypeName(it.value("bind_type").toInt())));
    if (has(it, "max_equipped"))
        rows += line(it.value("max_equipped").toInt() <= 1
                         ? tr("Unique")
                         : tr("Unique-Equipped (%1)").arg(it.value("max_equipped").toInt()));
    const QString slot = tooltipSlot(it.value("equip_slot").toString());
    if (!slot.isEmpty())
        rows += split(esc(slot), esc(tooltipSubclass(it)));
    if (has(it, "damage_min") || has(it, "damage_max")) {
        const double speed = it.value("weapon_speed").toDouble() / 1000.0;
        rows += split(tr("%1 – %2 Damage").arg(i64(it.value("damage_min"))).arg(i64(it.value("damage_max"))),
                      speed > 0 ? tr("Speed %1").arg(QLocale().toString(speed, 'f', 2)) : QString());
        if (speed > 0) {
            const double dps = (it.value("damage_min").toDouble() + it.value("damage_max").toDouble()) / 2.0 / speed;
            rows += line(tr("(%1 damage per second)").arg(QLocale().toString(dps, 'f', 1)));
        }
    }
    const QJsonObject stats = it.value("stats").toObject();
    if (stats.contains("RESISTANCE0_NAME"))
        rows += line(tr("%1 Armor").arg(num(stats.value("RESISTANCE0_NAME").toDouble())));
    // base attributes and resistances in white, everything else as a green equip line, like the game
    static const QStringList white{"ITEM_MOD_STAMINA_SHORT", "ITEM_MOD_STRENGTH_SHORT", "ITEM_MOD_AGILITY_SHORT",
                                   "ITEM_MOD_INTELLECT_SHORT", "ITEM_MOD_SPIRIT_SHORT"};
    QStringList green;
    for (auto s = stats.begin(); s != stats.end(); ++s) {
        if (s.key() == "RESISTANCE0_NAME" || s.key() == "ITEM_MOD_DAMAGE_PER_SECOND_SHORT")
            continue;
        const double v = s.value().toDouble();
        const QString text = QStringLiteral("%1%2 %3").arg(v >= 0 ? QStringLiteral("+") : QString(), num(v),
                                                           esc(game::statLabel(s.key())));
        if (white.contains(s.key()) || s.key().startsWith("RESISTANCE"))
            rows += line(text);
        else
            green << tr("Equip: %1").arg(text);
    }
    if (has(it, "durability") && it.value("durability").toInt() > 0)
        rows += line(tr("Durability %1 / %1").arg(it.value("durability").toInt()));
    // the tooltip's own requirement lines (level, skill, class, reputation) when uploaded
    const QJsonArray reqs = localized(it.value("requirements").toObject()).toArray();
    const int reqLevel = it.value("required_level").toInt();
    bool levelShown = false;
    for (const auto &r : reqs) {
        const QString t = r.toString();
        levelShown = levelShown || (reqLevel > 1 && t.contains(QString::number(reqLevel)));
        rows += line(esc(t));
    }
    if (reqLevel > 1 && !levelShown)
        rows += line(tr("Requires Level %1").arg(reqLevel));
    for (const auto &g : std::as_const(green))
        rows += line(g, tt::green);
    const QJsonObject effects = it.value("effects").toObject();
    if (!effects.isEmpty()) {
        QJsonArray list = effects.value(locale()).toArray();
        if (list.isEmpty())
            list = effects.value("enUS").toArray();
        if (list.isEmpty())
            list = effects.begin().value().toArray();
        static const QHash<QString, QString> trigger{
            {"use", "Use"}, {"equip", "Equip"}, {"proc", "Chance on hit"}, {"learn", "Use"}};
        for (const auto &e : std::as_const(list)) {
            const QJsonArray pair = e.toArray();
            QString text = pair.at(1).toString();
            const QString t = trigger.value(pair.at(0).toString(), capitalize(pair.at(0).toString()));
            if (!text.contains(':'))
                text = t + ": " + text;
            rows += line(esc(text), tt::green);
        }
    }
    if (has(it, "sell_price") && it.value("sell_price").toDouble() > 0)
        rows += line(tr("Sell Price: %1").arg(style::moneyHtml(i64(it.value("sell_price")), true)));
    // one bordered cell holds a borderless table of lines: Qt draws a table's border on every cell
    return QStringLiteral("<table border='1' cellspacing='0' cellpadding='9' bgcolor='%1' "
                          "style='border-color:%2; border-style:solid; border-collapse:collapse; background-color:%1'>"
                          "<tr><td bgcolor='%1' style='background-color:%1'>"
                          "<table border='0' cellspacing='0' cellpadding='0' width='320' "
                          "style=\"font-family:'Open Sans','Noto Sans','Segoe UI',sans-serif; font-size:10.5pt\">"
                          "%3</table></td></tr></table>")
        .arg(tt::background.name(), tt::border.name(), rows);
}

// The set the item belongs to: its pieces and bonuses.
QString itemSetSection(const QJsonObject &it, const QJsonObject &set, qint64 id) {
    if (set.isEmpty())
        return {};
    QString h;
    QString setName = schema::displayName(set, locale());
    if (setName.isEmpty())
        setName = tr("Item set %1").arg(i64(set.value("id")));
    const QJsonArray pieces = set.value("pieces").toArray();
    h += section(tr("Set: %1").arg(setName), static_cast<int>(pieces.size()));
    if (has(set, "item_level"))
        h += "<p class='muted'>" + tr("Item level %1").arg(set.value("item_level").toInt()) + "</p>";
    QStringList names;
    for (const auto &v : pieces) {
        const qint64 pid = i64(v);
        names << (pid == id ? "<b>" + itemLink(it, pid) + "</b>" : itemLinkById(pid));
    }
    if (!names.isEmpty())
        h += "<p>" + names.join("<br>") + "</p>";
    const QJsonArray bonuses = set.value("bonuses").toArray();
    for (const auto &v : bonuses) {
        const QJsonObject b = v.toObject();
        QString text = localized(b.value("tx").toObject()).toString();
        if (text.isEmpty() && has(b, "s"))
            text = spellLink(i64(b.value("s")));
        else
            text = esc(text);
        const QString pieceCount = has(b, "p") ? QStringLiteral("(%1) ").arg(b.value("p").toInt()) : QString();
        h += "<p class='good'>" + pieceCount + tr("Set: %1").arg(text) + "</p>";
    }
    return h;
}

// Random suffixes ("of the Bear") and how often each one was looted.
QString suffixSection(const QJsonObject &it, const QString &name) {
    const QJsonObject suffixDrops = it.value("suffix_drops").toObject();
    if (suffixDrops.isEmpty())
        return {};
    QString h;
    const QJsonObject suffixNames = localized(it.value("suffix_names").toObject()).toObject();
    QList<QPair<QString, double>> list;
    double total = 0;
    for (auto s = suffixDrops.begin(); s != suffixDrops.end(); ++s) {
        list.append({s.key(), s.value().toDouble()});
        total += s.value().toDouble();
    }
    std::sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
    h += section(tr("Random enchantments"), static_cast<int>(list.size())) +
         tableHead({tr("Suffix"), tr("Looted"), tr("Share")});
    for (const auto &[sid, n] : list) {
        QString sname = suffixNames.value(sid).toString();
        if (sname.isEmpty())
            sname = tr("Suffix %1").arg(sid);
        h += "<tr>" + td(esc(name + " " + sname)) + td(QLocale().toString(static_cast<qint64>(n)), true) +
             td(total > 0 ? pct(n / total) : QString(), true) + "</tr>";
    }
    h += "</table>";
    return h;
}

} // namespace

DetailPage item(const QJsonObject &it) {
    DetailPage p;
    const qint64 id = i64(it.value("id"));
    QString name = schema::displayName(it, locale());
    if (name.isEmpty())
        name = tr("Item #%1").arg(id);
    p.title = name;
    const int quality = it.value("quality").toInt(-1);

    const QColor qcolor = quality >= 0 ? game::qualityColor(quality) : QColor();
    Tabs tabs(header(name, qcolor, esc(tr("Item %1").arg(id))));
    QString h = itemTooltip(it, name, quality);

    // what the tooltip does not show
    QList<QPair<QString, QString>> rows;
    rows.append({tr("Item id"), QString::number(id)});
    if (has(it, "class_id"))
        rows.append({tr("Type"), esc(game::itemTypeName(it.value("class_id").toInt(),
                                                        has(it, "subclass_id") ? it.value("subclass_id").toInt() : -1))});
    if (has(it, "stack_size") && it.value("stack_size").toInt() > 1)
        rows.append({tr("Stack size"), QString::number(it.value("stack_size").toInt())});
    const QJsonObject set = it.value("item_set").toObject();
    if (has(it, "item_set_id")) {
        const QString setName = schema::displayName(set, locale());
        rows.append({tr("Item set"), setName.isEmpty() ? QString::number(i64(it.value("item_set_id")))
                                                       : QStringLiteral("%1 <span class='muted'>(%2)</span>")
                                                             .arg(esc(setName))
                                                             .arg(i64(it.value("item_set_id")))});
    }
    if (has(it, "use_spell") && it.value("use_spell").isObject()) {
        const QJsonObject sp = it.value("use_spell").toObject();
        const QString sn = sp.value("name").toString();
        rows.append({tr("Use spell"),
                     link(QStringLiteral("spell/%1").arg(i64(sp.value("id"))), esc(sn.isEmpty() ? tr("Spell") : sn))});
    } else if (has(it, "use_spell_id")) {
        rows.append({tr("Use spell"), link(QStringLiteral("spell/%1").arg(i64(it.value("use_spell_id"))),
                                           tr("Spell %1").arg(i64(it.value("use_spell_id"))))});
    }
    h += "<p></p>" + facts(rows);

    h += itemSetSection(it, set, id) + suffixSection(it, name);
    if (!it.value("has_facts").toBool(true))
        h += "<p class='muted'>" +
             tr("No item details have been uploaded yet. The item is known from drops, vendors or recipes.") + "</p>";
    const QString overview = h;

    h.clear();
    const QJsonArray drops = it.value("drops").toArray();
    if (!drops.isEmpty()) {
        h += section(tr("Dropped by"), drops.size()) +
             tableHead({tr("Source"), tr("Kind"), tr("Rate"), tr("95% interval"), tr("Samples"), tr("Avg. qty")});
        for (const auto &v : drops) {
            const QJsonObject d = v.toObject();
            const QJsonObject src = d.value("source").toObject();
            const QString type = d.value("source_type").toString();
            QString kind = game::lootKindLabel(type == "mob" || type == "quest" ? type : src.value("kind").toString());
            if (d.value("is_choice").toBool())
                kind += " " + tr("(choice)");
            h += "<tr>" + td(sourceLink(type, src)) + td(esc(kind)) + rateCells(d).join("") + td(avgQty(d), true) +
                 "</tr>";
        }
        h += "</table>";
    }

    const QJsonArray offers = it.value("vendor_offers").toArray();
    if (!offers.isEmpty()) {
        h += section(tr("Sold by"), offers.size()) +
             tableHead({tr("Vendor"), tr("Price"), tr("Other costs"), tr("Stack"), tr("Stock")});
        for (const auto &v : offers) {
            const QJsonObject o = v.toObject();
            const QJsonObject vendor = o.value("vendor").toObject();
            QString vname = vendor.value("name").toString();
            if (vname.isEmpty())
                vname = tr("Vendor %1").arg(i64(o.value("vendor_id")));
            h += "<tr>" + td(link(QStringLiteral("vendor/%1").arg(i64(o.value("vendor_id"))), esc(vname))) +
                 td(o.value("price").toDouble() > 0 ? style::moneyHtml(i64(o.value("price"))) : QString(), true) +
                 td(itemCosts(o.value("costs").toObject())) +
                 td(QString::number(o.value("stack_size").toInt(1)), true) +
                 td(o.value("is_limited").toBool() ? tr("Limited") : QString()) + "</tr>";
        }
        h += "</table>";
    }

    const QJsonArray created = it.value("created_by").toArray();
    if (!created.isEmpty()) {
        h += section(tr("Created by"), created.size()) +
             tableHead({tr("Recipe"), tr("Profession"), tr("Reagents"), tr("Made")});
        for (const auto &v : created) {
            const QJsonObject r = v.toObject();
            QString rname = r.value("spell").toObject().value("name").toString();
            if (rname.isEmpty())
                rname = tr("Recipe %1").arg(r.value("key").toString());
            h += "<tr>" + td(link(QStringLiteral("recipe/%1").arg(i64(r.value("id"))), esc(rname))) +
                 td(esc(game::professionLabel(r.value("profession").toString()))) +
                 td(recipeReagents(r.value("reagents").toArray())) + td(made(r), true) + "</tr>";
        }
        h += "</table>";
    }

    const QString sources = h;

    h.clear();
    const QJsonArray uses = it.value("reagent_uses").toArray();
    if (!uses.isEmpty()) {
        h += section(tr("Used to make"), uses.size()) +
             tableHead({tr("Creates"), tr("Profession"), tr("Needed"), tr("Recipe")});
        for (const auto &v : uses) {
            const QJsonObject ru = v.toObject();
            const QJsonObject r = ru.value("recipe").toObject();
            const QString product =
                has(r, "item_id") ? itemLink(r.value("item").toObject(), i64(r.value("item_id")))
                                  : esc(r.value("spell").toObject().value("name").toString(r.value("key").toString()));
            h += "<tr>" + td(product) + td(esc(game::professionLabel(r.value("profession").toString()))) +
                 td(QString::number(ru.value("count").toInt()), true) +
                 td(link(QStringLiteral("recipe/%1").arg(i64(ru.value("recipe_id"))), tr("open"))) + "</tr>";
        }
        h += "</table>";
    }

    const QString usedIn = h;

    h.clear();
    const QJsonArray market = it.value("market_prices").toArray();
    if (!market.isEmpty()) {
        h += section(tr("Auction house")) + tableHead({tr("Realm"), tr("Faction"), tr("Min"), tr("Median"), tr("Mean"),
                                                       tr("Max"), tr("Qty"), tr("Scanned")});
        for (const auto &v : market) {
            const QJsonObject m = v.toObject();
            const QDateTime at = QDateTime::fromString(m.value("scanned_at").toString(), Qt::ISODate);
            h += "<tr>" + td(esc(m.value("realm").toString())) + td(esc(m.value("faction").toString())) +
                 td(style::moneyHtml(i64(m.value("min"))), true) + td(style::moneyHtml(i64(m.value("median"))), true) +
                 td(style::moneyHtml(i64(m.value("mean"))), true) + td(style::moneyHtml(i64(m.value("max"))), true) +
                 td(QLocale().toString(i64(m.value("quantity"))), true) +
                 td("<span class='muted'>" + QLocale().toString(at.toLocalTime(), QLocale::ShortFormat) + "</span>") +
                 "</tr>";
        }
        h += "</table>";
    }

    const QJsonArray history = it.value("price_history").toArray();
    if (!history.isEmpty()) {
        h += section(tr("Price history (30 days)")) +
             tableHead({tr("Day"), tr("Realm"), tr("Median"), tr("Min"), tr("Max"), tr("Qty"), tr("Scans")});
        for (const auto &v : history) {
            const QJsonObject d = v.toObject();
            h += "<tr>" + td(esc(d.value("day").toString())) +
                 td(esc(d.value("realm").toString() + " " + d.value("faction").toString())) +
                 td(style::moneyHtml(i64(d.value("median"))), true) + td(style::moneyHtml(i64(d.value("min"))), true) +
                 td(style::moneyHtml(i64(d.value("max"))), true) +
                 td(QLocale().toString(i64(d.value("quantity"))), true) +
                 td(QString::number(d.value("scans").toInt()), true) + "</tr>";
        }
        h += "</table>";
    }

    const QString marketHtml = h;

    QString sourcesHtml = sources;
    if (sourcesHtml.isEmpty())
        sourcesHtml = "<p class='muted'>" + tr("No known source for this item yet.") + "</p>";
    tabs.add("overview", tr("Overview"), overview, -1, false);
    tabs.add("sources", tr("Sources"), sourcesHtml, static_cast<int>(drops.size() + offers.size() + created.size()));
    tabs.add("usedin", tr("Used to make"), usedIn, static_cast<int>(uses.size()));
    tabs.add("market", tr("Market"), marketHtml);
    tabs.into(p);
    return p;
}

DetailPage lootSource(const QString &type, const QJsonObject &s) {
    DetailPage p;
    const QString kind = type == "mob" || type == "quest" ? type : s.value("kind").toString();
    const QString key = s.value("key").toString();
    const bool quest = type == "quest";
    QString name = schema::displayName(s, locale());
    if (name.isEmpty())
        name = key;
    p.title = name;

    QStringList sub{game::lootKindLabel(kind), key};
    if (has(s, "level_min")) {
        const int a = s.value("level_min").toInt();
        const int b = s.value("level_max").toInt(a);
        sub << (a == b ? tr("Level %1").arg(a) : tr("Level %1–%2").arg(a).arg(b));
    }
    if (has(s, "classification"))
        sub << capitalize(s.value("classification").toString());
    Tabs tabs(header(name, {}, esc(sub.join(" · "))));
    QString h;

    const qint64 samples = i64(s.value("samples"));
    QList<QPair<QString, QString>> rows;
    QString attempts = tr("Attempts");
    if (type == "mob")
        attempts = tr("Corpses looted");
    else if (quest)
        attempts = tr("Turn-ins");
    rows.append({attempts, QLocale().toString(samples)});
    if (samples > 0 && s.value("money").toDouble() > 0)
        rows.append({quest ? tr("Money per turn-in") : tr("Average coin"),
                     style::moneyHtml(std::llround(s.value("money").toDouble() / samples))});
    if (has(s, "coin_attempts") && s.value("coin_attempts").toDouble() > 0)
        rows.append(
            {tr("Coin chance"), QStringLiteral("%1 <span class='muted'>(%2 of %3)</span>")
                                    .arg(pct(s.value("coin_drops").toDouble() / s.value("coin_attempts").toDouble()))
                                    .arg(i64(s.value("coin_drops")))
                                    .arg(i64(s.value("coin_attempts")))});
    if (has(s, "coin_min") || has(s, "coin_max"))
        rows.append({tr("Coin range"),
                     style::moneyHtml(i64(s.value("coin_min"))) + " – " + style::moneyHtml(i64(s.value("coin_max")))});
    if (quest) {
        if (has(s, "repeats"))
            rows.append({tr("Repeats"), capitalize(s.value("repeats").toString())});
        auto npcRef = [](const QString &k) {
            return k.startsWith("go:") ? link("npckey/" + k, tr("Object %1").arg(k.mid(3)))
                                       : link("npckey/" + k, tr("NPC %1").arg(k));
        };
        if (has(s, "giver"))
            rows.append({tr("Quest giver"), npcRef(s.value("giver").toString())});
        if (has(s, "turn_in"))
            rows.append({tr("Turn in at"), npcRef(s.value("turn_in").toString())});
        if (has(s, "start_item_id"))
            rows.append({tr("Started by"), itemLink({}, i64(s.value("start_item_id")))});
        const QJsonObject req = s.value("required_items").toObject();
        if (!req.isEmpty())
            rows.append({tr("Requires"), itemCosts(req)});
        // facts from the players' quest logs
        QStringList kindParts;
        if (has(s, "tag"))
            kindParts << esc(s.value("tag").toString());
        if (s.value("is_elite").toBool())
            kindParts << tr("Elite");
        if (has(s, "group_size") && s.value("group_size").toInt() > 1)
            kindParts << tr("Group of %1").arg(s.value("group_size").toInt());
        if (!kindParts.isEmpty())
            rows.append({tr("Kind"), kindParts.join(", ")});
        if (has(s, "difficulty_level"))
            rows.append({tr("Difficulty level"), QString::number(s.value("difficulty_level").toInt())});
        if (has(s, "time_limit") && s.value("time_limit").toInt() > 0) {
            const int t = s.value("time_limit").toInt();
            rows.append({tr("Time limit"), t >= 3600 ? tr("%1 h %2 min").arg(t / 3600).arg(t % 3600 / 60)
                                                     : tr("%1 min %2 s").arg(t / 60).arg(t % 60)});
        }
        if (has(s, "required_money") && s.value("required_money").toDouble() > 0)
            rows.append({tr("Costs"), style::moneyHtml(i64(s.value("required_money")))});
        if (has(s, "xp")) {
            QString xp = QLocale().toString(i64(s.value("xp")));
            if (has(s, "xp_level"))
                xp += " <span class='muted'>" + tr("(seen at level %1)").arg(s.value("xp_level").toInt()) + "</span>";
            rows.append({tr("Experience"), xp});
        }
        if (has(s, "reward_money") && s.value("reward_money").toDouble() > 0)
            rows.append({tr("Reward money"), style::moneyHtml(i64(s.value("reward_money"))) +
                                                 " <span class='muted'>" + tr("(quest log)") + "</span>"});
        QStringList spells;
        for (const auto range = s.value("reward_spells").toArray(); const auto &v : range)
            spells << spellLink(i64(v));
        if (!spells.isEmpty())
            rows.append({tr("Teaches"), spells.join(", ")});
        const QJsonObject currencies = s.value("reward_currencies").toObject();
        QStringList cur;
        for (auto c = currencies.begin(); c != currencies.end(); ++c)
            cur << tr("%1× currency %2").arg(c.value().toInt()).arg(c.key());
        if (!cur.isEmpty())
            rows.append({tr("Currencies"), cur.join(", ")});
        if (samples == 0)
            rows.append({QString(), "<span class='muted'>" +
                                        tr("Known from quest logs only: nobody has turned it in yet.") + "</span>"});
    } else if (type == "mob" && !key.contains(':')) {
        rows.append({tr("NPC"), link("npckey/" + key, tr("NPC details"))});
    }
    QString overview = facts(rows);

    // quest objectives: the log's lines with their counts, and which NPCs gave kill credit
    QStringList objectiveTexts;
    QJsonObject texts;
    if (quest) {
        texts = localized(s.value("texts").toObject()).toObject();
        for (const auto range = texts.value("ob").toArray(); const auto &v : range)
            objectiveTexts << v.toString();
        const QJsonArray objectives = s.value("objectives").toArray();
        if (!objectives.isEmpty() || !objectiveTexts.isEmpty()) {
            overview += section(tr("Objectives"));
            const qsizetype n = std::max(objectives.size(), objectiveTexts.size());
            overview += "<p>";
            for (qsizetype i = 0; i < n; ++i) {
                const QJsonObject o = objectives.at(i).toObject();
                QString text = i < objectiveTexts.size() ? esc(objectiveTexts[i]) : QString();
                if (text.isEmpty())
                    text = esc(capitalize(o.value("t").toString()));
                if (o.value("n").toInt() > 1)
                    text += QStringLiteral(" <span class='muted'>×%1</span>").arg(o.value("n").toInt());
                overview += QStringLiteral("%1. %2<br>").arg(i + 1).arg(text);
            }
            overview += "</p>";
        }
        const QJsonArray kills = s.value("objective_kills").toArray();
        if (!kills.isEmpty())
            overview += section(tr("Kill credit from"), static_cast<int>(kills.size())) +
                        objectiveKillsTable(kills, true, objectiveTexts);
    }
    tabs.add("overview", tr("Overview"), overview);

    const QJsonArray drops = s.value("drops").toArray();
    if (!drops.isEmpty()) {
        h += section(quest ? tr("Rewards") : tr("Drops"), drops.size()) +
             tableHead({tr("Item"), tr("Rate"), tr("95% interval"), tr("Samples"), tr("Avg. qty"), QString()});
        for (const auto &v : drops) {
            const QJsonObject d = v.toObject();
            QStringList flags;
            if (d.value("is_choice").toBool())
                flags << tr("choice");
            if (d.value("is_quest_item").toBool())
                flags << tr("quest item");
            h += "<tr>" + td(itemLink(d.value("item").toObject(), i64(d.value("item_id")))) + rateCells(d).join("") +
                 td(avgQty(d), true) + td("<span class='muted'>" + flags.join(", ") + "</span>") + "</tr>";
        }
        h += "</table>";
        h += "<p class='sub'>" +
             tr("Rates with few samples (orange) are uncertain; the interval shows the likely range.") + "</p>";
    }
    int rewardCount = static_cast<int>(drops.size());
    if (quest && drops.isEmpty()) {
        // nobody turned it in yet: the rewards the quest log lists
        const auto listed = [&](const QString &key, const QString &title) {
            const QJsonObject items = s.value(key).toObject();
            if (items.isEmpty())
                return;
            rewardCount += static_cast<int>(items.size());
            h += section(title, static_cast<int>(items.size())) + tableHead({tr("Item"), tr("Count")});
            for (auto i = items.begin(); i != items.end(); ++i)
                h += "<tr>" + td(itemLinkById(i.key().toLongLong())) + td(QString::number(i.value().toInt()), true) +
                     "</tr>";
            h += "</table>";
        };
        listed("listed_rewards", tr("Rewards (quest log)"));
        listed("listed_choices", tr("Choose one of (quest log)"));
    }
    tabs.add("drops", quest ? tr("Rewards") : tr("Drops"), h, rewardCount);
    if (quest && !texts.isEmpty()) {
        const auto para = [](const QString &t) {
            return "<p>" + esc(t).replace("$N", "&lt;" + tr("name") + "&gt;").replace("\n", "<br>") + "</p>";
        };
        QString t;
        if (!texts.value("hd").toString().isEmpty())
            t += "<p class='muted'>" + esc(texts.value("hd").toString()) + "</p>";
        const QList<QPair<QString, QString>> parts{{"d", tr("Description")},
                                                   {"o", tr("Objectives")},
                                                   {"p", tr("Progress")},
                                                   {"c", tr("Completion")}};
        for (const auto &[k, title] : parts)
            if (!texts.value(k).toString().isEmpty())
                t += section(title) + para(texts.value(k).toString());
        tabs.add("text", tr("Text"), t);
    }
    tabs.add("reputation", tr("Reputation"), reputationSection(s.value("reputation_changes").toArray(), quest));
    QString locations = spawnsSection(s.value("spawns").toArray(), s.value("zones").toArray(), p.images);
    if (quest)
        locations += spawnsSection(spotsAsSpawns(s.value("start_spots").toObject()), {}, p.images,
                                   tr("Where players accepted it"), QStringLiteral("wcxstart"));
    tabs.add("locations", tr("Locations"), locations);
    tabs.add("languages", tr("Languages"), localizedNamesSection(s.value("localized_names").toArray()));
    tabs.into(p);
    return p;
}

DetailPage npc(const QJsonObject &n) {
    DetailPage p;
    const QString key = n.value("key").toString();
    QString name = n.value("name").toString();
    if (name.isEmpty())
        name = key;
    p.title = name;
    QStringList sub{key.startsWith("go:") ? tr("Object") : tr("NPC"), key};
    Tabs tabs(header(name, {}, esc(sub.join(" · "))));
    QList<QPair<QString, QString>> rows;
    if (has(n, "level_min")) {
        const int a = n.value("level_min").toInt();
        const int b = n.value("level_max").toInt(a);
        rows.append({tr("Level"), a == b ? QString::number(a) : QStringLiteral("%1–%2").arg(a).arg(b)});
    }
    if (has(n, "classification"))
        rows.append({tr("Classification"), capitalize(n.value("classification").toString())});
    if (has(n, "reaction"))
        rows.append({tr("Reaction"), capitalize(n.value("reaction").toString())});
    if (has(n, "creature_type_id")) {
        QString type = esc(game::creatureTypeName(n.value("creature_type_id").toInt()));
        if (has(n, "creature_family_id"))
            type += " · " + esc(game::creatureFamilyName(n.value("creature_family_id").toInt()));
        rows.append({tr("Creature type"), type});
    }
    if (has(n, "last_seen_at")) {
        const QDateTime at = QDateTime::fromString(n.value("last_seen_at").toString(), Qt::ISODate);
        rows.append({tr("Last seen"), QLocale().toString(at.toLocalTime(), QLocale::ShortFormat)});
    }
    const QJsonObject rareZones = n.value("rare_zones").toObject();
    if (!rareZones.isEmpty()) {
        QList<QPair<int, int>> zones;
        for (auto z = rareZones.begin(); z != rareZones.end(); ++z)
            zones.append({z.key().toInt(), z.value().toInt()});
        std::sort(zones.begin(), zones.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
        QStringList z;
        for (const auto &[map, count] : zones)
            z << QStringLiteral("%1 <span class='muted'>×%2</span>").arg(esc(game::mapName(map))).arg(count);
        rows.append({tr("Sighted in"), z.join(", ")});
    }
    QStringList roles;
    QStringList links;
    for (const auto range = n.value("roles").toArray(); const auto &r : range) {
        roles << r.toString();
        if (r.toString() == "vendor" && !key.contains(':'))
            links << link("vendor/" + key, tr("What it sells"));
        if (r.toString() == "trainer" && !key.contains(':'))
            links << link("trainer/" + key, tr("What it teaches"));
    }
    if (!roles.isEmpty())
        rows.append({tr("Roles"), esc(roles.join(", "))});
    if (!key.contains(':'))
        links << link("mobkey/" + key, tr("Loot"));
    rows.append({tr("See also"), links.join(" · ")});
    QString overview = facts(rows);

    // spells seen cast by the creature, most casts first
    const QJsonObject abilities = n.value("abilities").toObject();
    if (!abilities.isEmpty()) {
        QList<QPair<qint64, qint64>> list;
        for (auto a = abilities.begin(); a != abilities.end(); ++a)
            list.append({a.key().toLongLong(), i64(a.value())});
        std::sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
        overview += section(tr("Abilities"), static_cast<int>(list.size())) + tableHead({tr("Spell"), tr("Casts seen")});
        for (const auto &[spellId, casts] : list)
            overview += "<tr>" + td(spellLink(spellId)) + td(QLocale().toString(casts), true) + "</tr>";
        overview += "</table>";
    }
    tabs.add("overview", tr("Overview"), overview);
    const QJsonArray kills = n.value("objective_kills").toArray();
    if (!kills.isEmpty())
        tabs.add("quests", tr("Quest objectives"),
                 section(tr("Killing it advanced"), static_cast<int>(kills.size())) +
                     objectiveKillsTable(kills, false),
                 static_cast<int>(kills.size()));
    tabs.add("locations", tr("Locations"), spawnsSection(n.value("spawns").toArray(), {}, p.images));
    tabs.add("languages", tr("Languages"), localizedNamesSection(n.value("localized_names").toArray()));
    tabs.into(p);
    return p;
}

DetailPage vendor(const QJsonObject &v) {
    DetailPage p;
    const qint64 id = i64(v.value("id"));
    QString name = v.value("name").toString();
    if (name.isEmpty())
        name = tr("Vendor %1").arg(id);
    p.title = name;
    Tabs tabs(
        header(name, {},
               tr("Vendor · NPC %1 · %2").arg(id).arg(link(QStringLiteral("npckey/%1").arg(id), tr("NPC details")))));
    const QJsonArray items = v.value("items").toArray();
    QString h = section(tr("Sells"), items.size()) +
                tableHead({tr("Item"), tr("Price"), tr("Other costs"), tr("Stack"), tr("Stock"), tr("Seen")});
    for (const auto &x : items) {
        const QJsonObject o = x.toObject();
        h += "<tr>" + td(itemLink(o.value("item").toObject(), i64(o.value("item_id")))) +
             td(o.value("price").toDouble() > 0 ? style::moneyHtml(i64(o.value("price"))) : QString(), true) +
             td(itemCosts(o.value("costs").toObject())) + td(QString::number(o.value("stack_size").toInt(1)), true) +
             td(o.value("is_limited").toBool() ? tr("Limited") : QString()) +
             td(QString::number(o.value("seen_count").toInt()), true) + "</tr>";
    }
    h += "</table>";
    tabs.add("sells", tr("Sells"), h, static_cast<int>(items.size()));
    tabs.add("locations", tr("Locations"), spawnsSection(v.value("spawns").toArray(), {}, p.images));
    tabs.add("languages", tr("Languages"), localizedNamesSection(v.value("localized_names").toArray()));
    tabs.into(p);
    return p;
}

DetailPage trainer(const QJsonObject &t) {
    DetailPage p;
    const qint64 id = i64(t.value("id"));
    QString name = t.value("name").toString();
    if (name.isEmpty())
        name = tr("Trainer %1").arg(id);
    p.title = name;
    QString teaches = capitalize(t.value("kind").toString());
    if (has(t, "profession"))
        teaches = game::professionLabel(t.value("profession").toString());
    else if (has(t, "player_class"))
        teaches = game::playerClassLabel(t.value("player_class").toString());
    Tabs tabs(header(name, {},
                     tr("%1 trainer · NPC %2 · %3")
                         .arg(esc(teaches))
                         .arg(id)
                         .arg(link(QStringLiteral("npckey/%1").arg(id), tr("NPC details")))));
    const bool tp = t.value("costs_training_points").toBool();
    const QJsonArray services = t.value("services").toArray();
    QString h = section(tr("Teaches"), services.size()) +
                tableHead({tr("Ability"), tr("Cost"), tr("Level"), tr("Skill"), tr("Creates")});
    for (const auto &x : services) {
        const QJsonObject s = x.toObject();
        QString label = esc(s.value("label").toString());
        if (has(s, "spell_id"))
            label = link(QStringLiteral("spell/%1").arg(i64(s.value("spell_id"))), label);
        QString cost;
        if (has(s, "cost"))
            cost = tp ? tr("%1 TP").arg(i64(s.value("cost"))) : style::moneyHtml(i64(s.value("cost")));
        h += "<tr>" + td(label) + td(cost, true) +
             td(has(s, "required_level") ? QString::number(s.value("required_level").toInt()) : QString(), true) +
             td(has(s, "required_skill") ? QString::number(s.value("required_skill").toInt()) : QString(), true) +
             td(has(s, "item_id") ? itemLink(s.value("item").toObject(), i64(s.value("item_id"))) : QString()) +
             "</tr>";
    }
    h += "</table>";
    tabs.add("teaches", tr("Teaches"), h, static_cast<int>(services.size()));
    tabs.add("locations", tr("Locations"), spawnsSection(t.value("spawns").toArray(), {}, p.images));
    tabs.into(p);
    return p;
}

DetailPage recipe(const QJsonObject &r) {
    DetailPage p;
    const QJsonObject item = r.value("item").toObject();
    QString name = schema::displayName(item, locale());
    if (name.isEmpty())
        name = r.value("spell").toObject().value("name").toString();
    if (name.isEmpty())
        name = r.value("key").toString();
    p.title = name;
    QString h = header(name, has(item, "quality") ? game::qualityColor(item.value("quality").toInt()) : QColor(),
                       esc(tr("%1 recipe").arg(game::professionLabel(r.value("profession").toString()))));
    QList<QPair<QString, QString>> rows;
    if (has(r, "item_id"))
        rows.append({tr("Creates"), QStringLiteral("%1× %2").arg(made(r), itemLink(item, i64(r.value("item_id"))))});
    if (has(r, "enchant_spell_id"))
        rows.append({tr("Enchant"), link(QStringLiteral("spell/%1").arg(i64(r.value("enchant_spell_id"))),
                                         tr("Spell %1").arg(i64(r.value("enchant_spell_id"))))});
    if (has(r, "spell_id")) {
        QString sn = r.value("spell").toObject().value("name").toString();
        rows.append({tr("Recipe spell"), link(QStringLiteral("spell/%1").arg(i64(r.value("spell_id"))),
                                              esc(sn.isEmpty() ? tr("Spell %1").arg(i64(r.value("spell_id"))) : sn))});
    }
    h += facts(rows);
    const QJsonArray reagents = r.value("reagents").toArray();
    h += section(tr("Reagents"), reagents.size()) + tableHead({tr("Item"), tr("Count"), tr("Sells for")});
    qint64 vendorTotal = 0;
    for (const auto &x : reagents) {
        const QJsonObject g = x.toObject();
        const QJsonObject gi = g.value("item").toObject();
        const int count = g.value("count").toInt();
        const qint64 sell = i64(gi.value("sell_price"));
        vendorTotal += sell * count;
        h += "<tr>" + td(itemLink(gi, i64(g.value("item_id")))) + td(QString::number(count), true) +
             td(sell > 0 ? style::moneyHtml(sell * count) : QString(), true) + "</tr>";
    }
    h += "</table>";
    if (vendorTotal > 0)
        h += "<p class='sub'>" + tr("Reagents sell to vendors for %1 in total.").arg(style::moneyHtml(vendorTotal)) +
             "</p>";
    p.html = page(h);
    return p;
}

DetailPage spell(const QJsonObject &s) {
    DetailPage p;
    const qint64 id = i64(s.value("id"));
    QString name = schema::displayName(s, locale());
    if (name.isEmpty())
        name = tr("Spell %1").arg(id);
    p.title = name;
    QStringList sub{tr("Spell %1").arg(id)};
    if (!s.value("rank").toString().isEmpty())
        sub << s.value("rank").toString();
    QString h = header(name, {}, esc(sub.join(" · ")));
    QString desc = s.value("descriptions").toObject().value(locale()).toString();
    if (desc.isEmpty())
        desc = s.value("description").toString();
    if (!desc.isEmpty())
        h += "<p class='good'>" + esc(desc).replace("\n", "<br>") + "</p>";
    const QJsonObject names = s.value("names").toObject();
    if (names.size() > 1) {
        h += section(tr("Other languages")) + tableHead({tr("Locale"), tr("Name"), tr("Rank")});
        const QJsonObject ranks = s.value("ranks").toObject();
        for (auto it = names.begin(); it != names.end(); ++it)
            h += "<tr>" + td(esc(it.key())) + td(esc(it.value().toString())) +
                 td(esc(ranks.value(it.key()).toString())) + "</tr>";
        h += "</table>";
    }
    p.html = page(h);
    return p;
}

DetailPage message(const QString &title, const QString &text) {
    return {title, page(QStringLiteral("<h1>%1</h1><p class='muted'>%2</p>").arg(esc(title), text)), {}, {}};
}

DetailPage welcome() {
    QString h = QStringLiteral("<h1>%1</h1>").arg(tr("WorldCodex"));
    h += "<p>" +
         tr("Search the community database on the left: items, mobs and other drop sources, quests, NPCs, "
            "vendors, trainers, recipes and spells. Click a result to see where it drops, who sells it, "
            "what it is used for and where to find it.") +
         "</p>";
    h += "<p class='muted'>" +
         tr("Tip: download the catalog (Settings → Catalog) to search offline and to filter by "
            "stats, levels, slots and more.") +
         "</p>";
    return {tr("Welcome"), page(h), {}, {}};
}

} // namespace wcx::render
