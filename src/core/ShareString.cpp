#include "ShareString.h"
#include "SavedVariables.h"

#include <QDateTime>
#include <QFile>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <stdexcept>
#include <zlib.h>

namespace wcx {

namespace {

// Locale independent (strtod and printf follow LC_NUMERIC, which Qt sets from the environment).
bool parseDouble(std::string_view text, double &out) {
    bool ok = false;
    out = QByteArrayView(text.data(), static_cast<qsizetype>(text.size())).toDouble(&ok);
    return ok;
}

const QString kPrefix = QStringLiteral("WCX1:");
const QString kOldPrefix = QStringLiteral("IDB1:"); // share strings from before the rename
constexpr int kMaxDepth = 12;

// ------------------------------------------------------------------ snapshot (merge.py port)

// Same as Store.Base: looted-or-empty corpses for mobs, attempts otherwise.
long long base(const LuaValue &rec) {
    if (rec["kind"].toString() == "mob") {
        if (!rec["lb"].isNil())
            return static_cast<long long>(rec["lb"].toNumber());
        if (rec["kills"].toNumber() > 0)
            return static_cast<long long>(rec["kills"].toNumber());
    }
    return static_cast<long long>(rec["attempts"].toNumber());
}

enum class QuestState { None, Gated, Free };

// Same as Store.QuestState: "gated" (drops only with its quest), "free" or none.
QuestState questState(const LuaValue &items, const LuaKey &itemId) {
    const LuaValue &it = items[itemId];
    if (!it.isTable())
        return QuestState::None;
    if (it["qx"].toNumber() >= 2)
        return QuestState::Free;
    return it["qd"].truthy() ? QuestState::Gated : QuestState::None;
}

LuaValue tableOrEmpty(const LuaValue &v) { return v.truthy() ? v : LuaValue::newTable(); }

// Same as Store.SharedLoot: loot, and the attempts of quest items (only while the quest was active).
void sharedLoot(const LuaValue &rec, long long n, const LuaValue &items, LuaValue &loot, LuaValue &bases) {
    loot = LuaValue::newTable();
    bases = LuaValue::newTable();
    LuaValue counted = LuaValue::newTable();
    for (const auto &[id, b] : rec["qb"].table())
        if (b.isTable())
            counted.set(id, b);
    const bool isQuest = rec["kind"].toString() == "quest";
    for (const auto &[id, x] : rec["loot"].table()) {
        if (!x.isTable())
            continue;
        QuestState state = isQuest ? QuestState::None : questState(items, id);
        if (state == QuestState::Gated) {
            const LuaValue &b = counted[id];
            double bn = b["n"].toNumber();
            double bd = b["d"].toNumber();
            bases.set(id, bn);
            loot.set(id, luaArray({std::min(bd, bn), b["q"].toNumber(), tableOrEmpty(b["h"])}));
            continue;
        }
        if (state == QuestState::Free)
            bases.set(id, static_cast<double>(n));
        loot.set(id, luaArray({x["d"].toNumber(), x["q"].toNumber(), tableOrEmpty(x["h"])}));
    }
    if (!isQuest) {
        for (const auto &[id, b] : counted.table())
            if (loot[id].isNil() && questState(items, id) == QuestState::Gated)
                bases.set(id, b["n"].toNumber());
    }
}

// Prices.DecodeDays: daily price rollups saved as one string "day:mi,md,mn,mx,q,c;...".
LuaValue decodeDays(const std::string &hdFull) {
    static const char *fields[] = {"mi", "md", "mn", "mx", "q", "c"};
    LuaValue days = LuaValue::newTable();
    std::string_view hd(hdFull);
    hd = hd.substr(0, 20000);
    size_t pos = 0;
    while (pos <= hd.size()) {
        size_t end = hd.find(';', pos);
        if (end == std::string_view::npos)
            end = hd.size();
        std::string_view part = hd.substr(pos, end - pos);
        pos = end + 1;
        size_t colon = part.find(':');
        std::string_view day = part.substr(0, colon);
        if (day.empty() || day.find_first_not_of("0123456789") != std::string_view::npos)
            continue;
        std::string_view body = colon == std::string_view::npos ? std::string_view() : part.substr(colon + 1);
        LuaValue d = LuaValue::newTable();
        size_t bp = 0;
        for (const char *f : fields) {
            if (bp > body.size())
                break;
            size_t be = body.find(',', bp);
            if (be == std::string_view::npos)
                be = body.size();
            std::string_view v = body.substr(bp, be - bp);
            bp = be + 1;
            double num = 0;
            if (!v.empty() && parseDouble(v, num))
                d.set(f, num);
        }
        if (d.has("md")) {
            if (!d.has("c"))
                d.set("c", 1);
            days.set(std::stod(std::string(day)), d);
        }
        if (end == hd.size())
            break;
    }
    return days;
}

// Days of a price history ({ day: { mi, md, ... } }) from day `from` on.
LuaValue daysFrom(const LuaValue &days, double from) {
    LuaValue out = LuaValue::newTable();
    for (const auto &[day, d] : days.table())
        if (day.isNumber() && day.number() >= from)
            out.set(day, d);
    return out;
}

constexpr double kSecondsPerDay = 86400;
constexpr int kDeltaPriceDays = 14; // Report.AH_HISTORY_DAYS

LuaValue pick(const LuaValue &rec, std::initializer_list<const char *> keys) {
    LuaValue out = LuaValue::newTable();
    for (const char *k : keys)
        out.set(k, rec[k]);
    return out;
}

// ------------------------------------------------------------------ serializer

void appendNumber(std::string &out, double v) {
    if (std::isnan(v) || std::isinf(v))
        v = 0;
    out += 'n';
    if (v == std::floor(v) && std::fabs(v) < 9.007199254740992e15)
        out += std::to_string(static_cast<long long>(v)); // also turns -0 into 0
    else
        out += QByteArray::number(v, 'g', 6).toStdString(); // %.6g, but never with a decimal comma
    out += ';';
}

void serValue(const LuaValue &v, std::string &out, int depth) {
    switch (v.type()) {
    case LuaValue::Type::Number:
        appendNumber(out, v.toNumber());
        break;
    case LuaValue::Type::String:
        out += 's';
        out += std::to_string(v.toString().size());
        out += ':';
        out += v.toString();
        break;
    case LuaValue::Type::Boolean:
        out += v.toBool() ? 'T' : 'F';
        break;
    case LuaValue::Type::Table:
        if (depth >= kMaxDepth)
            throw std::runtime_error("table nested too deep");
        out += '{';
        for (const auto &[k, val] : v.table()) {
            if (k.isNumber())
                appendNumber(out, k.number());
            else
                serValue(LuaValue(k.string()), out, depth + 1);
            serValue(val, out, depth + 1);
        }
        out += '}';
        break;
    case LuaValue::Type::Nil:
        out += 'F';
        break;
    }
}

LuaValue parseSer(std::string_view s, size_t &i, int depth) {
    if (i >= s.size())
        throw std::runtime_error("unexpected end of data");
    char c = s[i];
    if (c == 'n') {
        size_t j = s.find(';', i + 1);
        if (j == std::string_view::npos)
            throw std::runtime_error("bad number");
        double v = 0;
        if (j == i + 1 || !parseDouble(s.substr(i + 1, j - i - 1), v))
            throw std::runtime_error("bad number");
        i = j + 1;
        return {v};
    }
    if (c == 's') {
        size_t j = s.find(':', i + 1);
        if (j == std::string_view::npos)
            throw std::runtime_error("bad string");
        std::string len(s.substr(i + 1, j - i - 1));
        char *e = nullptr;
        unsigned long long n = std::strtoull(len.c_str(), &e, 10);
        if (len.empty() || *e != '\0' || j + n >= s.size() + 1)
            throw std::runtime_error("bad string length");
        i = j + 1 + n;
        return {std::string(s.substr(j + 1, n))};
    }
    if (c == 'T') {
        ++i;
        return {true};
    }
    if (c == 'F') {
        ++i;
        return {false};
    }
    if (c == '{') {
        if (depth >= kMaxDepth)
            throw std::runtime_error("table nested too deep");
        LuaValue t = LuaValue::newTable();
        ++i;
        while (true) {
            if (i >= s.size())
                throw std::runtime_error("unterminated table");
            if (s[i] == '}') {
                ++i;
                return t;
            }
            LuaValue k = parseSer(s, i, depth + 1);
            LuaValue v = parseSer(s, i, depth + 1);
            if (k.isNumber())
                t.set(k.toNumber(), v);
            else if (k.isString())
                t.set(k.toString(), v);
            else
                throw std::runtime_error("bad key");
        }
    }
    throw std::runtime_error("unexpected data at offset " + std::to_string(i));
}

// ------------------------------------------------------------------ raw DEFLATE

QByteArray rawDeflate(const std::string &data) {
    z_stream zs{};
    if (deflateInit2(&zs, Z_BEST_COMPRESSION, Z_DEFLATED, -15, 9, Z_DEFAULT_STRATEGY) != Z_OK)
        throw std::runtime_error("compression failed");
    QByteArray out;
    out.resize(static_cast<qsizetype>(deflateBound(&zs, static_cast<uLong>(data.size()))));
    zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.data()));
    zs.avail_in = static_cast<uInt>(data.size());
    zs.next_out = reinterpret_cast<Bytef *>(out.data());
    zs.avail_out = static_cast<uInt>(out.size());
    int rc = deflate(&zs, Z_FINISH);
    deflateEnd(&zs);
    if (rc != Z_STREAM_END)
        throw std::runtime_error("compression failed");
    out.resize(static_cast<qsizetype>(zs.total_out));
    return out;
}

