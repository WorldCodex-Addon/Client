#pragma once

#include "UpdateSupport.h"

#include <QCryptographicHash>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QStringList>

namespace wcx {

// Looks for new releases on GitHub and installs them in place where the app can replace itself:
// the Linux AppImage and the portable Windows folder. Elsewhere it points to the download page.
//
// An update is only installed when the SHA256SUMS file of the release carries a valid Ed25519
// signature of the key built into the app, and the download matches its hash.
class Updater : public QObject {
    Q_OBJECT
public:
    static Updater &instance();

    // GitHub repository, e.g. WorldCodex-Addon/Client
    static QString repository() { return QStringLiteral(WCX_UPDATE_REPO); }

    // `manual`: asked for by the user (the result is shown even when there is no update).
    void check(bool manual);
    bool isChecking() const { return m_checkReply != nullptr; }

    // Why `release` cannot be installed from the app; empty when it can.
    QString installBlocker(const update::Release &release) const;
    void install(const update::Release &release);
    void cancelInstall();
    bool isInstalling() const { return m_installing; }

    // After a successful install: start the new version once the event loop has ended.
    void requestRestart() { m_restartRequested = true; }
    bool launchRestartIfRequested();

    // Removes what the last update left behind (old Windows files, partial downloads).
    static void cleanupAfterUpdate();

signals:
    // An invalid release means: no newer version. `error` is set when the check failed.
    void checked(const wcx::update::Release &release, bool manual, const QString &error);
    void downloadProgress(qint64 received, qint64 total);
    void installed(const QString &version);
    void installFailed(const QString &error);

private:
    explicit Updater(QObject *parent = nullptr);
    QNetworkReply *get(const QUrl &url);
    void fetchSmall(const QUrl &url, const std::function<void(const QByteArray &)> &done);
    void startDownload(const QByteArray &expectedHash);
    void downloadFinished(QNetworkReply *reply, const QByteArray &expectedHash);
    void apply();
    void fail(const QString &error);
    bool applyAppImage(QString *error);
    bool applyWindowsFolder(QString *error);

    QNetworkAccessManager m_nam;
    QPointer<QNetworkReply> m_checkReply;
    QPointer<QNetworkReply> m_download;
    update::Release m_release;
    QFile m_file;
    QCryptographicHash m_hash{QCryptographicHash::Sha256};
    bool m_installing = false;
    bool m_restartRequested = false;
    QString m_restartProgram;
    QStringList m_restartArgs;
};

} // namespace wcx
