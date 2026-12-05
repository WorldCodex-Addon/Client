#pragma once

#include <QCache>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <deque>
#include <functional>

namespace wcx {

struct ApiResponse {
    int status = 0; // HTTP status; 0 = no response (network error)
    QJsonDocument json;
    QString networkError;
    int retryAfter = -1; // seconds, from a 429
    bool fromCache = false;

    bool ok() const { return status >= 200 && status < 300; }
    QJsonObject object() const { return json.object(); }
    QJsonValue data() const { return json.object().value(QStringLiteral("data")); }
    // Human readable error: the API's message, validation errors or the network error.
    QString errorText() const;
};

// Client for the WorldCodex API v1 (see API.md).
// GET requests go through one queue that stays below the 60 requests/minute limit, waits on
// 429 + Retry-After and caches responses for a while. Interactive requests go before background
// ones (catalog downloads).
class ApiClient : public QObject {
    Q_OBJECT
public:
    enum class Priority { Interactive, Background };
    using Callback = std::function<void(const ApiResponse &)>;

    static ApiClient &instance();

    const QString &baseUrl() const { return m_base; }
    void setBaseUrl(const QString &base);

    QUrl endpoint(const QString &path, const QUrlQuery &query = {}) const;

    // The callback runs only while `context` is alive.
    void get(const QString &path, const QUrlQuery &query, QObject *context, Callback cb,
             Priority priority = Priority::Interactive);
    void getUrl(const QUrl &url, QObject *context, Callback cb, Priority priority = Priority::Interactive);

    // POST /uploads. An empty token uploads anonymously.
    void upload(const QString &shareString, const QString &token, QObject *context, Callback cb);

    void clearCache() { m_cache.clear(); }
    int pendingCount() const { return static_cast<int>(m_queue.size()) + m_running; }

signals:
    void pendingChanged(int pending);
    void baseUrlChanged(const QString &base);
    void rateLimited(int seconds);

private:
    struct Pending {
        QUrl url;
        QPointer<QObject> context;
        Callback cb;
        Priority priority = Priority::Interactive;
        int attempts = 0;
    };
    struct CacheEntry {
        QJsonDocument json;
        QDateTime at;
    };

    explicit ApiClient(QObject *parent = nullptr);
    void enqueue(Pending p);
    void pump();
    void finished(QNetworkReply *reply, Pending p);
    QNetworkRequest request(const QUrl &url) const;
    static ApiResponse responseFrom(QNetworkReply *reply);

    QNetworkAccessManager m_nam;
    QString m_base;
    std::deque<Pending> m_queue;
    std::deque<QDateTime> m_sent; // send times inside the last minute
    QDateTime m_pausedUntil;
    QTimer m_timer;
    int m_running = 0;
    QCache<QString, CacheEntry> m_cache{2000};
};

} // namespace wcx
