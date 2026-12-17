#include "core/GameData.h"
#include "core/SavedVariables.h"
#include "core/SearchSchema.h"
#include "core/ShareString.h"
#include "core/UpdateSupport.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>
#include <clocale>
#include <zlib.h>

using namespace wcx;

namespace {
QByteArray readFixture(const QString &name) {
    QFile f(QStringLiteral(WCX_TEST_DATA "/") + name);
    if (!f.open(QIODevice::ReadOnly))
        qFatal("missing fixture %s", qPrintable(name));
    return f.readAll();
}

// A minimal ZIP writer for the extractor test: stored or raw-deflated entries.
class ZipWriter {
public:
    void add(const QByteArray &name, const QByteArray &content, bool compress) {
        QByteArray packed = content;
        quint16 method = 0;
        if (compress) {
            z_stream zs{};
            deflateInit2(&zs, Z_BEST_COMPRESSION, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY);
            packed.resize(static_cast<qsizetype>(deflateBound(&zs, static_cast<uLong>(content.size()))));
            zs.next_in = reinterpret_cast<Bytef *>(
                const_cast<char *>(content.constData())); // NOLINT(cppcoreguidelines-pro-type-const-cast): zlib's API
            zs.avail_in = static_cast<uInt>(content.size());
            zs.next_out = reinterpret_cast<Bytef *>(packed.data());
            zs.avail_out = static_cast<uInt>(packed.size());
            deflate(&zs, Z_FINISH);
            packed.resize(static_cast<qsizetype>(zs.total_out));
            deflateEnd(&zs);
            method = 8;
        }
        const auto crc = static_cast<quint32>(
            crc32(0L, reinterpret_cast<const Bytef *>(content.constData()), static_cast<uInt>(content.size())));
        const auto offset = static_cast<quint32>(m_data.size());
        m_data += le32(0x04034b50) + le16(20) + le16(0) + le16(method) + le32(0) + le32(crc) +
                  le32(static_cast<quint32>(packed.size())) + le32(static_cast<quint32>(content.size())) +
                  le16(static_cast<quint16>(name.size())) + le16(0) + name + packed;
        m_central += le32(0x02014b50) + le16(20) + le16(20) + le16(0) + le16(method) + le32(0) + le32(crc) +
                     le32(static_cast<quint32>(packed.size())) + le32(static_cast<quint32>(content.size())) +
                     le16(static_cast<quint16>(name.size())) + le16(0) + le16(0) + le16(0) + le16(0) + le32(0) +
                     le32(offset) + name;
        ++m_count;
    }
    QByteArray finish() const {
        return m_data + m_central + le32(0x06054b50) + le16(0) + le16(0) + le16(m_count) + le16(m_count) +
               le32(static_cast<quint32>(m_central.size())) + le32(static_cast<quint32>(m_data.size())) + le16(0);
    }

private:
    static QByteArray le16(quint16 v) {
        QByteArray b(2, '\0');
        qToLittleEndian(v, b.data());
        return b;
    }
    static QByteArray le32(quint32 v) {
        QByteArray b(4, '\0');
        qToLittleEndian(v, b.data());
        return b;
    }
    QByteArray m_data;
    QByteArray m_central;
    quint16 m_count = 0;
};

bool writeFile(const QString &path, const QByteArray &data) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
}
} // namespace

class CoreTest : public QObject {
    Q_OBJECT
private slots:
    // Decimal commas must not leak into parsing or share strings (Qt sets LC_NUMERIC from the
    // environment, e.g. de_DE). Force it where the locale exists.
    void initTestCase() {
        for (const char *l : {"de_DE.UTF-8", "de_DE.utf8", "German_Germany.1252"})
            if (std::setlocale(LC_NUMERIC, l)) // NOLINT(concurrency-mt-unsafe): before any test thread runs
                break;
    }

    void parsesSavedVariables() {
        const QByteArray text = readFixture("WorldCodex.lua");
        LuaTable vars = parseSavedVariables(std::string_view(text.constData(), static_cast<size_t>(text.size())));
        QVERIFY(vars.contains(LuaKey("WorldCodexDB")));
        QVERIFY(!vars.contains(LuaKey("ItemsDB"))); // nil
        const LuaValue &db = vars.at(LuaKey("WorldCodexDB"));
        QCOMPARE(db["sources"][1234]["name"].toString(), std::string("Kobold \"Tunnel\" Rat"));
        QCOMPARE(db["sources"]["go:1617"]["loot"][765]["q"].toNumber(), 11.0);
        QCOMPARE(db["neg"].toNumber(), -31.0);
        QCOMPARE(db["exp"].toNumber(), 1500.0);
        QCOMPARE(db["npcs"]["240"]["lv"][2].toNumber(), 10.0);
        QCOMPARE(vars.at(LuaKey("MobLootDB"))["x"].toString(), std::string("single 'quoted'"));
    }