std::string rawInflate(const QByteArray &data) {
    z_stream zs{};
    if (inflateInit2(&zs, -15) != Z_OK)
        throw std::runtime_error("decompression failed");
    zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.data()));
    zs.avail_in = static_cast<uInt>(data.size());
    std::string out;
    char buf[65536];
    int rc = Z_OK;
    while (rc != Z_STREAM_END) {
        zs.next_out = reinterpret_cast<Bytef *>(buf);
        zs.avail_out = sizeof buf;
        rc = inflate(&zs, Z_NO_FLUSH);
        if (rc != Z_OK && rc != Z_STREAM_END) {
            inflateEnd(&zs);
            throw std::runtime_error("decompression failed");
        }
        out.append(buf, sizeof buf - zs.avail_out);
        if (out.size() > std::size_t{512} * 1024 * 1024) {
            inflateEnd(&zs);
            throw std::runtime_error("share string too large");
        }
        if (rc == Z_OK && zs.avail_in == 0 && zs.avail_out != 0) {
            inflateEnd(&zs);
            throw std::runtime_error("truncated share string");
        }
    }
    inflateEnd(&zs);
    return out;
}

int countOf(const LuaValue &t) { return static_cast<int>(t.table().size()); }

QString qs(const LuaValue &v) { return QString::fromStdString(v.toString()); }

} // namespace

