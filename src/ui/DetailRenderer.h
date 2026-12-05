#pragma once

#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QString>
#include <QUrl>

namespace wcx {

// Turns API records into rich-text pages (QTextDocument HTML subset). Links use the wcx: scheme:
//   wcx:item/<id> wcx:mob/<id> wcx:quest/<questId> wcx:profession/<id> wcx:container/<id> wcx:npc/<id>
//   wcx:vendor/<id> wcx:trainer/<id> wcx:recipe/<id> wcx:spell/<id> wcx:npckey/<key> wcx:mobkey/<key>
// One tab of a record page. key is stable across records ("overview", "sources", ...) so the
// view can keep the same tab open while the user moves from one record to the next.
struct DetailTab {
    QString key;
    QString label;
    QString html;
};

struct DetailPage {
    QString title;
    QString html;               // the whole page when there are no tabs
    QList<DetailTab> tabs;      // when not empty: shown one at a time, html is unused
    QHash<QUrl, QImage> images; // resources referenced by the html (spawn maps)
};

namespace render {
DetailPage item(const QJsonObject &item);
// type: "mob", "quest", "profession" or "container" (the API endpoint in the singular)
DetailPage lootSource(const QString &type, const QJsonObject &source);
DetailPage npc(const QJsonObject &npc);
DetailPage vendor(const QJsonObject &vendor);
DetailPage trainer(const QJsonObject &trainer);
DetailPage recipe(const QJsonObject &recipe);
DetailPage spell(const QJsonObject &spell);
DetailPage message(const QString &title, const QString &text);
DetailPage welcome();
} // namespace render

} // namespace wcx
