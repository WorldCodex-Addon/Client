#include "SyncManager.h"
#include "core/ApiClient.h"
#include "core/GameData.h"
#include "core/TokenStore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>

namespace wcx {

namespace {

constexpr int kDebounceMs = 4000;          // WoW writes several files on logout
constexpr int kRetryMs = 10 * 60 * 1000;    // after network or server errors
const QString kFileName = QStringLiteral("WorldCodex.lua");

struct PrepareResult {
    bool ok = false;
    QString error;
    PreparedUpload upload;
    QByteArray hash;
};

PrepareResult prepareFile(const QString &path, const std::optional<DeltaBase> &base = std::nullopt) {
    PrepareResult r;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        r.error = QObject::tr("Cannot open the file: %1").arg(f.errorString());
        return r;
    }
    const QByteArray data = f.readAll();
    r.hash = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
    try {
        r.upload = prepareUploadFromText(std::string_view(data.constData(), static_cast<size_t>(data.size())), base);
        r.ok = true;
    } catch (const std::exception &e) {
        r.error = QString::fromUtf8(e.what());
    }
    return r;
}

bool isSuccessOutcome(const QString &o) {
    return o == "created" || o == "replaced" || o == "delta_stored" || o == "unchanged" || o == "outdated";
}

// The upload the server holds that a delta of this file can build on.
std::optional<DeltaBase> deltaBaseFor(const UploadRecord &last) {
    if (last.base <= 0 || last.baseUid.isEmpty())
        return std::nullopt;
    return DeltaBase{last.baseUid, last.base};
}

// `levels` folders above `path`, from the path alone (no file system access)
QString parentDir(QString path, int levels) {
    for (int i = 0; i < levels; ++i)
        path = QFileInfo(path).path();
    return path;
}
} // namespace

SyncManager &SyncManager::instance() {
    static SyncManager m;
    return m;
}

SyncManager::SyncManager(QObject *parent) : QObject(parent) {
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &SyncManager::onFileChanged);
    // WoW replaces the file (write a new one, rename): watchers on the file can get lost, so the
    // SavedVariables folders are watched as well.
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &dir) {
        const QString path = QDir(dir).filePath(kFileName);
        if (m_files.contains(path))
            onFileChanged(path);
    });
}

QStringList SyncManager::defaultWowFolders() {
    QStringList candidates;
    const QString home = QDir::homePath();
#if defined(Q_OS_WIN)
    for (const QString drive : {"C:", "D:", "E:", "F:"}) {
        candidates << drive + "/Program Files (x86)/World of Warcraft" << drive + "/Program Files/World of Warcraft"
                   << drive + "/World of Warcraft" << drive + "/Games/World of Warcraft";
    }
#elif defined(Q_OS_MACOS)
    candidates << "/Applications/World of Warcraft" << home + "/Applications/World of Warcraft";
#else
    const QString wow = QStringLiteral("drive_c/Program Files (x86)/World of Warcraft");
    candidates << home + "/Games/world-of-warcraft/" + wow << home + "/Games/battlenet/" + wow << home + "/.wine/" + wow
               << home + "/Games/World of Warcraft";
    // Bottles (Flatpak and native) and Steam/Proton prefixes
    for (const QString &root :
         {home + "/.var/app/com.usebottles.bottles/data/bottles/bottles", home + "/.local/share/bottles/bottles",
          home + "/.local/share/Steam/steamapps/compatdata", home + "/.steam/steam/steamapps/compatdata"}) {
        const QDir d(root);
        for (const auto range = d.entryList(QDir::Dirs | QDir::NoDotAndDotDot); const QString &prefix : range) {
            candidates << d.filePath(prefix + "/" + wow) << d.filePath(prefix + "/pfx/" + wow);
        }
    }
#endif
    QStringList out;
    for (const QString &c : std::as_const(candidates))
        if (QFileInfo(c).isDir())
            out << QDir::cleanPath(c);
    out.removeDuplicates();
    return out;
}

QStringList SyncManager::findFiles(const QString &wowFolder) {
    // <folder>/WTF/... or <folder>/<flavor>/WTF/... (_classic_era_, _retail_, _anniversary_, ...)
    QStringList roots{wowFolder};
    const QDir base(wowFolder);
    for (const auto range = base.entryList(QDir::Dirs | QDir::NoDotAndDotDot); const QString &sub : range)
        roots << base.filePath(sub);
    QStringList out;
    for (const QString &root : std::as_const(roots)) {
        const QDir accounts(QDir(root).filePath("WTF/Account"));
        if (!accounts.exists())
            continue;
        for (const auto range = accounts.entryList(QDir::Dirs | QDir::NoDotAndDotDot); const QString &acc : range) {
            const QString f = accounts.filePath(acc + "/SavedVariables/" + kFileName);
            if (QFileInfo::exists(f))
                out << QDir::cleanPath(f);
        }
    }
    return out;
}

