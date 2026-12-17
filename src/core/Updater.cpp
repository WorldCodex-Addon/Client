#include "Updater.h"
#include "Settings.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QProcess>
#include <QTemporaryFile>

#include <filesystem>
#include <ranges>

namespace wcx {

namespace {

constexpr qint64 kMaxSmallFile = static_cast<qint64>(1024) * 1024; // SHA256SUMS and its signature
constexpr const char *kStagingFolder = ".update";

enum class Kind { AppImage, WindowsFolder, Other };

Kind installKind() {
#if defined(Q_OS_WIN)
    return Kind::WindowsFolder;
#elif defined(Q_OS_LINUX)
    return qEnvironmentVariableIsEmpty("APPIMAGE") ? Kind::Other : Kind::AppImage;
#else
    return Kind::Other;
#endif
}

QString appImagePath() { return qEnvironmentVariable("APPIMAGE"); }
QString appImageStaging() {
    const QFileInfo fi(appImagePath());
    return fi.dir().filePath('.' + fi.fileName() + ".update");
}

bool folderWritable(const QString &dir) {
    // QFileInfo::isWritable ignores NTFS permissions: try it
    QTemporaryFile probe(QDir(dir).filePath(QStringLiteral(".wcx-write-test-XXXXXX")));
    return probe.open();
}

// Renames `path` out of the way; a running exe or loaded DLL on Windows can be renamed, not overwritten.
QString moveAside(const QString &path) {
    QString aside = path + QStringLiteral(".old");
    if (QFileInfo::exists(aside) && !QFile::remove(aside))
        aside = path + '.' + QString::number(QDateTime::currentMSecsSinceEpoch()) + QStringLiteral(".old");
    return QFile::rename(path, aside) ? aside : QString();
}

} // namespace

Updater &Updater::instance() {
    static Updater u;
    return u;
}

Updater::Updater(QObject *parent) : QObject(parent) { m_nam.setAutoDeleteReplies(true); }

QNetworkReply *Updater::get(const QUrl &url) {
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("WorldCodex-App/") + update::currentVersion());
    if (url.host() == QLatin1String("api.github.com"))
        req.setRawHeader("Accept", "application/vnd.github+json");
    else
        req.setRawHeader("Accept", "application/octet-stream");
    req.setTransferTimeout(60000); // without any data for a minute
    return m_nam.get(req);
}

void Updater::check(bool manual) {
    if (m_checkReply)
        return;
    const QUrl url(QStringLiteral("https://api.github.com/repos/%1/releases?per_page=20").arg(repository()));
    m_checkReply = get(url);
    connect(m_checkReply, &QNetworkReply::finished, this, [this, manual, reply = m_checkReply.data()] {
        m_checkReply = nullptr;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError) {
            QString error = reply->errorString();
            if (status == 403 || status == 429)
                error = tr("GitHub's request limit is reached. Try again in an hour.");
            else if (status == 404)
                error = tr("The release list on GitHub was not found.");
            emit checked({}, manual, error);
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        if (!doc.isArray()) {
            emit checked({}, manual, tr("GitHub sent an unexpected answer."));
            return;
        }
        Settings::instance().setLastUpdateCheck(QDateTime::currentDateTimeUtc());
        const update::Release r = update::pickRelease(doc.array(), update::currentVersion(),
                                                      Settings::instance().updatePrereleases(), update::assetSuffix());
        emit checked(r, manual, QString());
    });
}

QString Updater::installBlocker(const update::Release &release) const {
    if (update::publicKey().isEmpty())
        return tr("This build cannot check the signature of updates. Download the new version from the release page.");
    switch (installKind()) {
    case Kind::Other:
#if defined(Q_OS_LINUX)
        return tr("Only the AppImage updates itself. Update WorldCodex the way you installed it.");
#else
        return tr("Download the new version from the release page and replace the app with it.");
#endif
    // cppcheck-suppress unreachableSwitchCase ; depends on the platform
    case Kind::AppImage:
        if (!folderWritable(QFileInfo(appImagePath()).absolutePath()))
            return tr("The folder of the AppImage is not writable: %1").arg(QFileInfo(appImagePath()).absolutePath());
        break;
    // cppcheck-suppress unreachableSwitchCase
    case Kind::WindowsFolder:
        if (!folderWritable(QCoreApplication::applicationDirPath()))
            return tr("The app folder is not writable: %1").arg(QCoreApplication::applicationDirPath());
        break;
    }
    if (release.assetName.isEmpty())
        return tr("This release has no download for your system.");
    if (release.checksumsUrl.isEmpty() || release.signatureUrl.isEmpty())
        return tr("This release has no signed checksums, so it cannot be installed automatically.");
    return {};
}

