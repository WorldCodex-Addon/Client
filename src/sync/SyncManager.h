#pragma once

#include "core/ApiClient.h"
#include "core/Settings.h"
#include "core/ShareString.h"

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QTimer>
#include <deque>
#include <functional>

namespace wcx {

// Finds the addon's SavedVariables files (WTF/Account/<account>/SavedVariables/WorldCodex.lua),
// watches them, and uploads each change as a share string. WoW writes the file on logout and
// /reload, so an upload follows every play session without the in-game export.
class SyncManager : public QObject {
    Q_OBJECT
public:
    enum class Status { Idle, Waiting, Preparing, Uploading, UpToDate, Uploaded, Error };
    Q_ENUM(Status)

    struct FileState {
        QString path;
        QString account;
        QString flavor; // _classic_era_, _retail_, ... or empty
        QDateTime modified;
        Status status = Status::Idle;
        QString statusText;
        std::optional<SnapshotInfo> info;
        UploadRecord last;
    };

    enum class LogLevel { Info, Success, Warning, Error };

    static SyncManager &instance();

    static QStringList defaultWowFolders(); // typical install locations on this OS that exist
    static QStringList findFiles(const QString &wowFolder);

    void rescan();
    QList<FileState> files() const;
    std::optional<FileState> file(const QString &path) const;

    // force: even when this revision was uploaded before. Uploads send only what changed since the last
    // upload (a delta) when they can; `full` sends everything, the fallback when the website lost data.
    void uploadNow(const QString &path, bool full = false);
    void uploadAll(bool force);
    void uploadShareString(const QString &text, const std::function<void(bool ok, QString message)> &done);
    // Builds the share string of a file in the background.
    void buildShareString(const QString &path, const std::function<void(bool ok, QString textOrError)> &done);

signals:
    void filesChanged();
    void fileUpdated(const QString &path);
    void log(wcx::SyncManager::LogLevel level, const QString &message);
    void notify(const QString &title, const QString &message);
    void tokenNeeded(const QString &reason);

private:
    explicit SyncManager(QObject *parent = nullptr);
    void watch(const QString &path);
    void onFileChanged(const QString &path);
    void schedule(const QString &path, int delayMs, bool force, bool full = false);
    void inspect(const QString &path); // reads revision and contents without uploading
    void processNext();
    void prepared(const QString &path, bool force, bool full, const PreparedUpload &up, const QByteArray &hash);
    void handleUploadResult(const QString &path, const SnapshotInfo &info, const std::optional<qint64> &nextBase,
                            const QByteArray &hash, const ApiResponse &r);
    void setStatus(const QString &path, Status s, const QString &text);

    QHash<QString, FileState> m_files;
    QFileSystemWatcher m_watcher;
    QHash<QString, QTimer *> m_timers;
    struct Job {
        QString path;
        bool force = false;
        bool full = false; // no delta
    };
    std::deque<Job> m_queue;
    bool m_busy = false;
};

} // namespace wcx