LuaValue snapshotFromSaved(const LuaValue &db, std::optional<qint64> since) {
    const LuaValue &meta = db["meta"];
    const LuaValue &items = db["items"];

    // Store.Snapshot's Changed: every record of a full snapshot, else those changed after `since`
    const auto changed = [&since](const LuaValue &rec) {
        return !since || !rec["rv"].isNumber() || rec["rv"].toNumber() > static_cast<double>(*since);
    };
    // a delta's price days: from the day its base was sealed on (that day's rollup kept growing), at most
    // the last 14 days; Report.ExportString, Store PriceHistory
    double fromDay = 0;
    if (since) {
        const double now = meta["saved"].isNumber() ? meta["saved"].toNumber()
                                                    : static_cast<double>(QDateTime::currentSecsSinceEpoch());
        fromDay = std::floor(now / kSecondsPerDay) - kDeltaPriceDays + 1;
        const LuaValue &sealedAt = meta["sealedAt"][static_cast<double>(*since)];
        if (sealedAt.isNumber())
            fromDay = std::max(fromDay, std::floor(sealedAt.toNumber() / kSecondsPerDay));
    }

    LuaValue src = LuaValue::newTable();
    for (const auto &[key, rec] : db["sources"].table()) {
        if (!rec.isTable() || !changed(rec))
            continue;
        long long n = base(rec);
        if (n <= 0)
            continue;
        LuaValue loot;
        LuaValue bases;
        sharedLoot(rec, n, items, loot, bases);
        LuaValue e = LuaValue::newTable();
        e.set("nm", rec["name"]);
        e.set("k", rec.has("kind") ? rec["kind"] : LuaValue("other"));
        e.set("n", static_cast<double>(n));
        e.set("m", rec.has("money") ? rec["money"] : LuaValue(0));
        e.set("l", loot);
        e.set("qb", bases);
        e.set("sp", tableOrEmpty(rec["spawns"]));
        e.set("zn", tableOrEmpty(rec["zn"]));
        e.set("ch", tableOrEmpty(rec["choice"]));
        e.set("rp", rec["rep"]);
        if (rec["ca"].truthy())
            e.set("cm", luaArray({rec.has("mc") ? rec["mc"] : LuaValue(0), rec["ca"], rec["mmin"], rec["mmax"]}));
        if (rec["lmin"].truthy())
            e.set("lv", luaArray({rec["lmin"], rec.has("lmax") ? rec["lmax"] : rec["lmin"]}));
        e.set("cl", rec["cls"]);
        e.set("qg", rec["gid"]);
        e.set("qt", rec["tid"]);
        e.set("rq", rec["req"]);
        e.set("si", rec["si"]);
        src.set(key, e);
    }

    LuaValue vendors = LuaValue::newTable();
    for (const auto &[npc, v] : db["vendors"].table()) {
        if (v.isTable() && v["i"].isTable() && changed(v)) {
            LuaValue e = LuaValue::newTable();
            e.set("nm", v["nm"]);
            e.set("sp", tableOrEmpty(v["sp"]));
            e.set("i", v["i"]);
            vendors.set(npc, e);
        }
    }

    LuaValue ah = LuaValue::newTable();
    LuaValue ahd = LuaValue::newTable();
    for (const auto &[id, r] : db["ah"].table()) {
        if (!r.isTable() || !changed(r))
            continue;
        if (r["last"].isTable())
            ah.set(id, r["last"]);
        LuaValue days;
        if (r["days"].isTable())
            days = r["days"];
        else if (r["hd"].isString())
            days = decodeDays(r["hd"].toString());
        if (since && days.isTable())
            days = daysFrom(days, fromDay);
        if (days.isTable())
            ahd.set(id, days);
    }

    LuaValue itemsOut = LuaValue::newTable();
    for (const auto &[id, e] : items.table()) {
        if (e.isTable() && e["n"].truthy() && changed(e))
            itemsOut.set(id, pick(e, {"n", "ql", "v", "il", "rq", "cl", "sc", "eq", "ic", "sk", "bd", "iv", "du", "set",
                                      "un", "us", "st", "wd", "fx"}));
    }

    LuaValue npcs = LuaValue::newTable();
    for (const auto &[key, r] : db["npcs"].table())
        if (r.isTable() && changed(r))
            npcs.set(key, pick(r, {"nm", "sp", "lv", "cl", "r", "f"}));

    LuaValue recipes = LuaValue::newTable();
    for (const auto &[key, r] : db["recipes"].table())
        if (r.isTable() && changed(r))
            recipes.set(key, pick(r, {"pf", "mn", "mx", "r", "sid"}));

    LuaValue spells = LuaValue::newTable();
    for (const auto &[id, r] : db["spells"].table())
        if (r.isTable() && r["n"].truthy() && changed(r))
            spells.set(id, pick(r, {"n", "rk", "ic", "ds"}));

    LuaValue trainers = LuaValue::newTable();
    for (const auto &[npc, r] : db["trainers"].table()) {
        if (!r.isTable() || !r["s"].isTable() || r["s"].table().empty() || !changed(r))
            continue;
        LuaValue services = LuaValue::newTable();
        for (const auto &[k, e] : r["s"].table())
            if (e.isTable())
                services.set(k, pick(e, {"c", "lv", "sk", "it", "nm"}));
        LuaValue t = pick(r, {"nm", "tt", "pf", "cls"});
        t.set("s", services);
        trainers.set(npc, t);
    }

    LuaValue snap = LuaValue::newTable();
    snap.set("v", since ? 2 : 1);
    if (since)
        snap.set("base", static_cast<double>(*since));
    snap.set("uid", meta["uid"]);
    snap.set("rev", meta.has("rev") ? meta["rev"] : LuaValue(0));
    snap.set("t", meta.has("saved") ? meta["saved"] : LuaValue(0));
    snap.set("lc", meta["locale"]);
    snap.set("src", src);
    snap.set("vd", vendors);
    snap.set("rc", recipes);
    snap.set("np", npcs);
    snap.set("tr", trainers);
    snap.set("sl", spells);
    snap.set("ah", ah);
    snap.set("ahd", ahd);
    snap.set("it", itemsOut);
    snap.set("rl", meta["realm"]);
    snap.set("fc", meta["faction"]);
    return snap;
}

