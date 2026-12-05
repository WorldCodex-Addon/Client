#include "GameData.h"

#include <QCoreApplication>
#include <QMutex>
#include <algorithm>
#include <cstdlib>

namespace wcx::game {

namespace {

QMutex mapMutex;

QHash<int, QString> &maps() {
    // Classic uiMapIDs (the ids the addon records). Names learned from SavedVariables are added.
    // clang-format off: hand-aligned table
    static QHash<int, QString> m{
        {1411, "Durotar"},           {1412, "Mulgore"},          {1413, "The Barrens"},
        {1414, "Kalimdor"},          {1415, "Eastern Kingdoms"}, {1416, "Alterac Mountains"},
        {1417, "Arathi Highlands"},  {1418, "Badlands"},         {1419, "Blasted Lands"},
        {1420, "Tirisfal Glades"},   {1421, "Silverpine Forest"}, {1422, "Western Plaguelands"},
        {1423, "Eastern Plaguelands"}, {1424, "Hillsbrad Foothills"}, {1425, "The Hinterlands"},
        {1426, "Dun Morogh"},        {1427, "Searing Gorge"},    {1428, "Burning Steppes"},
        {1429, "Elwynn Forest"},     {1430, "Deadwind Pass"},    {1431, "Duskwood"},
        {1432, "Loch Modan"},        {1433, "Redridge Mountains"}, {1434, "Stranglethorn Vale"},
        {1435, "Swamp of Sorrows"},  {1436, "Westfall"},         {1437, "Wetlands"},
        {1438, "Teldrassil"},        {1439, "Darkshore"},        {1440, "Ashenvale"},
        {1441, "Thousand Needles"},  {1442, "Stonetalon Mountains"}, {1443, "Desolace"},
        {1444, "Feralas"},           {1445, "Dustwallow Marsh"}, {1446, "Tanaris"},
        {1447, "Azshara"},           {1448, "Felwood"},          {1449, "Un'Goro Crater"},
        {1450, "Moonglade"},         {1451, "Silithus"},         {1452, "Winterspring"},
        {1453, "Stormwind City"},    {1454, "Orgrimmar"},        {1455, "Ironforge"},
        {1456, "Thunder Bluff"},     {1457, "Darnassus"},        {1458, "Undercity"},
        {1459, "Alterac Valley"},    {1460, "Warsong Gulch"},    {1461, "Arathi Basin"},
    };
    // clang-format on
    return m;
}

QString tr(const char *s) { return QCoreApplication::translate("game", s); }

} // namespace

QString mapName(int mapId) {
    {
        QMutexLocker lock(&mapMutex);
        auto it = maps().constFind(mapId);
        if (it != maps().constEnd())
            return it.value();
    }
    if (mapId < 0)
        return tr("Instance %1").arg(-mapId);
    return tr("Map %1").arg(mapId);
}

void addMapNames(const QHash<int, QString> &names) {
    QMutexLocker lock(&mapMutex);
    for (auto it = names.begin(); it != names.end(); ++it)
        if (!it.value().isEmpty())
            maps().insert(it.key(), it.value());
}

QList<QPair<int, QString>> knownMaps() {
    QMutexLocker lock(&mapMutex);
    QList<QPair<int, QString>> out;
    for (auto it = maps().begin(); it != maps().end(); ++it)
        out.append({it.key(), it.value()});
    std::sort(out.begin(), out.end(), [](const auto &a, const auto &b) { return a.second < b.second; });
    return out;
}

QList<QColor> &qualityPalette() {
    // the game's colors, as on a dark background
    static QList<QColor> p{QColor("#9d9d9d"), QColor("#ffffff"), QColor("#1eff00"), QColor("#0070dd"),
                           QColor("#a335ee"), QColor("#ff8000"), QColor("#e6cc80"), QColor("#00ccff")};
    return p;
}

void setQualityPalette(const QList<QColor> &colors) {
    if (colors.size() >= 8)
        qualityPalette() = colors;
}

QColor qualityColor(int q) { return q >= 0 && q < qualityPalette().size() ? qualityPalette()[q] : QColor(); }

QString qualityName(int q) {
    static const char *names[] = {"Poor", "Common", "Uncommon", "Rare", "Epic", "Legendary", "Artifact", "Heirloom"};
    return q >= 0 && q < 8 ? tr(names[q]) : QString();
}

QList<Option> qualities() {
    QList<Option> out;
    for (int q = 0; q <= 7; ++q)
        out.append({QString::number(q), qualityName(q)});
    return out;
}

QList<Option> knownStats() {
    // Keys as C_Item.GetItemStats returns them (global string names, the same in every locale).
    static const QList<Option> stats{
        {"ITEM_MOD_STAMINA_SHORT", "Stamina"},
        {"ITEM_MOD_STRENGTH_SHORT", "Strength"},
        {"ITEM_MOD_AGILITY_SHORT", "Agility"},
        {"ITEM_MOD_INTELLECT_SHORT", "Intellect"},
        {"ITEM_MOD_SPIRIT_SHORT", "Spirit"},
        {"RESISTANCE0_NAME", "Armor"},
        {"ITEM_MOD_HEALTH_SHORT", "Health"},
        {"ITEM_MOD_MANA_SHORT", "Mana"},
        {"ITEM_MOD_HEALTH_REGENERATION_SHORT", "Health per 5 sec."},
        {"ITEM_MOD_MANA_REGENERATION_SHORT", "Mana per 5 sec."},
        {"ITEM_MOD_ATTACK_POWER_SHORT", "Attack Power"},
        {"ITEM_MOD_RANGED_ATTACK_POWER_SHORT", "Ranged Attack Power"},
        {"ITEM_MOD_FERAL_ATTACK_POWER_SHORT", "Feral Attack Power"},
        {"ITEM_MOD_SPELL_POWER_SHORT", "Spell Power"},
        {"ITEM_MOD_SPELL_HEALING_DONE_SHORT", "Healing"},
        {"ITEM_MOD_SPELL_DAMAGE_DONE_SHORT", "Spell Damage"},
        {"ITEM_MOD_CRIT_RATING_SHORT", "Critical Strike"},
        {"ITEM_MOD_CRIT_SPELL_RATING_SHORT", "Spell Critical Strike"},
        {"ITEM_MOD_HIT_RATING_SHORT", "Hit"},
        {"ITEM_MOD_HIT_SPELL_RATING_SHORT", "Spell Hit"},
        {"ITEM_MOD_HASTE_RATING_SHORT", "Haste"},
        {"ITEM_MOD_DEFENSE_SKILL_RATING_SHORT", "Defense"},
        {"ITEM_MOD_DODGE_RATING_SHORT", "Dodge"},
        {"ITEM_MOD_PARRY_RATING_SHORT", "Parry"},
        {"ITEM_MOD_BLOCK_RATING_SHORT", "Block"},
        {"ITEM_MOD_BLOCK_VALUE_SHORT", "Block Value"},
        {"ITEM_MOD_SPELL_PENETRATION_SHORT", "Spell Penetration"},
        {"RESISTANCE1_NAME", "Holy Resistance"},
        {"RESISTANCE2_NAME", "Fire Resistance"},
        {"RESISTANCE3_NAME", "Nature Resistance"},
        {"RESISTANCE4_NAME", "Frost Resistance"},
        {"RESISTANCE5_NAME", "Shadow Resistance"},
        {"RESISTANCE6_NAME", "Arcane Resistance"},
        {"ITEM_MOD_DAMAGE_PER_SECOND_SHORT", "Damage per Second"},
        {"EMPTY_SOCKET_RED", "Red Socket"},
        {"EMPTY_SOCKET_YELLOW", "Yellow Socket"},
        {"EMPTY_SOCKET_BLUE", "Blue Socket"},
        {"EMPTY_SOCKET_META", "Meta Socket"},
    };
    return stats;
}

QString statLabel(const QString &key) {
    for (const auto range = knownStats(); const auto &[k, label] : range)
        if (k == key)
            return label;
    // unknown key: ITEM_MOD_FOO_BAR_SHORT -> Foo Bar
    QString s = key;
    s.remove(QStringLiteral("ITEM_MOD_")).remove(QStringLiteral("_SHORT"));
    QStringList words = s.toLower().split('_', Qt::SkipEmptyParts);
    for (auto &w : words)
        w[0] = w[0].toUpper();
    return words.join(' ');
}

QList<Option> equipSlots() {
    static const QList<Option> list{
        {"INVTYPE_HEAD", "Head"},
        {"INVTYPE_NECK", "Neck"},
        {"INVTYPE_SHOULDER", "Shoulder"},
        {"INVTYPE_CLOAK", "Back"},
        {"INVTYPE_CHEST", "Chest"},
        {"INVTYPE_ROBE", "Chest (robe)"},
        {"INVTYPE_BODY", "Shirt"},
        {"INVTYPE_TABARD", "Tabard"},
        {"INVTYPE_WRIST", "Wrist"},
        {"INVTYPE_HAND", "Hands"},
        {"INVTYPE_WAIST", "Waist"},
        {"INVTYPE_LEGS", "Legs"},
        {"INVTYPE_FEET", "Feet"},
        {"INVTYPE_FINGER", "Finger"},
        {"INVTYPE_TRINKET", "Trinket"},
        {"INVTYPE_WEAPON", "One-Hand"},
        {"INVTYPE_2HWEAPON", "Two-Hand"},
        {"INVTYPE_WEAPONMAINHAND", "Main Hand"},
        {"INVTYPE_WEAPONOFFHAND", "Off Hand"},
        {"INVTYPE_SHIELD", "Shield"},
        {"INVTYPE_HOLDABLE", "Held In Off-hand"},
        {"INVTYPE_RANGED", "Ranged"},
        {"INVTYPE_RANGEDRIGHT", "Ranged (wand/gun)"},
        {"INVTYPE_THROWN", "Thrown"},
        {"INVTYPE_RELIC", "Relic"},
        {"INVTYPE_AMMO", "Ammo"},
        {"INVTYPE_BAG", "Bag"},
        {"INVTYPE_QUIVER", "Quiver"},
    };
    return list;
}

QString equipSlotLabel(const QString &inv) {
    if (inv.isEmpty() || inv == QLatin1String("INVTYPE_NON_EQUIP_IGNORE") || inv == QLatin1String("INVTYPE_NON_EQUIP"))
        return {};
    for (const auto range = equipSlots(); const auto &[k, label] : range)
        if (k == inv)
            return label;
    return inv;
}

QList<Option> itemClasses() {
    static const QList<Option> classes{
        {"0", "Consumable"}, {"1", "Container"},  {"2", "Weapon"},      {"4", "Armor"},
        {"5", "Reagent"},    {"6", "Projectile"}, {"7", "Trade Goods"}, {"9", "Recipe"},
        {"11", "Quiver"},    {"12", "Quest"},     {"13", "Key"},        {"15", "Miscellaneous"},
    };
    return classes;
}

QString itemClassName(int classId) {
    for (const auto range = itemClasses(); const auto &[k, label] : range)
        if (k.toInt() == classId)
            return label;
    return tr("Class %1").arg(classId);
}

QString itemSubclassName(int classId, int subclassId) {
    // Classic Era ids (ItemSubClass.dbc)
    static const QHash<int, QHash<int, QString>> names{
        {0,
         {{0, "Consumable"},
          {1, "Potion"},
          {2, "Elixir"},
          {3, "Flask"},
          {4, "Scroll"},
          {5, "Food & Drink"},
          {6, "Item Enhancement"},
          {7, "Bandage"},
          {8, "Other"}}},
        {1,
         {{0, "Bag"},
          {1, "Soul Bag"},
          {2, "Herb Bag"},
          {3, "Enchanting Bag"},
          {4, "Engineering Bag"},
          {5, "Gem Bag"},
          {6, "Mining Bag"},
          {7, "Leatherworking Bag"}}},
        {2, {{0, "Axe"},          {1, "Axe"},
             {2, "Bow"},          {3, "Gun"},
             {4, "Mace"},         {5, "Mace"},
             {6, "Polearm"},      {7, "Sword"},
             {8, "Sword"},        {10, "Staff"},
             {11, "Exotic"},      {12, "Exotic"},
             {13, "Fist Weapon"}, {14, "Miscellaneous"},
             {15, "Dagger"},      {16, "Thrown"},
             {17, "Spear"},       {18, "Crossbow"},
             {19, "Wand"},        {20, "Fishing Pole"}}},
        {4,
         {{0, "Miscellaneous"},
          {1, "Cloth"},
          {2, "Leather"},
          {3, "Mail"},
          {4, "Plate"},
          {5, "Buckler"},
          {6, "Shield"},
          {7, "Libram"},
          {8, "Idol"},
          {9, "Totem"},
          {10, "Sigil"},
          {11, "Relic"}}},
        {5, {{0, "Reagent"}}},
        {6, {{2, "Arrow"}, {3, "Bullet"}}},
        {7,
         {{0, "Trade Goods"},
          {1, "Parts"},
          {2, "Explosives"},
          {3, "Devices"},
          {4, "Jewelcrafting"},
          {5, "Cloth"},
          {6, "Leather"},
          {7, "Metal & Stone"},
          {8, "Meat"},
          {9, "Herb"},
          {10, "Elemental"},
          {11, "Other"},
          {12, "Enchanting"}}},
        {9,
         {{0, "Book"},
          {1, "Leatherworking"},
          {2, "Tailoring"},
          {3, "Engineering"},
          {4, "Blacksmithing"},
          {5, "Cooking"},
          {6, "Alchemy"},
          {7, "First Aid"},
          {8, "Enchanting"},
          {9, "Fishing"},
          {10, "Jewelcrafting"}}},
        {11, {{2, "Quiver"}, {3, "Ammo Pouch"}}},
        {12, {{0, "Quest"}}},
        {13, {{0, "Key"}, {1, "Lockpick"}}},
        {15, {{0, "Junk"}, {1, "Reagent"}, {2, "Pet"}, {3, "Holiday"}, {4, "Other"}, {5, "Mount"}}},
    };
    return names.value(classId).value(subclassId);
}

QString itemTypeName(int classId, int subclassId) {
    QString c = itemClassName(classId);
    const QString s = subclassId >= 0 ? itemSubclassName(classId, subclassId) : QString();
    if (s.isEmpty() || s == c)
        return c;
    // one- and two-handed weapons share a name in the tooltip; the type column tells them apart
    if (classId == 2 && (subclassId == 1 || subclassId == 5 || subclassId == 8))
        return QStringLiteral("%1 › %2").arg(c, tr("Two-Handed %1").arg(s));
    return QStringLiteral("%1 › %2").arg(c, s);
}

QList<Option> itemSubtypes() {
    static const QList<QPair<int, QList<int>>> order{
        {2, {0, 1, 4, 5, 7, 8, 15, 13, 6, 10, 2, 3, 18, 16, 19, 20, 14}},
        {4, {1, 2, 3, 4, 6, 7, 8, 9, 0}},
    };
    QList<Option> out;
    for (const auto &[cls, subs] : order)
        for (int sub : subs) {
            out.append({QStringLiteral("%1:%2").arg(cls).arg(sub), itemTypeName(cls, sub)});
        }
    return out;
}

QString bindTypeName(int bind) {
    switch (bind) {
    case 1:
        return tr("Binds when picked up");
    case 2:
        return tr("Binds when equipped");
    case 3:
        return tr("Binds when used");
    case 4:
        return tr("Quest item");
    default:
        return {};
    }
}

QList<Option> professionKinds() {
    static const QList<Option> kinds{
        {"herb", "Herb"},
        {"mine", "Mining node"},
        {"skin", "Skinning"},
        {"fish", "Fishing"},
        {"pickpocket", "Pickpocketing"},
        {"lockpick", "Lockbox"},
        {"disenchant", "Disenchanting"},
        {"mill", "Milling"},
        {"prospect", "Prospecting"},
        {"salvage", "Salvage"},
    };
    return kinds;
}

QList<Option> containerKinds() {
    static const QList<Option> kinds{
        {"object", "Object / chest"},
        {"container", "Container item"},
        {"other", "Other"},
    };
    return kinds;
}

QString lootKindLabel(const QString &kind) {
    if (kind == "mob")
        return QStringLiteral("Creature");
    if (kind == "quest")
        return QStringLiteral("Quest");
    for (const auto &list : {professionKinds(), containerKinds()})
        for (const auto &[k, label] : list)
            if (k == kind)
                return label;
    return kind;
}

QList<Option> professions() {
    static const QList<Option> p{
        {"alchemy", "Alchemy"},
        {"blacksmithing", "Blacksmithing"},
        {"enchanting", "Enchanting"},
        {"engineering", "Engineering"},
        {"leatherworking", "Leatherworking"},
        {"tailoring", "Tailoring"},
        {"cooking", "Cooking"},
        {"firstaid", "First Aid"},
        {"smelting", "Smelting"},
        {"mining", "Mining"},
        {"herbalism", "Herbalism"},
        {"skinning", "Skinning"},
        {"fishing", "Fishing"},
        {"jewelcrafting", "Jewelcrafting"},
        {"inscription", "Inscription"},
        {"poisons", "Poisons"},
    };
    return p;
}

QString professionLabel(const QString &key) {
    for (const auto range = professions(); const auto &[k, label] : range)
        if (k == key)
            return label;
    return key;
}

QList<Option> playerClasses() {
    static const QList<Option> c{
        {"WARRIOR", "Warrior"}, {"PALADIN", "Paladin"}, {"HUNTER", "Hunter"},
        {"ROGUE", "Rogue"},     {"PRIEST", "Priest"},   {"SHAMAN", "Shaman"},
        {"MAGE", "Mage"},       {"WARLOCK", "Warlock"}, {"DRUID", "Druid"},
    };
    return c;
}

QString playerClassLabel(const QString &token) {
    for (const auto range = playerClasses(); const auto &[k, label] : range)
        if (k == token)
            return label;
    return token;
}

QList<Option> locales() {
    static const QList<Option> l{
        {"enUS", "English (US)"}, {"enGB", "English (GB)"}, {"deDE", "Deutsch"},  {"frFR", "Français"},
        {"esES", "Español (ES)"}, {"esMX", "Español (MX)"}, {"itIT", "Italiano"}, {"ptBR", "Português"},
        {"ruRU", "Русский"},      {"koKR", "한국어"},       {"zhCN", "简体中文"}, {"zhTW", "繁體中文"},
    };
    return l;
}

QString factionName(int factionId) {
    static const QHash<int, QString> names{
        {21, "Booty Bay"},
        {47, "Ironforge"},
        {54, "Gnomeregan Exiles"},
        {59, "Thorium Brotherhood"},
        {67, "Horde"},
        {68, "Undercity"},
        {69, "Darnassus"},
        {70, "Syndicate"},
        {72, "Stormwind"},
        {76, "Orgrimmar"},
        {81, "Thunder Bluff"},
        {87, "Bloodsail Buccaneers"},
        {92, "Gelkis Clan Centaur"},
        {93, "Magram Clan Centaur"},
        {169, "Steamwheedle Cartel"},
        {270, "Zandalar Tribe"},
        {349, "Ravenholdt"},
        {369, "Gadgetzan"},
        {469, "Alliance"},
        {470, "Ratchet"},
        {509, "The League of Arathor"},
        {510, "The Defilers"},
        {529, "Argent Dawn"},
        {530, "Darkspear Trolls"},
        {576, "Timbermaw Hold"},
        {577, "Everlook"},
        {589, "Wintersaber Trainers"},
        {609, "Cenarion Circle"},
        {729, "Frostwolf Clan"},
        {730, "Stormpike Guard"},
        {749, "Hydraxian Waterlords"},
        {809, "Shen'dralar"},
        {889, "Warsong Outriders"},
        {890, "Silverwing Sentinels"},
        {909, "Darkmoon Faire"},
        {910, "Brood of Nozdormu"},
        {911, "Silvermoon City"},
        {922, "Tranquillien"},
        {930, "Exodar"},
        {932, "The Aldor"},
        {933, "The Consortium"},
        {934, "The Scryers"},
        {935, "The Sha'tar"},
        {941, "The Mag'har"},
        {942, "Cenarion Expedition"},
        {946, "Honor Hold"},
        {947, "Thrallmar"},
        {967, "The Violet Eye"},
        {970, "Sporeggar"},
        {978, "Kurenai"},
        {989, "Keepers of Time"},
        {990, "The Scale of the Sands"},
        {1011, "Lower City"},
        {1012, "Ashtongue Deathsworn"},
        {1015, "Netherwing"},
        {1031, "Sha'tari Skyguard"},
        {1038, "Ogri'la"},
        {1077, "Shattered Sun Offensive"},
    };
    return names.value(factionId, QStringLiteral("Faction %1").arg(factionId));
}

QList<Option> creatureTypes() {
    static const QList<Option> types{
        {"1", "Beast"},  {"2", "Dragonkin"},       {"3", "Demon"},      {"4", "Elemental"},  {"5", "Giant"},
        {"6", "Undead"}, {"7", "Humanoid"},        {"8", "Critter"},    {"9", "Mechanical"}, {"10", "Not specified"},
        {"11", "Totem"}, {"12", "Non-combat Pet"}, {"13", "Gas Cloud"},
    };
    return types;
}

QString creatureTypeName(int typeId) {
    for (const auto range = creatureTypes(); const auto &[k, label] : range)
        if (k.toInt() == typeId)
            return label;
    return QStringLiteral("Type %1").arg(typeId);
}

QString creatureFamilyName(int familyId) {
    static const QHash<int, QString> names{
        {1, "Wolf"},          {2, "Cat"},           {3, "Spider"},      {4, "Bear"},        {5, "Boar"},
        {6, "Crocolisk"},     {7, "Carrion Bird"},  {8, "Crab"},        {9, "Gorilla"},     {11, "Raptor"},
        {12, "Tallstrider"},  {15, "Felhunter"},    {16, "Voidwalker"}, {17, "Succubus"},   {19, "Doomguard"},
        {20, "Scorpid"},      {21, "Turtle"},       {23, "Imp"},        {24, "Bat"},        {25, "Hyena"},
        {26, "Owl"},          {27, "Wind Serpent"}, {29, "Felguard"},   {30, "Dragonhawk"}, {31, "Ravager"},
        {32, "Warp Stalker"}, {33, "Sporebat"},     {34, "Nether Ray"}, {35, "Serpent"},
    };
    return names.value(familyId, QStringLiteral("Family %1").arg(familyId));
}

QString money(qint64 copper) {
    const bool neg = copper < 0;
    copper = std::llabs(copper);
    const qint64 g = copper / 10000;
    const qint64 s = (copper / 100) % 100;
    const qint64 c = copper % 100;
    QStringList parts;
    if (g)
        parts << QStringLiteral("%1g").arg(g);
    if (s)
        parts << QStringLiteral("%1s").arg(s);
    if (c || parts.isEmpty())
        parts << QStringLiteral("%1c").arg(c);
    return (neg ? QStringLiteral("-") : QString()) + parts.join(' ');
}

QString moneyHtml(qint64 copper) {
    const bool neg = copper < 0;
    copper = std::llabs(copper);
    const qint64 g = copper / 10000;
    const qint64 s = (copper / 100) % 100;
    const qint64 c = copper % 100;
    QStringList parts;
    if (g)
        parts << QStringLiteral("%1<span style='color:#c9a227'>g</span>").arg(g);
    if (s)
        parts << QStringLiteral("%1<span style='color:#8f9aa3'>s</span>").arg(s);
    if (c || parts.isEmpty())
        parts << QStringLiteral("%1<span style='color:#b0703c'>c</span>").arg(c);
    return (neg ? QStringLiteral("-") : QString()) + parts.join(' ');
}

} // namespace wcx::game
