#include "Catalog.h"
#include "ApiClient.h"
#include "Settings.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <algorithm>

namespace wcx {

namespace {
constexpr int kPerPage = 100;

// The result of q.prepare() or q.exec(): logs the error when it failed.
bool ok(const QSqlQuery &q, bool result) {
    if (!result)
        qWarning().noquote() << "Catalog:" << q.lastError().text() << "in" << q.lastQuery();
    return result;
}
} // namespace

Catalog &Catalog::instance() {
    static Catalog c;
    return c;
}

QString Catalog::databasePath() const { return QDir(Settings::dataDir()).filePath("catalog.sqlite"); }

bool Catalog::open(QString *error) {
    QDir().mkpath(QFileInfo(databasePath()).absolutePath());
    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", m_connection);
    db.setDatabaseName(databasePath());
    if (!db.open()) {
        if (error)
            *error = db.lastError().text();
        return false;
    }
    QSqlQuery q(db);
    // tuning only: the catalog works without them
    ok(q, q.exec("PRAGMA journal_mode=WAL"));
    ok(q, q.exec("PRAGMA synchronous=NORMAL"));
    const bool schema =
        ok(q, q.exec("CREATE TABLE IF NOT EXISTS records (endpoint TEXT NOT NULL, id INTEGER NOT NULL,"
                     " gen INTEGER NOT NULL, data BLOB NOT NULL, PRIMARY KEY (endpoint, id))")) &&
        ok(q, q.exec("CREATE TABLE IF NOT EXISTS state (endpoint TEXT PRIMARY KEY, gen INTEGER, count INTEGER,"
                     " synced_at TEXT, complete INTEGER, next_page INTEGER, last_page INTEGER)")) &&
        ok(q, q.exec("CREATE TABLE IF NOT EXISTS details (url TEXT PRIMARY KEY, fetched_at TEXT, data BLOB)"));
    if (!schema) {
        if (error)
            *error = q.lastError().text();
        return false;
    }
    // endpoints the API no longer has (API v1 had /sources before mobs, quests, professions and containers)
    QStringList known;
    for (const auto range = endpoints(); const auto &e : range)
        known << "'" + e + "'";
    ok(q, q.exec("DELETE FROM records WHERE endpoint NOT IN (" + known.join(',') + ")"));
    ok(q, q.exec("DELETE FROM state WHERE endpoint NOT IN (" + known.join(',') + ")"));
    return true;
}

QStringList Catalog::endpoints() {
    return {"items", "mobs", "quests", "professions", "containers", "npcs", "vendors", "trainers", "recipes", "spells"};
}

QString Catalog::endpointLabel(const QString &endpoint) {
    static const QHash<QString, QString> labels{
        {"items", tr("Items")},
        {"mobs", tr("Mobs")},
        {"quests", tr("Quests")},
        {"professions", tr("Gathering & professions")},
        {"containers", tr("Containers & chests")},
        {"npcs", tr("NPCs")},
        {"vendors", tr("Vendors")},
        {"trainers", tr("Trainers")},
        {"recipes", tr("Recipes")},
        {"spells", tr("Spells")},
    };
    return labels.value(endpoint, endpoint);
}

Catalog::State Catalog::state(const QString &endpoint) const {
    State s;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    ok(q, q.prepare("SELECT count, synced_at, complete, next_page, last_page FROM state WHERE endpoint = ?"));
    q.addBindValue(endpoint);
    if (ok(q, q.exec()) && q.next()) {
        s.count = q.value(0).toInt();
        s.syncedAt = QDateTime::fromString(q.value(1).toString(), Qt::ISODate);
        s.complete = q.value(2).toBool();
        s.nextPage = std::max(1, q.value(3).toInt());
        s.lastPage = q.value(4).toInt();
    }
    s.running = m_running.contains(endpoint);
    return s;
}

bool Catalog::isAvailable(const QString &endpoint) const {
    const State s = state(endpoint);
    return s.syncedAt.isValid() && s.count > 0;
}

qint64 Catalog::generation(const QString &endpoint) const {
    QSqlQuery q(QSqlDatabase::database(m_connection));
    ok(q, q.prepare("SELECT gen FROM state WHERE endpoint = ?"));
    q.addBindValue(endpoint);
    return ok(q, q.exec()) && q.next() ? q.value(0).toLongLong() : 0;
}

bool Catalog::writeState(const QString &endpoint, const State &s, qint64 gen) {
    QSqlQuery q(QSqlDatabase::database(m_connection));
    ok(q, q.prepare("INSERT OR REPLACE INTO state (endpoint, gen, count, synced_at, complete, next_page, last_page)"
                    " VALUES (?, ?, ?, ?, ?, ?, ?)"));
    q.addBindValue(endpoint);
    q.addBindValue(gen);
    q.addBindValue(s.count);
    q.addBindValue(s.syncedAt.isValid() ? s.syncedAt.toString(Qt::ISODate) : QString());
    q.addBindValue(s.complete ? 1 : 0);
    q.addBindValue(s.nextPage);
    q.addBindValue(s.lastPage);
    return ok(q, q.exec());
}

void Catalog::download(const QString &endpoint) {
    if (m_running.contains(endpoint))
        return;
    State s = state(endpoint);
    qint64 gen = generation(endpoint);
    if (s.complete || s.nextPage <= 1) {
        // fresh download: a new generation; records of older ones are removed at the end
        gen = QDateTime::currentMSecsSinceEpoch();
        s.complete = false;
        s.nextPage = 1;
        writeState(endpoint, s, gen);
    }
    m_running.insert(endpoint);
    m_cancelled.remove(endpoint);
    emit progress(endpoint, s.nextPage - 1, s.lastPage);
    emit changed(endpoint);
    fetchPage(endpoint, s.nextPage, gen);
}

void Catalog::cancel(const QString &endpoint) {
    if (m_running.contains(endpoint))
        m_cancelled.insert(endpoint);
}

void Catalog::clear(const QString &endpoint) {
    cancel(endpoint);
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QSqlQuery q(db);
    ok(q, q.prepare("DELETE FROM records WHERE endpoint = ?"));
    q.addBindValue(endpoint);
    ok(q, q.exec());
    ok(q, q.prepare("DELETE FROM state WHERE endpoint = ?"));
    q.addBindValue(endpoint);
    ok(q, q.exec());
    m_loaded.remove(endpoint);
    emit changed(endpoint);
}

void Catalog::fetchPage(const QString &endpoint, int page, qint64 gen) {
    QUrlQuery query;
    query.addQueryItem("per_page", QString::number(kPerPage));
    query.addQueryItem("page", QString::number(page));
    ApiClient::instance().get(
        "/" + endpoint, query, this,
        [this, endpoint, page, gen](const ApiResponse &r) {
            if (m_cancelled.contains(endpoint)) {
                m_running.remove(endpoint);
                m_cancelled.remove(endpoint);
                emit finished(endpoint, false, tr("Cancelled"));
                emit changed(endpoint);
                return;
            }
            if (!r.ok()) {
                m_running.remove(endpoint);
                emit finished(endpoint, false, r.errorText());
                emit changed(endpoint);
                return;
            }
            const QJsonObject o = r.object();
            const QJsonArray data = o.value("data").toArray();
            const QJsonObject meta = o.value("meta").toObject();
            const int lastPage = meta.value("last_page").toInt(page);

            QSqlDatabase db = QSqlDatabase::database(m_connection);
            db.transaction();
            QSqlQuery q(db);
            bool written = ok(q, q.prepare("INSERT OR REPLACE INTO records (endpoint, id, gen, data)"
                                           " VALUES (?, ?, ?, ?)"));
            for (const auto &v : data) {
                if (!written)
                    break;
                const QJsonObject rec = v.toObject();
                q.addBindValue(endpoint);
                q.addBindValue(static_cast<qint64>(rec.value("id").toDouble()));
                q.addBindValue(gen);
                q.addBindValue(QJsonDocument(rec).toJson(QJsonDocument::Compact));
                written = ok(q, q.exec());
            }
            if (!written) {
                // keep the previous page as the resume point
                const QString why = q.lastError().text();
                db.rollback();
                m_running.remove(endpoint);
                emit finished(endpoint, false, tr("Could not store the catalog: %1").arg(why));
                emit changed(endpoint);
                return;
            }
            State s = state(endpoint);
            s.lastPage = lastPage;
            const bool done = page >= lastPage || o.value("links").toObject().value("next").isNull() || data.isEmpty();
            if (done) {
                QSqlQuery del(db);
                ok(del, del.prepare("DELETE FROM records WHERE endpoint = ? AND gen <> ?"));
                del.addBindValue(endpoint);
                del.addBindValue(gen);
                ok(del, del.exec());
                QSqlQuery cnt(db);
                ok(cnt, cnt.prepare("SELECT COUNT(*) FROM records WHERE endpoint = ?"));
                cnt.addBindValue(endpoint);
                s.count = ok(cnt, cnt.exec()) && cnt.next() ? cnt.value(0).toInt() : 0;
                s.complete = true;
                s.nextPage = 1;
                s.syncedAt = QDateTime::currentDateTimeUtc();
            } else {
                s.nextPage = page + 1;
            }
            writeState(endpoint, s, gen);
            db.commit();

            emit progress(endpoint, page, lastPage);
            if (done) {
                m_running.remove(endpoint);
                m_loaded.remove(endpoint);
                emit finished(endpoint, true, {});
                emit changed(endpoint);
            } else {
                fetchPage(endpoint, page + 1, gen);
            }
        },
        ApiClient::Priority::Background);
}

const QList<QJsonObject> &Catalog::records(const QString &endpoint) {
    auto it = m_loaded.find(endpoint);
    if (it != m_loaded.end())
        return *it;
    QList<QJsonObject> list;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.setForwardOnly(true);
    ok(q, q.prepare("SELECT data FROM records WHERE endpoint = ?"));
    q.addBindValue(endpoint);
    if (ok(q, q.exec()))
        while (q.next())
            list.append(QJsonDocument::fromJson(q.value(0).toByteArray()).object());
    return *m_loaded.insert(endpoint, std::move(list));
}

QList<QJsonObject> Catalog::search(EntityType type, const SearchCriteria &c, int limit, int *total) {
    const auto &all = records(schema::entity(type).endpoint);
    QList<QJsonObject> out;
    int n = 0;
    for (const auto &rec : all) {
        if (!schema::matches(type, rec, c))
            continue;
        ++n;
        if (out.size() < limit)
            out.append(rec);
    }
    if (total)
        *total = n;
    // like the API: by name (records without a name last)
    std::stable_sort(out.begin(), out.end(), [](const QJsonObject &a, const QJsonObject &b) {
        const QString na = schema::displayName(a);
        const QString nb = schema::displayName(b);
        if (na.isEmpty() != nb.isEmpty())
            return nb.isEmpty();
        return QString::localeAwareCompare(na, nb) < 0;
    });
    return out;
}

QStringList Catalog::statKeys() {
    QSet<QString> keys;
    for (const auto &rec : records("items")) {
        const QJsonObject st = rec.value("stats").toObject();
        for (auto it = st.begin(); it != st.end(); ++it)
            keys.insert(it.key());
    }
    QStringList list(keys.begin(), keys.end());
    list.sort();
    return list;
}

void Catalog::storeDetail(const QString &url, const QJsonDocument &doc) {
    QSqlQuery q(QSqlDatabase::database(m_connection));
    ok(q, q.prepare("INSERT OR REPLACE INTO details (url, fetched_at, data) VALUES (?, ?, ?)"));
    q.addBindValue(url);
    q.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    q.addBindValue(doc.toJson(QJsonDocument::Compact));
    ok(q, q.exec());
}

std::optional<QJsonDocument> Catalog::cachedDetail(const QString &url) const {
    QSqlQuery q(QSqlDatabase::database(m_connection));
    ok(q, q.prepare("SELECT data FROM details WHERE url = ?"));
    q.addBindValue(url);
    if (ok(q, q.exec()) && q.next())
        return QJsonDocument::fromJson(q.value(0).toByteArray());
    return std::nullopt;
}

} // namespace wcx