    void rejectsBrokenFiles() {
        QVERIFY_THROWS_EXCEPTION(LuaParseError, parseSavedVariables("WorldCodexDB = { [1] = "));
        QVERIFY_THROWS_EXCEPTION(LuaParseError, parseSavedVariables("WorldCodexDB = os.exit()"));
    }

    // The snapshot must be byte for byte what merge.py builds from the same file.
    void snapshotMatchesMergePy() {
        const QByteArray text = readFixture("WorldCodex.lua");
        LuaTable vars = parseSavedVariables(std::string_view(text.constData(), static_cast<size_t>(text.size())));
        const std::string ser = serialize(snapshotFromSaved(vars.at(LuaKey("WorldCodexDB"))));
        const QByteArray expected = readFixture("WorldCodex.expected.ser");
        QCOMPARE(QByteArray::fromStdString(ser), expected);
    }

    void shareStringRoundTrip() {
        const QByteArray text = readFixture("WorldCodex.lua");
        PreparedUpload up = prepareUploadFromText(std::string_view(text.constData(), static_cast<size_t>(text.size())));
        QVERIFY(up.shareString.startsWith("WCX1:Z:"));
        if (qEnvironmentVariableIsSet("WCX_DUMP_SHARE")) { // for cross-checking with merge.py
            QFile out(qEnvironmentVariable("WCX_DUMP_SHARE"));
            if (out.open(QIODevice::WriteOnly))
                out.write(up.shareString.toLatin1());
        }
        QCOMPARE(up.info.uid, QStringLiteral("fff000aaa111bbb2"));
        QCOMPARE(up.info.rev, 42);
        QCOMPARE(up.info.sources, 3); // "empty" has no samples
        QCOMPARE(up.info.vendors, 1);
        QCOMPARE(up.info.trainers, 1);
        QCOMPARE(up.mapNames.value(1429), QStringLiteral("Wald von Elwynn"));

        // with line breaks inserted, as when copied from a chat window
        QString wrapped = up.shareString;
        wrapped.insert(20, "\n  ");
        LuaValue back = decodeShareString(wrapped);
        QCOMPARE(QByteArray::fromStdString(serialize(back)), readFixture("WorldCodex.expected.ser"));

        LuaValue raw = decodeShareString(encodeShareString(back, false));
        QVERIFY(raw == back);
    }