void SyncManager::rescan() {
    QStringList paths;
    for (const auto range = Settings::instance().wowFolders(); const QString &folder : range)
        paths << findFiles(folder);
    for (const auto range = Settings::instance().extraFiles(); const QString &f : range)
        if (QFileInfo::exists(f))
            paths << QDir::cleanPath(f);
    paths.removeDuplicates();

    // forget files that are gone
    for (auto it = m_files.begin(); it != m_files.end();) {
        if (!paths.contains(it.key())) {
            m_watcher.removePath(it.key());
            it = m_files.erase(it);
        } else {
            ++it;
        }
    }
    for (const QString &p : std::as_const(paths)) {
        if (m_files.contains(p))
            continue;
        FileState s;
        s.path = p;
        const QFileInfo fi(p);
        s.modified = fi.lastModified();
        // .../<flavor>/WTF/Account/<account>/SavedVariables/WorldCodex.lua
        const QString accountDir = QFileInfo(fi.absolutePath()).path();
        s.account = QFileInfo(accountDir).fileName();
        const QString flavor = QFileInfo(parentDir(accountDir, 3)).fileName(); // flavor folder (or WoW root)
        s.flavor = flavor.startsWith('_') ? flavor : QString();
        s.last = Settings::instance().uploadRecord(p);
        if (s.last.at.isValid())
            s.status = isSuccessOutcome(s.last.outcome) ? Status::UpToDate : Status::Error;
        s.statusText = s.last.at.isValid() ? s.last.message : tr("Not uploaded yet");
        m_files.insert(p, s);
        watch(p);
        // something changed since the last upload (or never uploaded): upload when auto upload is on
        if (Settings::instance().autoUpload() && (!s.last.at.isValid() || s.modified > s.last.at))
            schedule(p, 1500, false);
        else
            inspect(p);
    }
    emit filesChanged();
}

void SyncManager::watch(const QString &path) {
    if (!m_watcher.files().contains(path))
        m_watcher.addPath(path);
    const QString dir = QFileInfo(path).absolutePath();
    if (!m_watcher.directories().contains(dir))
        m_watcher.addPath(dir);
}

QList<SyncManager::FileState> SyncManager::files() const {
    QList<FileState> list = m_files.values();
    std::sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.path < b.path; });
    return list;
}

std::optional<SyncManager::FileState> SyncManager::file(const QString &path) const {
    auto it = m_files.constFind(path);
    return it == m_files.constEnd() ? std::nullopt : std::optional<FileState>(*it);
}

void SyncManager::onFileChanged(const QString &path) {
    if (!m_files.contains(path))
        return;
    watch(path); // re-add after a replace
    const QFileInfo fi(path);
    if (!fi.exists())
        return;
    auto &s = m_files[path];
    if (fi.lastModified() == s.modified && s.status != Status::Idle)
        return;
    s.modified = fi.lastModified();
    emit fileUpdated(path);
    if (Settings::instance().autoUpload()) {
        setStatus(path, Status::Waiting, tr("Changed, uploading shortly…"));
        schedule(path, kDebounceMs, false);
    } else {
        QTimer::singleShot(kDebounceMs, this, [this, path] { inspect(path); });
    }
}

void SyncManager::inspect(const QString &path) {
    auto *watcher = new QFutureWatcher<PrepareResult>(this);
    connect(watcher, &QFutureWatcher<PrepareResult>::finished, this, [this, watcher, path] {
        const PrepareResult r = watcher->result();
        watcher->deleteLater();
        auto it = m_files.find(path);
        if (it == m_files.end() || it->status == Status::Preparing || it->status == Status::Uploading)
            return;
        if (!r.ok) {
            setStatus(path, Status::Error, r.error);
            return;
        }
        game::addMapNames(r.upload.mapNames);
        it->info = r.upload.info;
        const bool uploaded = isSuccessOutcome(it->last.outcome) && it->last.uid == r.upload.info.uid &&
                              it->last.rev >= r.upload.info.rev;
        if (uploaded)
            setStatus(path, Status::UpToDate, tr("Revision %1 is uploaded").arg(r.upload.info.rev));
        else
            setStatus(path, Status::Idle, tr("Revision %1 is not uploaded yet").arg(r.upload.info.rev));
    });
    watcher->setFuture(QtConcurrent::run([path] { return prepareFile(path); }));
}

void SyncManager::schedule(const QString &path, int delayMs, bool force, bool full) {
    QTimer *&t = m_timers[path];
    if (!t) {
        t = new QTimer(this);
        t->setSingleShot(true);
    }
    t->disconnect();
    connect(t, &QTimer::timeout, this, [this, path, force, full] {
        m_queue.push_back({path, force, full});
        processNext();
    });
    t->start(delayMs);
}

