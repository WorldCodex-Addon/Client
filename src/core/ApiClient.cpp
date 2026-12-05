#include "ApiClient.h"
#include "Settings.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QSysInfo>

namespace wcx {

namespace {
constexpr int kPerMinute = 55; // the server allows 60; keep a little room for the website
constexpr int kMaxParallel = 4;
constexpr int kCacheSeconds = 15 * 60;
constexpr int kMaxAttempts = 4;
} // namespace

QString ApiResponse::errorText() const {
    if (status == 0)
        return networkError.isEmpty() ? QObject::tr("No connection to the server.") : networkError;
    const QJsonObject o = json.object();
    QStringList parts;
    const QJsonObject errors = o.value("errors").toObject();
    for (auto it = errors.begin(); it != errors.end(); ++it)
        for (const auto range = it.value().toArray(); const auto &m : range)
            parts << m.toString();
    if (parts.isEmpty()) {
        QString m = o.value("data").toObject().value("message").toString();
        if (m.isEmpty())
            m = o.value("message").toString();
        if (!m.isEmpty())
            parts << m;
    }
    if (parts.isEmpty()) {
        switch (status) {
        case 401:
            return QObject::tr("The API token is invalid or was revoked.");
        case 403:
            return QObject::tr("This token is not allowed to upload.");
        case 404:
            return QObject::tr("Not found.");
        case 429:
            return QObject::tr("Too many requests. Try again in a moment.");
        default:
            return QObject::tr("Server error (HTTP %1).").arg(status);
        }
    }
    parts.removeDuplicates();
    return parts.join('\n');
}

ApiClient &ApiClient::instance() {
    static ApiClient c;
    return c;
}

ApiClient::ApiClient(QObject *parent) : QObject(parent), m_base(Settings::instance().apiBase()) {
    m_nam.setAutoDeleteReplies(true);
    m_nam.setTransferTimeout(60000);
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &ApiClient::pump);
}

void ApiClient::setBaseUrl(const QString &base) {
    QString b = base.trimmed();
    while (b.endsWith('/'))
        b.chop(1);
    if (b != m_base) {
        m_base = std::move(b);
        m_cache.clear();
        emit baseUrlChanged(m_base);
    }
}

QUrl ApiClient::endpoint(const QString &path, const QUrlQuery &query) const {
    QUrl url(m_base + (path.startsWith('/') ? path : '/' + path));
    if (!query.isEmpty())
        url.setQuery(query);
    return url;
}

QNetworkRequest ApiClient::request(const QUrl &url) const {
    QNetworkRequest req(url);
    req.setRawHeader("Accept", "application/json");
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("WorldCodexApp/%1 (%2)").arg(WCX_VERSION, QSysInfo::prettyProductName()));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, true);
    return req;
}

void ApiClient::get(const QString &path, const QUrlQuery &query, QObject *context, Callback cb, Priority priority) {
    getUrl(endpoint(path, query), context, std::move(cb), priority);
}

void ApiClient::getUrl(const QUrl &url, QObject *context, Callback cb, Priority priority) {
    const QString key = url.toString(QUrl::FullyEncoded);
    if (auto const *hit = m_cache.object(key); hit && hit->at.secsTo(QDateTime::currentDateTimeUtc()) < kCacheSeconds) {
        ApiResponse r;
        r.status = 200;
        r.json = hit->json;
        r.fromCache = true;
        // stay asynchronous, like a real reply
        QPointer<QObject> ctx(context);
        QTimer::singleShot(0, this, [ctx, cb = std::move(cb), r] {
            if (ctx)
                cb(r);
        });
        return;
    }
    enqueue({url, context, std::move(cb), priority});
}

void ApiClient::enqueue(Pending p) {
    if (p.priority == Priority::Interactive) {
        // after other interactive requests, before background ones
        auto it = std::find_if(m_queue.begin(), m_queue.end(),
                               [](const Pending &q) { return q.priority == Priority::Background; });
        m_queue.insert(it, std::move(p));
    } else {
        m_queue.push_back(std::move(p));
    }
    emit pendingChanged(pendingCount());
    pump();
}