std::optional<qint64> deltaBaseOf(const LuaValue &db) {
    const LuaValue &meta = db["meta"];
    const double rev = meta["rev"].toNumber();
    if (!meta["rvInit"].truthy() || rev <= 0 || meta["sealed"].toNumber() < rev)
        return std::nullopt;
    return static_cast<qint64>(rev);
}

std::string serialize(const LuaValue &value) {
    std::string out;
    serValue(value, out, 0);
    return out;
}

LuaValue deserialize(std::string_view data) {
    size_t i = 0;
    LuaValue v = parseSer(data, i, 0);
    if (i != data.size())
        throw std::runtime_error("trailing data");
    return v;
}

QString encodeShareString(const LuaValue &snapshot, bool compress) {
    std::string raw = serialize(snapshot);
    if (compress)
        return kPrefix + QStringLiteral("Z:") + QString::fromLatin1(rawDeflate(raw).toBase64());
    return kPrefix + QStringLiteral("R:") +
           QString::fromLatin1(QByteArray(raw.data(), static_cast<qsizetype>(raw.size())).toBase64());
}

LuaValue decodeShareString(const QString &input) {
    QString text = input;
    static const QRegularExpression whitespace(QStringLiteral("\\s"));
    text.remove(whitespace);
    if (text.startsWith(kOldPrefix))
        text = kPrefix + text.mid(kOldPrefix.size());
    if (!text.startsWith(kPrefix) || text.size() < kPrefix.size() + 2 || text[kPrefix.size() + 1] != u':')
        throw std::runtime_error("This is not a WorldCodex share string.");
    QChar mode = text[kPrefix.size()];
    auto decoded = QByteArray::fromBase64Encoding(text.mid(kPrefix.size() + 2).toLatin1(),
                                                  QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded)
        throw std::runtime_error("The share string is damaged (bad base64).");
    std::string raw;
    if (mode == u'Z')
        raw = rawInflate(decoded.decoded);
    else if (mode == u'R')
        raw.assign(decoded.decoded.constData(), static_cast<size_t>(decoded.decoded.size()));
    else
        throw std::runtime_error("Unknown share string mode.");
    return deserialize(raw);
}