void SyncManager::uploadNow(const QString &path, bool full) {
    if (!m_files.contains(path))
        return;
    m_queue.push_back({path, true, full});
    processNext();
}

void SyncManager::uploadAll(bool force) {
    for (auto it = m_files.cbegin(); it != m_files.cend(); ++it)
        m_queue.push_back({it.key(), force, false});
    processNext();
}

void SyncManager::processNext() {
    if (m_busy || m_queue.empty())
        return;
    auto [path, force, full] = m_queue.front();
    m_queue.pop_front();
    if (!m_files.contains(path)) {
        processNext();
        return;
    }
    // the same file queued twice: once is enough
    for (auto it = m_queue.begin(); it != m_queue.end();) {
        if (it->path == path) {
            force = force || it->force;
            full = full || it->full;
            it = m_queue.erase(it);
        } else {
            ++it;
        }
    }
    m_busy = true;
    setStatus(path, Status::Preparing, tr("Reading SavedVariables…"));
    const std::optional<DeltaBase> base = full ? std::nullopt : deltaBaseFor(m_files.value(path).last);
    auto *watcher = new QFutureWatcher<PrepareResult>(this);
    connect(watcher, &QFutureWatcher<PrepareResult>::finished, this, [this, watcher, path, force, full] {
        const PrepareResult r = watcher->result();
        watcher->deleteLater();
        if (!r.ok) {
            m_busy = false;
            setStatus(path, Status::Error, r.error);
            emit log(LogLevel::Error, tr("%1: %2").arg(m_files.value(path).account, r.error));
            // the file may have been read while WoW was writing it: try once more
            if (Settings::instance().autoUpload())
                schedule(path, 30000, force, full);
            processNext();
            return;
        }
        prepared(path, force, full, r.upload, r.hash);
    });
    watcher->setFuture(QtConcurrent::run([path, base] { return prepareFile(path, base); }));
}

void SyncManager::prepared(const QString &path, bool force, bool full, const PreparedUpload &up,
                           const QByteArray &hash) {
    game::addMapNames(up.mapNames);
    auto &s = m_files[path];
    s.info = up.info;
    const UploadRecord &last = s.last;
    // The server holds this revision already: a delta would be empty, so even a forced upload sends
    // nothing. Only an explicit full upload sends everything again.
    const std::optional<DeltaBase> base = deltaBaseFor(last);
    const bool baseCovers = !full && base && base->uid == up.info.uid && base->rev >= up.info.rev;
    if (baseCovers ||
        (!force && isSuccessOutcome(last.outcome) && last.uid == up.info.uid && last.rev >= up.info.rev)) {
        m_busy = false;
        setStatus(path, Status::UpToDate,
                  baseCovers ? tr("Revision %1 is already uploaded, nothing new to send").arg(up.info.rev)
                             : tr("Revision %1 is already uploaded").arg(up.info.rev));
        processNext();
        return;
    }
    if (up.shareString.size() > 5'000'000) {
        emit log(LogLevel::Warning,
                 tr("%1: the share string has %2 characters; the server may reject it (default limit 5,000,000).")
                     .arg(s.account)
                     .arg(up.shareString.size()));
    }
    const qint64 kb = up.shareString.size() / 1024;
    setStatus(
        path, Status::Uploading,
        up.info.base
            ? tr("Uploading the changes of revisions %1–%2 (%3 KB)…").arg(*up.info.base + 1).arg(up.info.rev).arg(kb)
            : tr("Uploading revision %1 (%2 KB)…").arg(up.info.rev).arg(kb));
    const SnapshotInfo info = up.info;
    const std::optional<qint64> nextBase = up.nextBase;
    ApiClient::instance().upload(up.shareString, TokenStore::instance().token(), this,
                                 [this, path, info, nextBase, hash](const ApiResponse &r) {
                                     m_busy = false;
                                     handleUploadResult(path, info, nextBase, hash, r);
                                     processNext();
                                 });
}