void Updater::install(const update::Release &release) {
    if (m_installing)
        return;
    if (const QString blocker = installBlocker(release); !blocker.isEmpty()) {
        emit installFailed(blocker);
        return;
    }
    m_installing = true;
    m_release = release;
    fetchSmall(release.checksumsUrl, [this](const QByteArray &sums) {
        fetchSmall(m_release.signatureUrl, [this, sums](const QByteArray &signature) {
            if (!update::verifySignature(sums, signature, update::publicKey())) {
                fail(tr("The signature of the release checksums is not valid. The update was not installed."));
                return;
            }
            const QByteArray expected = update::parseChecksums(sums).value(m_release.assetName);
            if (expected.isEmpty()) {
                fail(tr("The signed checksums do not list %1.").arg(m_release.assetName));
                return;
            }
            startDownload(expected);
        });
    });
}

void Updater::fetchSmall(const QUrl &url, const std::function<void(const QByteArray &)> &done) {
    QNetworkReply *reply = get(url);
    m_download = reply;
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64) {
        if (received > kMaxSmallFile)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, done] {
        m_download = nullptr;
        if (reply->error() == QNetworkReply::OperationCanceledError && !m_installing)
            return; // cancelled, already reported
        if (reply->error() != QNetworkReply::NoError) {
            fail(tr("Download failed: %1").arg(reply->errorString()));
            return;
        }
        done(reply->readAll());
    });
}

void Updater::startDownload(const QByteArray &expectedHash) {
    QString path;
    // cppcheck-suppress knownConditionTrueFalse ; depends on the platform
    if (installKind() == Kind::AppImage) {
        path = appImageStaging();
    } else {
        const QDir staging(QDir(QCoreApplication::applicationDirPath()).filePath(kStagingFolder));
        if (!QDir().mkpath(staging.path())) {
            fail(tr("Cannot create %1").arg(staging.path()));
            return;
        }
        path = staging.filePath(m_release.assetName);
    }
    m_file.setFileName(path);
    if (!m_file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        fail(tr("Cannot write %1: %2").arg(path, m_file.errorString()));
        return;
    }
    m_hash.reset();

    QNetworkReply *reply = get(m_release.assetUrl);
    m_download = reply;
    connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
        const QByteArray chunk = reply->readAll();
        m_hash.addData(chunk);
        if (m_file.write(chunk) != chunk.size())
            fail(tr("Cannot save the download: %1").arg(m_file.errorString())); // also stops the download
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        emit downloadProgress(received, total > 0 ? total : m_release.assetSize);
    });
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, expectedHash] { downloadFinished(reply, expectedHash); });
}

void Updater::downloadFinished(QNetworkReply *reply, const QByteArray &expectedHash) {
    m_download = nullptr;
    if (!m_installing)
        return; // cancelled or failed while writing
    if (reply->error() != QNetworkReply::NoError) {
        fail(tr("Download failed: %1").arg(reply->errorString()));
        return;
    }
    const QByteArray rest = reply->readAll();
    m_hash.addData(rest);
    if (m_file.write(rest) != rest.size() || !m_file.flush()) {
        fail(tr("Cannot save the download: %1").arg(m_file.errorString()));
        return;
    }
    m_file.close();
    if (m_hash.result().toHex() != expectedHash) {
        fail(tr("The download does not match its signed checksum. The update was not installed."));
        return;
    }
    apply();
}

void Updater::apply() {
    QString error;
    // cppcheck-suppress knownConditionTrueFalse ; depends on the platform
    const bool ok = installKind() == Kind::AppImage ? applyAppImage(&error) : applyWindowsFolder(&error);
    if (!ok) {
        fail(error);
        return;
    }
    m_installing = false;
    emit installed(m_release.version);
}

bool Updater::applyAppImage(QString *error) {
    const QString target = appImagePath();
    const QFileDevice::Permissions perms = QFile::permissions(target) | QFileDevice::ExeOwner | QFileDevice::ExeUser;
    if (!QFile::setPermissions(m_file.fileName(), perms)) {
        *error = tr("Cannot make the new AppImage executable.");
        return false;
    }
    // rename() replaces the file in one step; the running AppImage keeps its (now unlinked) copy
    std::error_code ec;
    std::filesystem::rename(m_file.fileName().toStdString(), target.toStdString(), ec);
    if (ec) {
        *error = tr("Cannot replace %1: %2").arg(target, QString::fromStdString(ec.message()));
        return false;
    }
    m_restartProgram = target;
    m_restartArgs = QCoreApplication::arguments().mid(1);
    return true;
}

