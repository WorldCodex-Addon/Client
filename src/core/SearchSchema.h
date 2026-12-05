#pragma once

#include "GameData.h"

#include <QColor>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QUrlQuery>
#include <QVariant>
#include <functional>
#include <optional>

namespace wcx {

// What the browser can search for. Mobs, quests, professions and containers are the four kinds of loot source.
enum class EntityType { Item, Mob, Quest, Profession, Container, Npc, Vendor, Trainer, Recipe, Spell };

struct EntityInfo {
    EntityType type = EntityType::Item;
    QString key;      // stable id, e.g. "items", "quests"
    QString label;    // "Items"
    QString endpoint; // API list endpoint and catalog key, e.g. "items", "mobs"
    QString linkScheme; // detail link host: wcx:<linkScheme>/<id>
};

// One input of the dynamic search form.
struct FieldDef {
    enum class Kind { Text, Range, Choice, Flag, Stats };
    QString id;
    QString label;
    Kind kind = Kind::Text;
    QString placeholder;
    QList<game::Option> options; // Choice: value, label ("" = any is added by the form)
    QString serverParam; // non-empty: the API filters on it, so it works without the catalog
    bool advanced = false; // shown in the "Advanced filters" section
    // Range: the user enters values in display units, the data is stored as value * scale
    double scale = 1;
    int decimals = 0;
    double minimum = 0, maximum = 1e9;
    QString suffix;
};

struct StatCondition {
    QString key;
    std::optional<double> min, max;
};

// Values of a filled-in form. Range fields use "<id>.min" / "<id>.max".
struct SearchCriteria {
    QHash<QString, QVariant> values;
    QList<StatCondition> stats;
    bool statsMatchAll = true;

    bool isSet(const QString &id) const;
    QString text(const QString &id) const { return values.value(id).toString().trimmed(); }
    std::optional<double> number(const QString &id) const;
};

struct ColumnDef {
    QString label;
    std::function<QVariant(const QJsonObject &)> display;
    std::function<QVariant(const QJsonObject &)> sortKey; // defaults to display
    std::function<QColor(const QJsonObject &)> color;     // optional text color
    Qt::Alignment alignment = Qt::AlignLeft | Qt::AlignVCenter;
};

namespace schema {

const QList<EntityInfo> &entities();
const EntityInfo &entity(EntityType type);
std::optional<EntityType> typeFromKey(const QString &key);

QList<FieldDef> fields(EntityType type);
QList<ColumnDef> columns(EntityType type);

// Query for the online list endpoint (only the filters the API supports).
QUrlQuery serverQuery(EntityType type, const SearchCriteria &c);
// True when the criteria use filters that only the local catalog can apply.
bool needsCatalog(EntityType type, const SearchCriteria &c);
// Local filtering over a catalog record (all filters).
bool matches(EntityType type, const QJsonObject &o, const SearchCriteria &c);

QString detailLink(EntityType type, const QJsonObject &rec);
QString displayName(const QJsonObject &rec, const QString &locale = {});

} // namespace schema
} // namespace wcx
