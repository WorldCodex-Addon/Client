#include "SearchSchema.h"
#include "Settings.h"

#include <QJsonArray>
#include <QObject>
#include <algorithm>
#include <cmath>

namespace wcx {

bool SearchCriteria::isSet(const QString &id) const {
    auto it = values.constFind(id);
    if (it == values.constEnd() || !it->isValid() || it->isNull())
        return false;
    if (it->typeId() == QMetaType::Bool)
        return it->toBool();
    return !it->toString().trimmed().isEmpty();
}

std::optional<double> SearchCriteria::number(const QString &id) const {
    if (!isSet(id))
        return std::nullopt;
    bool ok = false;
    double v = values.value(id).toDouble(&ok);
    return ok ? std::optional<double>(v) : std::nullopt;
}

namespace schema {

namespace {

using Kind = FieldDef::Kind;
using game::Option;

QString tr(const char *s) { return QObject::tr(s); }

// ---------------------------------------------------------------- field helpers

FieldDef text(const QString &id, const QString &label, const QString &placeholder, const QString &server = {},
              bool advanced = false) {
    FieldDef f;
    f.id = id;
    f.label = label;
    f.kind = Kind::Text;
    f.placeholder = placeholder;
    f.serverParam = server;
    f.advanced = advanced;
    return f;
}

FieldDef range(const QString &id, const QString &label, double maximum, double scale = 1, int decimals = 0,
               const QString &suffix = {}, bool advanced = false) {
    FieldDef f;
    f.id = id;
    f.label = label;
    f.kind = Kind::Range;
    f.maximum = maximum;
    f.scale = scale;
    f.decimals = decimals;
    f.suffix = suffix;
    f.advanced = advanced;
    return f;
}

FieldDef choice(const QString &id, const QString &label, QList<Option> options, const QString &server = {},
                bool advanced = false) {
    FieldDef f;
    f.id = id;
    f.label = label;
    f.kind = Kind::Choice;
    f.options = std::move(options);
    f.serverParam = server;
    f.advanced = advanced;
    return f;
}

FieldDef flag(const QString &id, const QString &label, bool advanced = false) {
    FieldDef f;
    f.id = id;
    f.label = label;
    f.kind = Kind::Flag;
    f.advanced = advanced;
    return f;
}

FieldDef statsField() {
    FieldDef f;
    f.id = "stats";
    f.label = tr("Stats");
    f.kind = Kind::Stats;
    f.advanced = true;
    return f;
}

QList<Option> classifications() {
    return {{"elite", tr("Elite")},
            {"rare", tr("Rare")},
            {"rareelite", tr("Rare elite")},
            {"worldboss", tr("World boss")},
            {"normal", tr("Normal")}};
}

// ---------------------------------------------------------------- record helpers

std::optional<double> num(const QJsonObject &o, const QString &key) {
    const QJsonValue v = o.value(key);
    if (v.isDouble())
        return v.toDouble();
    if (v.isString()) {
        bool ok = false;
        double d = v.toString().toDouble(&ok);
        if (ok)
            return d;
    }
    return std::nullopt;
}

QVariant numOrEmpty(const QJsonObject &o, const QString &key) {
    auto v = num(o, key);
    return v ? QVariant(static_cast<qlonglong>(*v)) : QVariant();
}

bool inRange(std::optional<double> value, const SearchCriteria &c, const QString &id, double scale) {
    auto lo = c.number(id + ".min");
    auto hi = c.number(id + ".max");
    if (!lo && !hi)
        return true;
    if (!value)
        return false;
    // round display units to data units: 1.9 s -> 1900 ms
    if (lo && *value < std::round(*lo * scale))
        return false;
    if (hi && *value > std::round(*hi * scale))
        return false;
    return true;
}

// Level ranges of records ("level_min".."level_max") overlap the wanted range.
bool levelOverlaps(const QJsonObject &o, const SearchCriteria &c, const QString &id) {
    auto lo = c.number(id + ".min");
    auto hi = c.number(id + ".max");
    if (!lo && !hi)
        return true;
    auto rmin = num(o, "level_min");
    auto rmax = num(o, "level_max");
    if (!rmin && !rmax)
        return false;
    // at least one of the two is set
    const double a = rmin.value_or(rmax.value_or(0));
    const double b = rmax.value_or(rmin.value_or(0));
    if (lo && b < *lo)
        return false;
    if (hi && a > *hi)
        return false;
    return true;
}

bool containsCi(const QString &hay, const QString &needle) { return hay.contains(needle, Qt::CaseInsensitive); }

// Name contains the text (any locale), or the text is the exact id / key: like the API's `search`.
bool textMatches(const QJsonObject &o, const QString &q) {
    if (q.isEmpty())
        return true;
    const QJsonValue id = o.value("id");
    if (id.isDouble() && QString::number(static_cast<qint64>(id.toDouble())) == q)
        return true;
    if (o.value("key").toString() == q)
        return true;
    if (containsCi(o.value("name").toString(), q) || containsCi(o.value("label").toString(), q))
        return true;
    for (const char *k : {"names"}) {
        const QJsonObject names = o.value(k).toObject();
        for (auto it = names.begin(); it != names.end(); ++it)
            if (containsCi(it.value().toString(), q))
                return true;
    }
    if (o.contains("item") && containsCi(o.value("item").toObject().value("name").toString(), q))
        return true;
    if (containsCi(o.value("key").toString(), q) && o.contains("profession")) // recipes: part of the key
        return true;
    return false;
}

bool choiceMatches(const QString &value, const SearchCriteria &c, const QString &id) {
    if (!c.isSet(id))
        return true;
    return value == c.text(id);
}

bool statsMatch(const QJsonObject &o, const SearchCriteria &c) {
    if (c.stats.isEmpty())
        return true;
    const QJsonObject stats = o.value("stats").toObject();
    int hits = 0;
    for (const auto &cond : c.stats) {
        if (cond.key.isEmpty())
            continue;
        bool hit = false;
        if (stats.contains(cond.key)) {
            double v = stats.value(cond.key).toDouble();
            hit = (!cond.min || v >= *cond.min) && (!cond.max || v <= *cond.max);
        }
        if (hit)
            ++hits;
        else if (c.statsMatchAll)
            return false;
    }
    return c.statsMatchAll || hits > 0;
}

QString statsSummary(const QJsonObject &o) {
    const QJsonObject stats = o.value("stats").toObject();
    QStringList parts;
    for (auto it = stats.begin(); it != stats.end(); ++it) {
        if (it.key() == "RESISTANCE0_NAME")
            continue; // armor shown elsewhere
        parts << QStringLiteral("+%1 %2").arg(it.value().toDouble()).arg(game::statLabel(it.key()));
    }
    return parts.join(", ");
}

QString levelText(const QJsonObject &o) {
    auto a = num(o, "level_min");
    auto b = num(o, "level_max");
    if (!a && !b)
        return {};
    if (!a || !b || *a == *b)
        return QString::number(static_cast<int>(a.value_or(b.value_or(0))));
    return QStringLiteral("%1–%2").arg(static_cast<int>(*a)).arg(static_cast<int>(*b));
}

QString capitalize(QString s) {
    if (!s.isEmpty())
        s[0] = s[0].toUpper();
    return s;
}

ColumnDef col(const QString &label, std::function<QVariant(const QJsonObject &)> display,
              std::function<QVariant(const QJsonObject &)> sortKey = {}, bool right = false) {
    ColumnDef c;
    c.label = label;
    c.display = std::move(display);
    c.sortKey = std::move(sortKey);
    if (right)
        c.alignment = Qt::AlignRight | Qt::AlignVCenter;
    return c;
}

ColumnDef numCol(const QString &label, const QString &key) {
    return col(label, [key](const QJsonObject &o) { return numOrEmpty(o, key); }, {}, true);
}

ColumnDef nameCol(const QString &label = QObject::tr("Name")) {
    ColumnDef c = col(label, [](const QJsonObject &o) { return displayName(o, Settings::instance().locale()); });
    c.color = [](const QJsonObject &o) {
        auto q = num(o, "quality");
        return q ? game::qualityColor(static_cast<int>(*q)) : QColor();
    };
    return c;
}

} // namespace

const QList<EntityInfo> &entities() {
    static const QList<EntityInfo> list{
        {EntityType::Item, "items", tr("Items"), "items", "item"},
        {EntityType::Mob, "mobs", tr("Mobs"), "mobs", "mob"},
        {EntityType::Quest, "quests", tr("Quests"), "quests", "quest"},
        {EntityType::Profession, "professions", tr("Gathering"), "professions", "profession"},
        {EntityType::Container, "containers", tr("Containers"), "containers", "container"},
        {EntityType::Npc, "npcs", tr("NPCs"), "npcs", "npc"},
        {EntityType::Vendor, "vendors", tr("Vendors"), "vendors", "vendor"},
        {EntityType::Trainer, "trainers", tr("Trainers"), "trainers", "trainer"},
        {EntityType::Recipe, "recipes", tr("Recipes"), "recipes", "recipe"},
        {EntityType::Spell, "spells", tr("Spells"), "spells", "spell"},
    };
    return list;
}

const EntityInfo &entity(EntityType type) {
    for (const auto &e : entities())
        if (e.type == type)
            return e;
    return entities().front();
}

std::optional<EntityType> typeFromKey(const QString &key) {
    for (const auto &e : entities())
        if (e.key == key)
            return e.type;
    return std::nullopt;
}

QList<FieldDef> fields(EntityType type) {
    switch (type) {
    case EntityType::Item: {
        QList<Option> binds{{"1", tr("Binds when picked up")},
                            {"2", tr("Binds when equipped")},
                            {"3", tr("Binds when used")},
                            {"0", tr("Does not bind")}};
        return {
            text("search", tr("Name or id"), tr("e.g. Linen Cloth or 2589"), "search"),
            choice("quality", tr("Min. quality"), game::qualities()),
            choice("class", tr("Type"), game::itemClasses()),
            choice("subclass", tr("Subtype"), game::itemSubtypes()),
            choice("slot", tr("Slot"), game::equipSlots()),
            range("ilvl", tr("Item level"), 1000),
            range("reqlvl", tr("Required level"), 100),
            statsField(),
            range("speed", tr("Weapon speed"), 10, 1000, 2, tr(" s"), true),
            range("dmg", tr("Max. damage"), 10000, 1, 0, {}, true),
            range("sell", tr("Sell price"), 100000, 10000, 2, tr(" g"), true),
            choice("bind", tr("Binding"), binds, {}, true),
            text("effect", tr("Effect text"), tr("e.g. Restores"), {}, true),
            flag("drops", tr("Drops from something"), true),
            flag("vendor", tr("Sold by a vendor"), true),
            flag("inSet", tr("Part of an item set"), true),
            text("set", tr("Item set id"), tr("e.g. 162"), {}, true),
        };
    }
    case EntityType::Mob:
        return {
            text("search", tr("Name or npc id"), tr("e.g. Defias Bandit or 116"), "search"),
            range("level", tr("Level"), 100),
            choice("classification", tr("Classification"), classifications()),
            range("samples", tr("Corpses looted"), 1e9, 1, 0, {}, true),
            range("drops", tr("Different drops"), 1e6, 1, 0, {}, true),
        };
    case EntityType::Profession:
        return {
            text("search", tr("Name or key"), tr("e.g. Peacebloom, go:1617, skin:1234"), "search"),
            choice("kind", tr("Kind"), game::professionKinds(), "kind"),
            range("samples", tr("Attempts"), 1e9, 1, 0, {}, true),
            range("drops", tr("Different drops"), 1e6, 1, 0, {}, true),
        };
    case EntityType::Container:
        return {
            text("search", tr("Name or key"), tr("e.g. Battered Chest or item:5523"), "search"),
            choice("kind", tr("Kind"), game::containerKinds(), "kind"),
            range("samples", tr("Opened"), 1e9, 1, 0, {}, true),
            range("drops", tr("Different drops"), 1e6, 1, 0, {}, true),
        };
    case EntityType::Quest:
        return {
            text("search", tr("Title or quest id"), tr("e.g. The Defias Brotherhood or 155"), "search"),
            range("level", tr("Quest level"), 100),
            choice("repeats", tr("Repeats"),
                   {{"daily", tr("Daily")}, {"weekly", tr("Weekly")}, {"scheduled", tr("Scheduled")}}, "repeats"),
            choice("turnedIn", tr("Turned in"),
                   {{"1", tr("Somebody turned it in")}, {"0", tr("Only seen in quest logs")}}, "turned_in"),
            choice("tag", tr("Tag"),
                   {{"Group", tr("Group")},
                    {"Dungeon", tr("Dungeon")},
                    {"Raid", tr("Raid")},
                    {"PvP", tr("PvP")},
                    {"Legendary", tr("Legendary")},
                    {"Heroic", tr("Heroic")}},
                   {}, true),
            flag("elite", tr("Elite quest"), true),
            flag("startItem", tr("Started by an item"), true),
            flag("required", tr("Requires items"), true),
            range("samples", tr("Turn-ins recorded"), 1e9, 1, 0, {}, true),
        };
    case EntityType::Npc: {
        QList<Option> roles{{"vendor", tr("Vendor")},      {"trainer", tr("Trainer")}, {"quest", tr("Quest giver")},
                            {"taxi", tr("Flight master")}, {"banker", tr("Banker")},   {"gossip", tr("Gossip")}};
        return {
            text("search", tr("Name or key"), tr("e.g. Marshal Dughan or 240"), "search"),
            range("level", tr("Level"), 100),
            choice("reaction", tr("Reaction"),
                   {{"hostile", tr("Hostile")}, {"neutral", tr("Neutral")}, {"friendly", tr("Friendly")}}),
            choice("role", tr("Role"), roles),
            choice("classification", tr("Classification"), classifications(), {}, true),
            choice("creature", tr("Creature type"), game::creatureTypes(), {}, true),
        };
    }
    case EntityType::Vendor:
        return {
            text("search", tr("Name or npc id"), tr("e.g. Innkeeper"), "search"),
            range("items", tr("Items sold"), 10000, 1, 0, {}, true),
        };
    case EntityType::Trainer:
        return {
            text("search", tr("Name or npc id"), {}, "search"),
            choice("kind", tr("Kind"),
                   {{"class", tr("Class")},
                    {"profession", tr("Profession")},
                    {"pet", tr("Pet")},
                    {"general", tr("General")}},
                   "kind"),
            choice("profession", tr("Profession"), game::professions(), "profession"),
            choice("class", tr("Class"), game::playerClasses()),
        };
    case EntityType::Recipe:
        return {
            text("search", tr("Created item"), tr("e.g. Heavy Linen Bandage"), "search"),
            choice("profession", tr("Profession"), game::professions(), "profession"),
            text("reagent", tr("Uses reagent"), tr("name or item id")),
            choice("quality", tr("Min. item quality"), game::qualities(), {}, true),
            range("reagents", tr("Reagent kinds"), 20, 1, 0, {}, true),
        };
    case EntityType::Spell:
        return {
            text("search", tr("Name or spell id"), {}, "search"),
            text("description", tr("Description contains"), tr("e.g. heals")),
            text("rank", tr("Rank"), tr("e.g. Rank 3"), {}, true),
        };
    }
    return {};
}

QList<ColumnDef> columns(EntityType type) {
    switch (type) {
    case EntityType::Item:
        return {
            nameCol(),
            numCol(tr("iLvl"), "item_level"),
            numCol(tr("Req."), "required_level"),
            col(tr("Slot"),
                [](const QJsonObject &o) { return game::equipSlotLabel(o.value("equip_slot").toString()); }),
            col(tr("Type"),
                [](const QJsonObject &o) {
                    auto c = num(o, "class_id");
                    auto sub = num(o, "subclass_id");
                    return c ? game::itemTypeName(static_cast<int>(*c), sub ? static_cast<int>(*sub) : -1) : QString();
                }),
            col(tr("Stats"), [](const QJsonObject &o) { return statsSummary(o); }),
            col(
                tr("Sell"),
                [](const QJsonObject &o) {
                    auto v = num(o, "sell_price");
                    return v && *v > 0 ? game::money(static_cast<qint64>(*v)) : QString();
                },
                [](const QJsonObject &o) { return numOrEmpty(o, "sell_price"); }, true),
            numCol(tr("Drops"), "drops_count"),
            numCol(tr("Vendors"), "vendor_offers_count"),
            numCol(tr("Id"), "id"),
        };
    case EntityType::Mob:
        return {
            nameCol(),
            col(
                tr("Level"), [](const QJsonObject &o) { return levelText(o); },
                [](const QJsonObject &o) { return numOrEmpty(o, "level_min"); }),
            col(tr("Class."), [](const QJsonObject &o) { return capitalize(o.value("classification").toString()); }),
            numCol(tr("Looted"), "samples"),
            numCol(tr("Drops"), "drops_count"),
            col(tr("Key"), [](const QJsonObject &o) { return o.value("key").toString(); }),
        };
    case EntityType::Profession:
    case EntityType::Container:
        return {
            nameCol(),
            col(tr("Kind"), [](const QJsonObject &o) { return game::lootKindLabel(o.value("kind").toString()); }),
            numCol(tr("Attempts"), "samples"),
            numCol(tr("Drops"), "drops_count"),
            col(tr("Key"), [](const QJsonObject &o) { return o.value("key").toString(); }),
        };
    case EntityType::Quest:
        return {
            nameCol(tr("Title")),
            col(
                tr("Level"), [](const QJsonObject &o) { return levelText(o); },
                [](const QJsonObject &o) { return numOrEmpty(o, "level_min"); }),
            col(tr("Repeats"), [](const QJsonObject &o) { return capitalize(o.value("repeats").toString()); }),
            col(tr("Tag"), [](const QJsonObject &o) { return o.value("tag").toString(); }),
            numCol(tr("Turn-ins"), "samples"),
            numCol(tr("Rewards"), "drops_count"),
            col(tr("Key"), [](const QJsonObject &o) { return o.value("key").toString(); }),
        };
    case EntityType::Npc:
        return {
            nameCol(),
            col(
                tr("Level"), [](const QJsonObject &o) { return levelText(o); },
                [](const QJsonObject &o) { return numOrEmpty(o, "level_min"); }),
            col(tr("Class."), [](const QJsonObject &o) { return capitalize(o.value("classification").toString()); }),
            col(tr("Reaction"), [](const QJsonObject &o) { return capitalize(o.value("reaction").toString()); }),
            col(tr("Roles"),
                [](const QJsonObject &o) {
                    QStringList r;
                    for (const auto range = o.value("roles").toArray(); const auto &v : range)
                        r << v.toString();
                    return r.join(", ");
                }),
            col(tr("Key"), [](const QJsonObject &o) { return o.value("key").toString(); }),
        };
    case EntityType::Vendor:
        return {nameCol(), numCol(tr("Items"), "items_count"), numCol(tr("Npc id"), "id")};
    case EntityType::Trainer:
        return {
            nameCol(),
            col(tr("Kind"), [](const QJsonObject &o) { return capitalize(o.value("kind").toString()); }),
            col(tr("Teaches"),
                [](const QJsonObject &o) {
                    if (o.value("profession").isString())
                        return game::professionLabel(o.value("profession").toString());
                    if (o.value("player_class").isString())
                        return game::playerClassLabel(o.value("player_class").toString());
                    return QString();
                }),
            numCol(tr("Services"), "services_count"),
            numCol(tr("Npc id"), "id"),
        };
    case EntityType::Recipe: {
        ColumnDef created = col(tr("Creates"), [](const QJsonObject &o) {
            const QJsonObject item = o.value("item").toObject();
            QString name = displayName(item, Settings::instance().locale());
            if (name.isEmpty())
                name = o.value("spell").toObject().value("name").toString();
            return name.isEmpty() ? o.value("key").toString() : name;
        });
        created.color = [](const QJsonObject &o) {
            auto q = num(o.value("item").toObject(), "quality");
            return q ? game::qualityColor(static_cast<int>(*q)) : QColor();
        };
        return {
            created,
            col(tr("Profession"),
                [](const QJsonObject &o) { return game::professionLabel(o.value("profession").toString()); }),
            col(tr("Reagents"),
                [](const QJsonObject &o) {
                    QStringList parts;
                    for (const auto range = o.value("reagents").toArray(); const auto &v : range) {
                        const QJsonObject r = v.toObject();
                        QString name = r.value("item").toObject().value("name").toString();
                        if (name.isEmpty())
                            name = QStringLiteral("#%1").arg(r.value("item_id").toInt());
                        parts << QStringLiteral("%1× %2").arg(r.value("count").toInt()).arg(name);
                    }
                    return parts.join(", ");
                }),
            col(tr("Made"),
                [](const QJsonObject &o) {
                    int a = o.value("made_min").toInt(1);
                    int b = o.value("made_max").toInt(1);
                    return a == b ? QString::number(a) : QStringLiteral("%1–%2").arg(a).arg(b);
                }),
        };
    }
    case EntityType::Spell:
        return {
            nameCol(),
            col(tr("Rank"), [](const QJsonObject &o) { return o.value("rank").toString(); }),
            col(tr("Description"),
                [](const QJsonObject &o) {
                    QString d = o.value("description").toString().simplified();
                    return d.size() > 120 ? d.left(117) + "…" : d;
                }),
            numCol(tr("Id"), "id"),
        };
    }
    return {};
}

QUrlQuery serverQuery(EntityType type, const SearchCriteria &c) {
    QUrlQuery q;
    for (const auto range = fields(type); const auto &f : range)
        if (!f.serverParam.isEmpty() && c.isSet(f.id))
            q.addQueryItem(f.serverParam, c.text(f.id));
    return q;
}

bool needsCatalog(EntityType type, const SearchCriteria &c) {
    // a filter the server cannot apply is set
    const QList<FieldDef> all = fields(type);
    return std::ranges::any_of(all, [&c](const FieldDef &f) {
        if (!f.serverParam.isEmpty())
            return false;
        if (f.kind == Kind::Stats)
            return !c.stats.isEmpty();
        if (f.kind == Kind::Range)
            return c.isSet(f.id + ".min") || c.isSet(f.id + ".max");
        return c.isSet(f.id);
    });
}

bool matches(EntityType type, const QJsonObject &o, const SearchCriteria &c) {
    if (!textMatches(o, c.text("search")))
        return false;

    switch (type) {
    case EntityType::Item: {
        if (auto q = c.number("quality"); q && num(o, "quality").value_or(-1) < *q)
            return false;
        if (c.isSet("class") && num(o, "class_id").value_or(-1) != c.number("class").value_or(-2))
            return false;
        if (c.isSet("subclass")) {
            const QStringList parts = c.text("subclass").split(':');
            if (parts.size() != 2 || num(o, "class_id").value_or(-1) != parts[0].toInt() ||
                num(o, "subclass_id").value_or(-1) != parts[1].toInt())
                return false;
        }
        if (!choiceMatches(o.value("equip_slot").toString(), c, "slot"))
            return false;
        if (c.isSet("bind") && num(o, "bind_type").value_or(0) != c.number("bind").value_or(-1))
            return false;
        if (!inRange(num(o, "item_level"), c, "ilvl", 1) || !inRange(num(o, "required_level"), c, "reqlvl", 1) ||
            !inRange(num(o, "weapon_speed"), c, "speed", 1000) || !inRange(num(o, "damage_max"), c, "dmg", 1) ||
            !inRange(num(o, "sell_price"), c, "sell", 10000))
            return false;
        if (!statsMatch(o, c))
            return false;
        if (c.isSet("effect")) {
            bool found = false;
            const QJsonObject fx = o.value("effects").toObject();
            for (auto it = fx.begin(); it != fx.end() && !found; ++it)
                for (const auto range = it.value().toArray(); const auto &e : range)
                    if (containsCi(e.toArray().at(1).toString(), c.text("effect"))) {
                        found = true;
                        break;
                    }
            if (!found)
                return false;
        }
        if (c.isSet("drops") && num(o, "drops_count").value_or(0) <= 0)
            return false;
        if (c.isSet("vendor") && num(o, "vendor_offers_count").value_or(0) <= 0)
            return false;
        if (c.isSet("inSet") && !num(o, "item_set_id"))
            return false;
        if (c.isSet("set") && num(o, "item_set_id").value_or(-1) != c.number("set").value_or(-2))
            return false;
        return true;
    }
    case EntityType::Mob:
        return levelOverlaps(o, c, "level") &&
               choiceMatches(o.value("classification").toString().isEmpty() ? "normal"
                                                                            : o.value("classification").toString(),
                             c, "classification") &&
               inRange(num(o, "samples"), c, "samples", 1) && inRange(num(o, "drops_count"), c, "drops", 1);
    case EntityType::Profession:
    case EntityType::Container:
        return choiceMatches(o.value("kind").toString(), c, "kind") && inRange(num(o, "samples"), c, "samples", 1) &&
               inRange(num(o, "drops_count"), c, "drops", 1);
    case EntityType::Quest: {
        if (!levelOverlaps(o, c, "level") || !inRange(num(o, "samples"), c, "samples", 1))
            return false;
        if (!choiceMatches(o.value("repeats").toString(), c, "repeats"))
            return false;
        if (c.isSet("turnedIn") && (num(o, "samples").value_or(0) > 0) != (c.text("turnedIn") == "1"))
            return false;
        if (c.isSet("startItem") && !o.value("start_item_id").isDouble())
            return false;
        if (c.isSet("required") && o.value("required_items").toObject().isEmpty())
            return false;
        if (!choiceMatches(o.value("tag").toString(), c, "tag"))
            return false;
        if (c.isSet("elite") && !o.value("is_elite").toBool())
            return false;
        return true;
    }
    case EntityType::Npc: {
        if (!levelOverlaps(o, c, "level") || !choiceMatches(o.value("reaction").toString(), c, "reaction"))
            return false;
        if (!choiceMatches(o.value("classification").toString().isEmpty() ? "normal"
                                                                          : o.value("classification").toString(),
                           c, "classification"))
            return false;
        if (c.isSet("role")) {
            bool has = false;
            for (const auto range = o.value("roles").toArray(); const auto &r : range)
                has = has || r.toString() == c.text("role");
            if (!has)
                return false;
        }
        if (c.isSet("creature") && num(o, "creature_type_id").value_or(-1) != c.number("creature").value_or(-2))
            return false;
        return true;
    }
    case EntityType::Vendor:
        return inRange(num(o, "items_count"), c, "items", 1);
    case EntityType::Trainer:
        return choiceMatches(o.value("kind").toString(), c, "kind") &&
               choiceMatches(o.value("profession").toString(), c, "profession") &&
               choiceMatches(o.value("player_class").toString(), c, "class");
    case EntityType::Recipe: {
        if (!choiceMatches(o.value("profession").toString(), c, "profession"))
            return false;
        const QJsonArray reagents = o.value("reagents").toArray();
        if (!inRange(static_cast<double>(reagents.size()), c, "reagents", 1))
            return false;
        if (auto q = c.number("quality"); q && num(o.value("item").toObject(), "quality").value_or(-1) < *q)
            return false;
        if (c.isSet("reagent")) {
            const QString want = c.text("reagent");
            bool found = false;
            for (const auto &v : reagents) {
                const QJsonObject r = v.toObject();
                if (QString::number(r.value("item_id").toInt()) == want ||
                    containsCi(r.value("item").toObject().value("name").toString(), want)) {
                    found = true;
                    break;
                }
            }
            if (!found)
                return false;
        }
        return true;
    }
    case EntityType::Spell:
        return (!c.isSet("description") || containsCi(o.value("description").toString(), c.text("description"))) &&
               (!c.isSet("rank") || containsCi(o.value("rank").toString(), c.text("rank")));
    }
    return true;
}

QString detailLink(EntityType type, const QJsonObject &rec) {
    return QStringLiteral("wcx:%1/%2")
        .arg(entity(type).linkScheme)
        .arg(static_cast<qint64>(rec.value("id").toDouble()));
}

QString displayName(const QJsonObject &rec, const QString &locale) {
    if (!locale.isEmpty() && locale != "enUS" && locale != "enGB") {
        const QString l = rec.value("names").toObject().value(locale).toString();
        if (!l.isEmpty())
            return l;
    }
    QString n = rec.value("name").toString();
    if (n.isEmpty())
        n = rec.value("label").toString();
    return n;
}

} // namespace schema
} // namespace wcx
