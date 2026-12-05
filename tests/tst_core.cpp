#include "core/GameData.h"
#include "core/SavedVariables.h"
#include "core/SearchSchema.h"
#include "core/ShareString.h"

#include <QFile>
#include <QJsonDocument>
#include <QTest>
#include <clocale>

using namespace wcx;

namespace {
QByteArray readFixture(const QString &name) {
    QFile f(QStringLiteral(WCX_TEST_DATA "/") + name);
    if (!f.open(QIODevice::ReadOnly))
        qFatal("missing fixture %s", qPrintable(name));
    return f.readAll();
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
};

QTEST_GUILESS_MAIN(CoreTest)
#include "tst_core.moc"
