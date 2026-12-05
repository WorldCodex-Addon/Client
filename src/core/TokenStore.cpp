#include "TokenStore.h"

#if __has_include(<qt6keychain/keychain.h>)
#include <qt6keychain/keychain.h>
#else
#include <qtkeychain/keychain.h>
#endif

namespace wcx {

namespace {
const QString kService = QStringLiteral("WorldCodex App");
const QString kKey = QStringLiteral("api-token");
} // namespace

TokenStore &TokenStore::instance() {
    static TokenStore s;
    return s;
}

void TokenStore::load() {
    auto *job = new QKeychain::ReadPasswordJob(kService, this);
    job->setKey(kKey);
    connect(job, &QKeychain::Job::finished, this, [this, job] {
        if (job->error() == QKeychain::NoError) {
            m_token = job->textData().trimmed();
        } else if (job->error() != QKeychain::EntryNotFound) {
            emit error(tr("Could not read the API token from the system keychain: %1").arg(job->errorString()));
        }
        m_loaded = true;
        emit loaded();
        emit changed();
    });
    job->start();
}

void TokenStore::setToken(const QString &tokenIn, const std::function<void(bool, QString)> &done) {
    const QString token = tokenIn.trimmed();
    if (token.isEmpty()) {
        clear(done);
        return;
    }
    auto *job = new QKeychain::WritePasswordJob(kService, this);
    job->setKey(kKey);
    job->setTextData(token);
    connect(job, &QKeychain::Job::finished, this, [this, job, token, done] {
        const bool ok = job->error() == QKeychain::NoError;
        if (ok) {
            m_token = token;
            emit changed();
        }
        if (done)
            done(ok, ok ? QString() : job->errorString());
    });
    job->start();
}

void TokenStore::clear(const std::function<void(bool, QString)> &done) {
    auto *job = new QKeychain::DeletePasswordJob(kService, this);
    job->setKey(kKey);
    connect(job, &QKeychain::Job::finished, this, [this, job, done] {
        const bool ok = job->error() == QKeychain::NoError || job->error() == QKeychain::EntryNotFound;
        if (ok) {
            m_token.clear();
            emit changed();
        }
        if (done)
            done(ok, ok ? QString() : job->errorString());
    });
    job->start();
}

} // namespace wcx