    // Deltas (interface.md §3.6): only records with rv > base, price days from the base's seal day.
    void buildsDeltaUploads() {
        const std::string_view text = R"(WorldCodexDB = {
            meta = { uid = "abcd1234abcd1234", rev = 50, sealed = 50, rvInit = true, saved = 1763424100,
                     sealedAt = { [40] = 1762992005 } },
            sources = {
                [1] = { name = "Old", kind = "mob", kills = 5, attempts = 5, loot = {}, rv = 30 },
                [2] = { name = "New", kind = "mob", kills = 3, attempts = 3, loot = {}, rv = 45 },
                [3] = { name = "No rv", kind = "herb", attempts = 2, loot = {} },
            },
            items = { [10] = { n = "Old item", rv = 10 }, [11] = { n = "New item", rv = 41 } },
            ah = {
                [10] = { last = { t = 1, md = 5 }, rv = 50,
                         hd = "20390:1,2,3,4,5,1;20404:1,2,3,4,5,1;20405:1,2,3,4,5,1;20410:1,2,3,4,5,1" },
                [11] = { last = { t = 1, md = 5 }, rv = 40 },
            },
            vendors = { [5] = { nm = "V", i = { [10] = { p = 1 } }, rv = 20 } },
        })";
        // saved on day 20410, base 40 sealed on day 20405
        const auto dayKeys = [](const LuaValue &days) {
            QList<int> out;
            for (const auto &[day, d] : days.table())
                out << static_cast<int>(day.number());
            return out;
        };

        PreparedUpload up = prepareUploadFromText(text, DeltaBase{QStringLiteral("abcd1234abcd1234"), 40});
        QCOMPARE(up.nextBase, std::optional<qint64>(50));
        LuaValue snap = decodeShareString(up.shareString);
        QCOMPARE(snap["v"].toNumber(), 2.0);
        QCOMPARE(snap["base"].toNumber(), 40.0);
        QCOMPARE(up.info.base, std::optional<qint64>(40));
        QVERIFY(!snap["src"].has(1));
        QVERIFY(snap["src"].has(2));
        QVERIFY(snap["src"].has(3)); // no rv: counts as changed
        QVERIFY(!snap["it"].has(10));
        QVERIFY(snap["it"].has(11));
        QVERIFY(snap["ah"].has(10));
        QVERIFY(!snap["ah"].has(11)); // rv 40 is in the base
        QCOMPARE(dayKeys(snap["ahd"][10]), (QList<int>{20405, 20410}));
        QVERIFY(snap["vd"].table().empty());

        // unknown seal time: the last 14 days
        snap = decodeShareString(
            prepareUploadFromText(text, DeltaBase{QStringLiteral("abcd1234abcd1234"), 44}).shareString);
        QCOMPARE(dayKeys(snap["ahd"][10]), (QList<int>{20404, 20405, 20410}));

        // another installation, nothing newer than the base, or no base: a full upload with every day
        for (const auto &base : {std::optional<DeltaBase>(DeltaBase{QStringLiteral("ffff0000ffff0000"), 40}),
                                 std::optional<DeltaBase>(DeltaBase{QStringLiteral("abcd1234abcd1234"), 50}),
                                 std::optional<DeltaBase>()}) {
            snap = decodeShareString(prepareUploadFromText(text, base).shareString);
            QCOMPARE(snap["v"].toNumber(), 1.0);
            QVERIFY(!snap.has("base"));
            QCOMPARE(snap["src"].table().size(), size_t{3});
            QCOMPARE(dayKeys(snap["ahd"][10]).size(), 4);
        }

        // addon without change tracking: never a delta, and no base for one
        const std::string old = std::string(text).replace(std::string(text).find("rvInit = true"), 13, "rvInit = nil");
        up = prepareUploadFromText(old, DeltaBase{QStringLiteral("abcd1234abcd1234"), 40});
        QCOMPARE(decodeShareString(up.shareString)["v"].toNumber(), 1.0);
        QVERIFY(!up.nextBase);
    }

    // A share string written by the addon itself (from merge.py's tests, old IDB1 prefix).
    void decodesAddonString() {
        const QString share = QStringLiteral(
            "IDB1:R:"
            "e3MzOnVpZHMxNjphYmMxMjNkZWY0NTY3ODkwczE6dm4xO3MxOnRuMTcwMDAwMTAwMDtzMzpzcmN7czc6Z286MTYxN3tzMjpzcHt9"
            "czE6a3M0OmhlcmJzMTpubjEyO3MxOmx7bjc2NTt7bjE7bjEyO24yO24zMDt9fXMyOm5tczEwOlNpbHZlcmxlYWZzMTptbjA7fW4xMjM0O3"
            "tz"
            "MjpzcHtuMTQyOTt7bjQxNjE7bjE7fX1zMTprczM6bW9iczE6bm40MDtzMTpse24xMDA7e24xO24xMDtuMjtuMTU7fX1zMjpubXM2OktvYm"
            "9s"
            "ZHMxOm1uODAwO319czM6cmV2bjU7fQ==");
        LuaValue snap = decodeShareString(share);
        QCOMPARE(snap["uid"].toString(), std::string("abc123def4567890"));
        QCOMPARE(snap["src"]["go:1617"]["k"].toString(), std::string("herb"));
        QCOMPARE(snap["src"][1234]["sp"][1429][4161].toNumber(), 1.0);
    }

    void rejectsForeignText() {
        QVERIFY_THROWS_EXCEPTION(std::runtime_error, decodeShareString("hello"));
        QVERIFY_THROWS_EXCEPTION(std::runtime_error, decodeShareString("WCX1:Z:!!!!"));
        QVERIFY_THROWS_EXCEPTION(std::runtime_error, decodeShareString("WCX1:R:e24xOw==XX")); // "{n1;" + junk
    }

    void itemStatSearch() {
        QJsonObject item = QJsonDocument::fromJson(R"({"id": 1, "name": "Ring of Might", "quality": 3,
            "item_level": 40, "required_level": 35, "equip_slot": "INVTYPE_FINGER", "class_id": 4,
            "stats": {"ITEM_MOD_STRENGTH_SHORT": 8, "ITEM_MOD_STAMINA_SHORT": 5}})")
                               .object();
        SearchCriteria c;
        c.stats = {{"ITEM_MOD_STRENGTH_SHORT", 5, std::nullopt}, {"ITEM_MOD_STAMINA_SHORT", 5, 6}};
        QVERIFY(schema::matches(EntityType::Item, item, c));
        c.stats.append({"ITEM_MOD_AGILITY_SHORT", 1, std::nullopt});
        QVERIFY(!schema::matches(EntityType::Item, item, c));
        c.statsMatchAll = false;
        QVERIFY(schema::matches(EntityType::Item, item, c));
        c.stats.clear();
        c.values["slot"] = "INVTYPE_FINGER";
        c.values["quality"] = "3";
        c.values["reqlvl.max"] = 35;
        QVERIFY(schema::matches(EntityType::Item, item, c));
        c.values["reqlvl.max"] = 30;
        QVERIFY(!schema::matches(EntityType::Item, item, c));
        QVERIFY(schema::needsCatalog(EntityType::Item, c));

        SearchCriteria online;
        online.values["search"] = "Ring";
        QVERIFY(!schema::needsCatalog(EntityType::Item, online));
        QCOMPARE(schema::serverQuery(EntityType::Item, online).queryItemValue("search"), QStringLiteral("Ring"));
        // each loot source has its own endpoint; quests filter "repeats" on the server
        QCOMPARE(schema::entity(EntityType::Quest).endpoint, QStringLiteral("quests"));
        QCOMPARE(schema::entity(EntityType::Profession).endpoint, QStringLiteral("professions"));
        SearchCriteria daily;
        daily.values["repeats"] = "daily";
        QVERIFY(!schema::needsCatalog(EntityType::Quest, daily));
        QCOMPARE(schema::serverQuery(EntityType::Quest, daily).queryItemValue("repeats"), QStringLiteral("daily"));
        QVERIFY(!schema::matches(EntityType::Quest, QJsonObject{{"repeats", QJsonValue::Null}}, daily));
        SearchCriteria herbs;
        herbs.values["kind"] = "herb";
        QCOMPARE(schema::serverQuery(EntityType::Profession, herbs).queryItemValue("kind"), QStringLiteral("herb"));
        QVERIFY(schema::matches(EntityType::Profession, QJsonObject{{"kind", "herb"}, {"name", "Peacebloom"}}, herbs));
    }

    void newApiFilters() {
        const QJsonObject piece{{"id", 6473}, {"name", "Armor of the Fang"}, {"item_set_id", 162}};
        const QJsonObject loose{{"id", 25}, {"name", "Worn Shortsword"}, {"item_set_id", QJsonValue::Null}};
        SearchCriteria inSet;
        inSet.values["inSet"] = true;
        QVERIFY(schema::needsCatalog(EntityType::Item, inSet));
        QVERIFY(schema::matches(EntityType::Item, piece, inSet));
        QVERIFY(!schema::matches(EntityType::Item, loose, inSet));
        SearchCriteria set;
        set.values["set"] = "162";
        QVERIFY(schema::matches(EntityType::Item, piece, set));
        set.values["set"] = "186";
        QVERIFY(!schema::matches(EntityType::Item, piece, set));

        // turned_in is filtered by the server, and locally from the catalog
        SearchCriteria logOnly;
        logOnly.values["turnedIn"] = "0";
        QVERIFY(!schema::needsCatalog(EntityType::Quest, logOnly));
        QCOMPARE(schema::serverQuery(EntityType::Quest, logOnly).queryItemValue("turned_in"), QStringLiteral("0"));
        QVERIFY(schema::matches(EntityType::Quest, QJsonObject{{"samples", 0}}, logOnly));
        QVERIFY(!schema::matches(EntityType::Quest, QJsonObject{{"samples", 3}}, logOnly));
        SearchCriteria dungeon;
        dungeon.values["tag"] = "Dungeon";
        dungeon.values["elite"] = true;
        QVERIFY(schema::matches(EntityType::Quest, QJsonObject{{"tag", "Dungeon"}, {"is_elite", true}}, dungeon));
        QVERIFY(!schema::matches(EntityType::Quest, QJsonObject{{"tag", "Dungeon"}, {"is_elite", false}}, dungeon));

        SearchCriteria beasts;
        beasts.values["creature"] = "1";
        QVERIFY(schema::matches(EntityType::Npc, QJsonObject{{"creature_type_id", 1}}, beasts));
        QVERIFY(!schema::matches(EntityType::Npc, QJsonObject{{"creature_type_id", 7}}, beasts));
        QVERIFY(!schema::matches(EntityType::Npc, QJsonObject{{"creature_type_id", QJsonValue::Null}}, beasts));
        QCOMPARE(game::factionName(72), QStringLiteral("Stormwind"));
        QCOMPARE(game::factionName(99999), QStringLiteral("Faction 99999"));
    }
    void comparesVersions() {
        using update::compareVersions;
        QCOMPARE(compareVersions(u"1.2.0", u"1.2.0"), 0);
        QCOMPARE(compareVersions(u"v1.2", u"1.2.0"), 0);
        QCOMPARE(compareVersions(u"1.10.0", u"1.9.3"), 1);
        QCOMPARE(compareVersions(u"0.1.0", u"1.0.0"), -1);
        QCOMPARE(compareVersions(u"1.2.0-beta.1", u"1.2.0"), -1);
        QCOMPARE(compareVersions(u"1.2.0-beta.2", u"1.2.0-beta.10"), -1);
        QCOMPARE(compareVersions(u"1.2.0-beta.2", u"1.2.0-rc.1"), -1);
        QCOMPARE(compareVersions(u"1.2.0-1", u"1.2.0-alpha"), -1);
        QCOMPARE(compareVersions(u"1.2.0-beta", u"1.2.0-beta.1"), -1);
        QCOMPARE(compareVersions(u"1.2.0+build5", u"1.2.0"), 0);
        QCOMPARE(compareVersions(u"v1.0.0-RC2", u"v1.0.0-RC10"), -1);
        QCOMPARE(compareVersions(u"v1.0.0-RC2", u"1.0.0-rc2"), 0);
        QCOMPARE(compareVersions(u"v1.0.0-RC2", u"v1.0.0"), -1);
        QVERIFY(update::isPrerelease(u"v1.2.0-rc.1"));
        QVERIFY(!update::isPrerelease(u"1.2.0"));
    }

    void picksNewestRelease() {
        auto release = [](const QString &tag, bool pre, bool draft = false) {
            return QJsonObject{
                {"tag_name", tag},
                {"prerelease", pre},
                {"draft", draft},
                {"body", "notes " + tag},
                {"html_url", "https://github.com/o/r/releases/tag/" + tag},
                {"assets",
                 QJsonArray{
                     QJsonObject{{"name", "WorldCodex-" + tag + "-Linux-x86_64.AppImage"},
                                 {"browser_download_url", "https://example.invalid/" + tag + "/app"},
                                 {"size", 1234}},
                     QJsonObject{{"name", "SHA256SUMS"}, {"browser_download_url", "https://example.invalid/sums"}},
                     QJsonObject{{"name", "SHA256SUMS.sig"}, {"browser_download_url", "https://example.invalid/sig"}},
                 }},
            };
        };
        const QJsonArray list{release("v1.4.0", false, true), release("v1.3.0-beta.1", true), release("v1.2.0", false),
                              release("v1.1.0", false), release("not-a-version", false)};
        const QString suffix = QStringLiteral("-Linux-x86_64.AppImage");

        update::Release r = update::pickRelease(list, "1.1.0", false, suffix);
        QCOMPARE(r.version, QStringLiteral("1.2.0"));
        QCOMPARE(r.assetName, QStringLiteral("WorldCodex-v1.2.0-Linux-x86_64.AppImage"));
        QCOMPARE(r.assetSize, 1234);
        QCOMPARE(r.checksumsUrl, QUrl("https://example.invalid/sums"));
        QCOMPARE(r.signatureUrl, QUrl("https://example.invalid/sig"));
        QCOMPARE(r.notes, QStringLiteral("notes v1.2.0"));

        QCOMPARE(update::pickRelease(list, "1.1.0", true, suffix).version, QStringLiteral("1.3.0-beta.1"));
        QVERIFY(!update::pickRelease(list, "1.2.0", false, suffix).isValid());
        // no build for this platform (yet): not offered
        QVERIFY(!update::pickRelease(list, "1.1.0", false, "-macOS.dmg").isValid());
        // without a platform suffix the newest release is still offered, to point to its page
        QCOMPARE(update::pickRelease(list, "1.1.0", false, QString()).version, QStringLiteral("1.2.0"));

        // the newest release lacks this platform's build: fall back to the newest one that has it
        QJsonObject withoutBuild = release("v1.5.0", false);
        withoutBuild["assets"] = QJsonArray{
            QJsonObject{{"name", "WorldCodex-v1.5.0-Windows-x64.zip"},
                        {"browser_download_url", "https://example.invalid/w"}},
            QJsonObject{{"name", "SHA256SUMS"}, {"browser_download_url", "https://example.invalid/sums"}},
        };
        QJsonArray partial = list;
        partial.prepend(withoutBuild);
        QCOMPARE(update::pickRelease(partial, "1.1.0", false, suffix).version, QStringLiteral("1.2.0"));
        QCOMPARE(update::pickRelease(partial, "1.1.0", false, "-Windows-x64.zip").version, QStringLiteral("1.5.0"));
    }

    void verifiesSignedChecksums() {
        // made with: openssl genpkey -algorithm ed25519; openssl pkeyutl -sign -rawin
        const QByteArray sums = "abc123  WorldCodex-v9.9.9-Linux-x86_64.AppImage\n";
        const QByteArray key = "c5IWnnvYuBzP1zs4ygDhWFFPRbUad7VWBWZpBo6d+tA=";
        const QByteArray sig =
            "+LOchdWopNnqodpy/ltsvqSYAnRhDOG72BkuMsMjE4mOz8lRtnLdc5xlmfvttSxjKKqYzV+cTMQ4beU9VGBxBg==\n";
        QVERIFY(update::verifySignature(sums, sig, key));
        QVERIFY(!update::verifySignature(sums + "x", sig, key));
        QVERIFY(!update::verifySignature(sums, sig, "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA="));
        QVERIFY(!update::verifySignature(sums, "not base64!", key));
        QVERIFY(!update::verifySignature(sums, sig, QByteArray()));

        const QByteArray hash(64, 'A');
        const auto parsed =
            update::parseChecksums(hash + "  a.zip\n" + QByteArray(64, 'b') + " *b c.AppImage\r\nbad line\n");
        QCOMPARE(parsed.size(), 2);
        QCOMPARE(parsed.value("a.zip"), QByteArray(64, 'a'));
        QCOMPARE(parsed.value("b c.AppImage"), QByteArray(64, 'b'));
    }

    void extractsZip() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QByteArray big = QByteArray("WorldCodex ").repeated(5000);
        ZipWriter w;
        w.add("App/", {}, false);
        w.add("App/WorldCodex.exe", "MZ stored", false);
        w.add(R"(App\plugins\platforms\qwindows.dll)", big, true); // Windows-style separators
        w.add("App/empty.txt", {}, true);
        const QString zip = dir.filePath("a.zip");
        QVERIFY(writeFile(zip, w.finish()));

        QString error;
        QVERIFY2(update::extractZip(zip, dir.filePath("out"), &error), qPrintable(error));
        QFile exe(dir.filePath("out/App/WorldCodex.exe"));
        QVERIFY(exe.open(QIODevice::ReadOnly));
        QCOMPARE(exe.readAll(), QByteArray("MZ stored"));
        QFile dll(dir.filePath("out/App/plugins/platforms/qwindows.dll"));
        QVERIFY(dll.open(QIODevice::ReadOnly));
        QCOMPARE(dll.readAll(), big);
        QVERIFY(QFileInfo::exists(dir.filePath("out/App/empty.txt")));

        for (const QByteArray &evil :
             {QByteArray("../evil.txt"), QByteArray("/abs.txt"), QByteArray("a/../../x"), QByteArray("C:/x.txt")}) {
            ZipWriter bad;
            bad.add(evil, "x", false);
            const QString badZip = dir.filePath("bad.zip");
            QVERIFY(writeFile(badZip, bad.finish()));
            QVERIFY2(!update::extractZip(badZip, dir.filePath("bad"), &error), evil.constData());
        }
        QVERIFY(!QFileInfo::exists(dir.filePath("evil.txt")));

        QVERIFY(writeFile(zip, "this is not a zip file"));
        QVERIFY(!update::extractZip(zip, dir.filePath("out2"), &error));
    }
};

QTEST_GUILESS_MAIN(CoreTest)
#include "tst_core.moc"