bool Updater::applyWindowsFolder(QString *error) {
    const QDir appDir(QCoreApplication::applicationDirPath());
    const QString exe = QFileInfo(QCoreApplication::applicationFilePath()).fileName();
    const QDir staging(appDir.filePath(kStagingFolder));
    QDir unpacked(staging.filePath(QStringLiteral("unpacked")));
    unpacked.removeRecursively();
    if (!update::extractZip(m_file.fileName(), unpacked.path(), error))
        return false;
    // the zip holds one folder, WorldCodex-v1.2.0-Windows-x64/
    const QStringList dirs = unpacked.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    const bool oneFolder = dirs.size() == 1 && unpacked.entryList(QDir::Files).isEmpty();
    if ((oneFolder && !unpacked.cd(dirs.first())) || !QFileInfo::exists(unpacked.filePath(exe))) {
        *error = tr("The downloaded archive does not contain %1.").arg(exe);
        return false;
    }

    struct Moved {
        QString target;
        QString old; // empty: the file is new
    };
    QList<Moved> done;
    auto rollback = [&done] {
        for (const Moved &m : std::views::reverse(done)) {
            QFile::remove(m.target);
            if (!m.old.isEmpty())
                QFile::rename(m.old, m.target);
        }
    };

    QStringList sources; // listed first: the loop moves files out of the folder
    QDirIterator it(unpacked.path(), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext())
        sources << it.next();
    for (const QString &source : std::as_const(sources)) {
        const QString rel = unpacked.relativeFilePath(source);
        // settings and catalog of the portable install stay as they are
        if (rel == QLatin1String("portable") || rel.startsWith(QLatin1String("data/")))
            continue;
        const QString target = appDir.filePath(rel);
        Moved m{target, {}};
        if (QFileInfo::exists(target)) {
            m.old = moveAside(target);
            if (m.old.isEmpty()) {
                rollback();
                *error = tr("Cannot replace %1. Is it open in another program?").arg(target);
                return false;
            }
        } else if (!QDir().mkpath(QFileInfo(target).absolutePath())) {
            rollback();
            *error = tr("Cannot create the folder for %1.").arg(target);
            return false;
        }
        done << m;
        if (!QFile::rename(source, target)) {
            rollback();
            *error = tr("Cannot move %1 into place.").arg(rel);
            return false;
        }
    }
    m_restartProgram = appDir.filePath(exe);
    m_restartArgs = QCoreApplication::arguments().mid(1);
    QDir(staging).removeRecursively(); // the old files go on the next start
    return true;
}

void Updater::cancelInstall() {
    if (!m_installing)
        return;
    m_installing = false;
    if (m_download)
        m_download->abort();
    if (m_file.isOpen())
        m_file.close();
    if (!m_file.fileName().isEmpty())
        m_file.remove();
    emit installFailed(tr("The update was cancelled."));
}

void Updater::fail(const QString &error) {
    if (!m_installing)
        return;
    m_installing = false;
    if (m_download)
        m_download->abort();
    if (m_file.isOpen())
        m_file.close();
    if (!m_file.fileName().isEmpty())
        m_file.remove();
    emit installFailed(error);
}

bool Updater::launchRestartIfRequested() {
    if (!m_restartRequested || m_restartProgram.isEmpty())
        return false;
    Settings::instance().sync();
    QProcess p;
    p.setProgram(m_restartProgram);
    p.setArguments(m_restartArgs);
    p.setWorkingDirectory(QFileInfo(m_restartProgram).absolutePath());
    // the AppImage runtime sets these for the new process itself
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const char *var : {"APPDIR", "APPIMAGE", "ARGV0", "OWD"})
        env.remove(QString::fromLatin1(var));
    p.setProcessEnvironment(env);
    return p.startDetached();
}

void Updater::cleanupAfterUpdate() {
    switch (installKind()) {
    // cppcheck-suppress unreachableSwitchCase ; depends on the platform
    case Kind::AppImage:
        QFile::remove(appImageStaging());
        break;
    // cppcheck-suppress unreachableSwitchCase
    case Kind::WindowsFolder: {
        const QDir appDir(QCoreApplication::applicationDirPath());
        QDir(appDir.filePath(kStagingFolder)).removeRecursively();
        QDirIterator old(appDir.path(), {QStringLiteral("*.old")}, QDir::Files | QDir::Hidden,
                         QDirIterator::Subdirectories);
        while (old.hasNext()) {
            const QString path = old.next();
            if (!appDir.relativeFilePath(path).startsWith(QLatin1String("data/")))
                QFile::remove(path); // still locked if the old version has not quit yet: next time
        }
        break;
    }
    case Kind::Other:
        break;
    }
}

} // namespace wcx