void ApiClient::pump() {
    const QDateTime now = QDateTime::currentDateTimeUtc();
    if (m_pausedUntil.isValid() && now < m_pausedUntil) {
        m_timer.start(static_cast<int>(now.msecsTo(m_pausedUntil)) + 50);
        return;
    }
    while (!m_sent.empty() && m_sent.front().secsTo(now) >= 60)
        m_sent.pop_front();

    while (!m_queue.empty() && m_running < kMaxParallel) {
        if (static_cast<int>(m_sent.size()) >= kPerMinute) {
            m_timer.start(static_cast<int>(60000 - m_sent.front().msecsTo(now)) + 50);
            return;
        }
        Pending p = std::move(m_queue.front());
        m_queue.pop_front();
        if (!p.context) // nobody waits for it any more
            continue;
        m_sent.push_back(now);
        ++m_running;
        ++p.attempts;
        QNetworkReply *reply = m_nam.get(request(p.url));
        connect(reply, &QNetworkReply::finished, this,
                [this, reply, p = std::move(p)]() mutable { finished(reply, std::move(p)); });
    }
    emit pendingChanged(pendingCount());
}

ApiResponse ApiClient::responseFrom(QNetworkReply *reply) {
    ApiResponse r;
    r.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray body = reply->readAll();
    QJsonParseError err{};
    r.json = QJsonDocument::fromJson(body, &err);
    if (r.status == 0 || (reply->error() != QNetworkReply::NoError && r.json.isNull()))
        r.networkError = reply->errorString();
    if (reply->hasRawHeader("Retry-After"))
        r.retryAfter = reply->rawHeader("Retry-After").trimmed().toInt();
    return r;
}

void ApiClient::finished(QNetworkReply *reply, Pending p) {
    --m_running;
    ApiResponse r = responseFrom(reply);

    if (reply->hasRawHeader("X-RateLimit-Remaining") && reply->rawHeader("X-RateLimit-Remaining").toInt() <= 0) {
        // the server counts other clients of this IP too: slow down to its view
        while (static_cast<int>(m_sent.size()) < kPerMinute)
            m_sent.push_back(QDateTime::currentDateTimeUtc());
    }

    if (r.status == 429 && p.attempts < kMaxAttempts) {
        const int wait = r.retryAfter > 0 ? r.retryAfter : 30;
        m_pausedUntil = QDateTime::currentDateTimeUtc().addSecs(wait);
        emit rateLimited(wait);
        m_queue.push_front(std::move(p));
        pump();
        return;
    }
    if ((r.status == 0 || r.status >= 500) && p.attempts < 2) {
        // one quiet retry on network hiccups
        QTimer::singleShot(2000, this, [this, p = std::move(p)]() mutable { enqueue(std::move(p)); });
        pump();
        return;
    }
    if (r.ok() && !r.json.isNull())
        m_cache.insert(p.url.toString(QUrl::FullyEncoded), new CacheEntry{r.json, QDateTime::currentDateTimeUtc()});
    if (p.context)
        p.cb(r);
    pump();
}

void ApiClient::upload(const QString &shareString, const QString &token, QObject *context, Callback cb) {
    QNetworkRequest req = request(endpoint("/uploads"));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    if (!token.isEmpty())
        req.setRawHeader("Authorization", "Bearer " + token.toUtf8());
    req.setTransferTimeout(300000); // large share strings on slow uplinks
    QJsonObject body{{"share_string", shareString}};
    QNetworkReply *reply = m_nam.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    QPointer<QObject> ctx(context);
    connect(reply, &QNetworkReply::finished, this, [reply, ctx, cb = std::move(cb)] {
        ApiResponse r = responseFrom(reply);
        if (ctx)
            cb(r);
    });
}

} // namespace wcx
