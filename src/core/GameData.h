#pragma once

#include <QColor>
#include <QHash>
#include <QList>
#include <QPair>
#include <QString>

// Static game knowledge the API does not carry: labels for ids and keys.
namespace wcx::game {

using Option = QPair<QString, QString>; // value, label

QString mapName(int mapId); // "Elwynn Forest", "Instance 389", "Map 1234"
void addMapNames(const QHash<int, QString> &names); // learned from SavedVariables (`maps`)
QList<QPair<int, QString>> knownMaps();

QColor qualityColor(int quality); // in the palette the UI set (readable on its background)
void setQualityPalette(const QList<QColor> &colors); // 8 colors, poor..heirloom
QString qualityName(int quality);
QList<Option> qualities();

QString statLabel(const QString &key); // ITEM_MOD_STAMINA_SHORT -> Stamina
QList<Option> knownStats();

QString equipSlotLabel(const QString &invType); // INVTYPE_TRINKET -> Trinket
QList<Option> equipSlots();

QString itemClassName(int classId);
// Subclass name as the game shows it (Plate, Sword, Potion, ...); empty when unknown.
QString itemSubclassName(int classId, int subclassId);
// "Armor › Plate", or the class name alone when the subclass adds nothing.
QString itemTypeName(int classId, int subclassId = -1);
// Weapon and armor subtypes for the subtype filter: values are "<class>:<subclass>".
QList<Option> itemSubtypes();
QList<Option> itemClasses();
QString bindTypeName(int bind);

// Kinds of the loot source endpoints: /professions and /containers have a "kind" field.
QList<Option> professionKinds();
QList<Option> containerKinds();
// Label for a profession or container kind, or a drop's source_type ("mob", "quest").
QString lootKindLabel(const QString &kind);

QList<Option> professions();
QString professionLabel(const QString &key);
QList<Option> playerClasses();
QString playerClassLabel(const QString &token);
QList<Option> locales();

// The game's faction ids (reputation changes): "Stormwind", or "Faction 1234" when unknown.
QString factionName(int factionId);
// The client's creature types and families (NPC facts): "Beast", "Wolf"; "Type 99" when unknown.
QString creatureTypeName(int typeId);
QList<Option> creatureTypes();
QString creatureFamilyName(int familyId);

// 12345 copper -> "1g 23s 45c" (plain text) / HTML with coin colors
QString money(qint64 copper);
QString moneyHtml(qint64 copper);

} // namespace wcx::game