void SyncManager::handleUploadResult(const QString &path, const SnapshotInfo &info,
                                     const std::optional<qint64> &nextBase, const QByteArray &hash,
                                     const ApiResponse &r) {
    auto &s = m_files[path];
    const QJsonObject data = r.data().toObject();
    const QString outcome = data.value("outcome").toString();
    const QString who = s.account.isEmpty() ? QFileInfo(path).fileName() : s.account;

    UploadRecord rec;
    rec.uid = info.uid;
    rec.rev = info.rev;
    rec.at = QDateTime::currentDateTime();
    rec.fileHash = hash;
    // a failed upload changes nothing on the server: the next delta still builds on the same base
    rec.baseUid = s.last.baseUid;
    rec.base = s.last.base;

    if (r.ok() && isSuccessOutcome(outcome)) {
        // the server now holds this revision (or a newer one): later deltas can build on it
        rec.baseUid = nextBase ? info.uid : QString();
        rec.base = nextBase.value_or(-1);
        rec.outcome = outcome;
        rec.message = data.value("message").toString();
        if (rec.message.isEmpty())
            rec.message = outcome;
        s.last = rec;
        Settings::instance().setUploadRecord(path, rec);
        const bool news = outcome == "created" || outcome == "replaced" || outcome == "delta_stored";
        setStatus(path, news ? Status::Uploaded : Status::UpToDate, rec.message);
        emit log(LogLevel::Success, tr("%1: revision %2 — %3").arg(who).arg(info.rev).arg(rec.message));
        if (news && Settings::instance().notifications())
            emit notify(tr("WorldCodex upload"),
                        tr("%1: %2 sources, %3 items uploaded.").arg(who).arg(info.sources).arg(info.items));
        return;
    }

    QString message = r.errorText();
    rec.outcome = outcome.isEmpty() ? QStringLiteral("error") : outcome;
    if (r.status == 409 && outcome == "foreign_installation") {
        message = tr("This installation belongs to a WorldCodex account. Add your API token in Settings to upload it.");
        emit tokenNeeded(message);
    } else if (r.status == 401) {
        message = tr("The API token was rejected (invalid or revoked). Update or remove it in Settings.");
        emit tokenNeeded(message);
    } else if (r.status == 422 && outcome == "missing_base") {
        message = tr("The server is missing the upload this one builds on. Sending a full upload instead.");
        rec.baseUid.clear();
        rec.base = -1;
        if (info.base) // a full upload cannot miss its base: no loop
            schedule(path, 1000, true, true);
    } else if (r.status == 429) {
        const int wait = r.retryAfter > 0 ? r.retryAfter : 3600;
        message = tr("Upload limit reached. Retrying in %1 min.").arg((wait + 59) / 60);
        schedule(path, wait * 1000, true);
    } else if (r.status == 0 || r.status >= 500) {
        message = tr("%1 Retrying in 10 min.").arg(message);
        schedule(path, kRetryMs, true);
    }
    rec.message = message;
    s.last = rec;
    Settings::instance().setUploadRecord(path, rec);
    setStatus(path, Status::Error, message);
    const bool retryingFull = outcome == "missing_base" && info.base;
    emit log(retryingFull ? LogLevel::Warning : LogLevel::Error, tr("%1: %2").arg(who, message));
    if (Settings::instance().notifications() && !retryingFull)
        emit notify(tr("WorldCodex upload failed"), message);
}

void SyncManager::setStatus(const QString &path, Status st, const QString &text) {
    auto it = m_files.find(path);
    if (it == m_files.end())
        return;
    it->status = st;
    it->statusText = text;
    emit fileUpdated(path);
}

void SyncManager::uploadShareString(const QString &text, const std::function<void(bool, QString)> &done) {
    QString cleaned = text;
    static const QRegularExpression whitespace(QStringLiteral("\\s"));
    cleaned.remove(whitespace);
    try {
        decodeShareString(cleaned); // check before sending, for a better message
    } catch (const std::exception &e) {
        done(false, QString::fromUtf8(e.what()));
        return;
    }
    ApiClient::instance().upload(cleaned, TokenStore::instance().token(), this, [this, done](const ApiResponse &r) {
        const QJsonObject data = r.data().toObject();
        const QString outcome = data.value("outcome").toString();
        if (r.ok() && isSuccessOutcome(outcome)) {
            emit log(LogLevel::Success, tr("Share string: %1").arg(data.value("message").toString(outcome)));
            done(true, data.value("message").toString(outcome));
            return;
        }
        QString message = r.errorText();
        if (r.status == 409 && outcome == "foreign_installation") {
            message = tr("This installation belongs to a WorldCodex account. Add your API token in Settings.");
            emit tokenNeeded(message);
        } else if (r.status == 422 && outcome == "missing_base") {
            message = tr("This is a delta string, but the upload it builds on is not stored. In game, untick "
                         "\"only what is new\" in /worldcodex export and upload the full string.");
        } else if (r.status == 401) {
            emit tokenNeeded(message);
        }
        emit log(LogLevel::Error, tr("Share string: %1").arg(message));
        done(false, message);
    });
}

void SyncManager::buildShareString(const QString &path, const std::function<void(bool, QString)> &done) {
    auto *watcher = new QFutureWatcher<PrepareResult>(this);
    connect(watcher, &QFutureWatcher<PrepareResult>::finished, this, [watcher, done] {
        const PrepareResult r = watcher->result();
        watcher->deleteLater();
        done(r.ok, r.ok ? r.upload.shareString : r.error);
    });
    watcher->setFuture(QtConcurrent::run([path] { return prepareFile(path); }));
}

} // namespace wcx
