#pragma once

#include "SearchSchema.h"

#include <QDateTime>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <optional>

namespace wcx {

// Local copy of the API's list endpoints in SQLite. The API filters only by name, key, kind and
// profession; with the catalog every filter of the search form works (stats, levels, ...), and
// searching works offline. Downloads run page by page in the background, within the rate limit,
// and resume after a restart. Also keeps detail pages for offline viewing.
class Catalog : public QObject {
    Q_OBJECT
public:
    struct State {
        int count = 0;
        QDateTime syncedAt; // last completed download
        bool complete = false;
        int nextPage = 1; // resume point of an unfinished download
        int lastPage = 0;
        bool running = false;
    };

    static Catalog &instance();
    bool open(QString *error = nullptr);
    QString databasePath() const;

    static QStringList endpoints(); // items, mobs, quests, ...
    static QString endpointLabel(const QString &endpoint);

    State state(const QString &endpoint) const;
    bool isAvailable(const QString &endpoint) const;

    void download(const QString &endpoint); // starts, or resumes an unfinished one
    void cancel(const QString &endpoint);
    void clear(const QString &endpoint);

    // Local search; `total` gets the number of matches before `limit`.
    QList<QJsonObject> search(EntityType type, const SearchCriteria &c, int limit, int *total = nullptr);
    QStringList statKeys(); // every stat key seen in downloaded items

    void storeDetail(const QString &url, const QJsonDocument &doc);
    std::optional<QJsonDocument> cachedDetail(const QString &url) const;

signals:
    void progress(const QString &endpoint, int page, int lastPage);
    void finished(const QString &endpoint, bool ok, const QString &error);
    void changed(const QString &endpoint);

private:
    Catalog() = default;
    void fetchPage(const QString &endpoint, int page, qint64 gen);
    bool writeState(const QString &endpoint, const State &s, qint64 gen);
    qint64 generation(const QString &endpoint) const;
    const QList<QJsonObject> &records(const QString &endpoint);

    QString m_connection = QStringLiteral("wcx-catalog");
    QHash<QString, QList<QJsonObject>> m_loaded; // records in memory, filled on first search
    QSet<QString> m_running;
    QSet<QString> m_cancelled;
};

} // namespace wcx