SnapshotInfo describeSnapshot(const LuaValue &snap) {
    SnapshotInfo info;
    const LuaValue &uid = snap["uid"];
    info.uid = uid.isNumber() ? QString::number(uid.toNumber(), 'f', 0) : qs(uid);
    info.rev = static_cast<qint64>(snap["rev"].toNumber());
    if (snap["base"].isNumber())
        info.base = static_cast<qint64>(snap["base"].toNumber());
    info.locale = qs(snap["lc"]);
    info.realm = qs(snap["rl"]);
    info.faction = qs(snap["fc"]);
    info.sources = countOf(snap["src"]);
    info.vendors = countOf(snap["vd"]);
    info.recipes = countOf(snap["rc"]);
    info.trainers = countOf(snap["tr"]);
    info.spells = countOf(snap["sl"]);
    info.npcs = countOf(snap["np"]);
    info.items = countOf(snap["it"]);
    info.prices = countOf(snap["ah"]);
    return info;
}

PreparedUpload prepareUploadFromText(std::string_view text, const std::optional<DeltaBase> &base) {
    LuaTable vars;
    try {
        vars = parseSavedVariables(text);
    } catch (const LuaParseError &e) {
        throw std::runtime_error(std::string("Could not read the SavedVariables file: ") + e.what());
    }
    auto it = vars.find(LuaKey("WorldCodexDB"));
    if (it == vars.end() || !it->second.isTable())
        it = vars.find(LuaKey("ItemsDB")); // name before the rename
    if (it == vars.end() || !it->second.isTable())
        throw std::runtime_error("The file contains no WorldCodexDB table.");
    const LuaValue &db = it->second;
    const LuaValue &meta = db["meta"];
    if (!meta["uid"].truthy())
        throw std::runtime_error("The file has no installation id yet. Log in once with the addon enabled.");
    // a delta needs the addon's change tracking and a base of this installation older than the file
    std::optional<qint64> since;
    if (base && meta["rvInit"].truthy() && meta["uid"].isString() &&
        QString::fromStdString(meta["uid"].toString()) == base->uid && base->rev > 0 &&
        static_cast<double>(base->rev) < meta["rev"].toNumber())
        since = base->rev;
    LuaValue snap = snapshotFromSaved(db, since);
    PreparedUpload out{encodeShareString(snap), describeSnapshot(snap), {}, deltaBaseOf(db)};
    // map names: { [mapId] = "Elwynn Forest" } or { [mapId] = { n = "..." } }
    for (const auto &[id, v] : db["maps"].table()) {
        if (!id.isNumber())
            continue;
        std::string name;
        if (v.isString())
            name = v.toString();
        else if (v["n"].isString())
            name = v["n"].toString();
        else
            name = v["name"].toString();
        if (!name.empty())
            out.mapNames.insert(static_cast<int>(id.number()), QString::fromStdString(name));
    }
    return out;
}

PreparedUpload prepareUploadFromFile(const QString &path, const std::optional<DeltaBase> &base) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        throw std::runtime_error("Cannot open " + path.toStdString() + ": " + f.errorString().toStdString());
    QByteArray data = f.readAll();
    return prepareUploadFromText(std::string_view(data.constData(), static_cast<size_t>(data.size())), base);
}

} // namespace wcx
