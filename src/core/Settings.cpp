#include "Settings.h"
#include "UpdateSupport.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace wcx {

namespace {
QString fileKey(const QString &file) {
    // QSettings keys must not contain slashes from paths
    return QStringLiteral("uploads/") +
           QString::fromLatin1(QCryptographicHash::hash(file.toUtf8(), QCryptographicHash::Sha1).toHex());
}
} // namespace

namespace {
QString s_portableDir; // empty: normal mode
}

bool Settings::enablePortableModeIfRequested() {
    const QDir appDir(QCoreApplication::applicationDirPath());
    if (!QFileInfo::exists(appDir.filePath("portable")))
        return false;
    const QString data = appDir.filePath("data");
    if (!QDir().mkpath(data) || !QFileInfo(data).isWritable())
        return false; // e.g. unpacked into a read-only folder: fall back to the user profile
    s_portableDir = data;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, data);
    return true;
}

bool Settings::isPortable() { return !s_portableDir.isEmpty(); }

QString Settings::dataDir() {
    return isPortable() ? s_portableDir : QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

Settings &Settings::instance() {
    static Settings s;
    return s;
}

QString Settings::apiBase() const {
    QString v = m_s.value("api/base", defaultApiBase()).toString().trimmed();
    while (v.endsWith('/'))
        v.chop(1);
    return v.isEmpty() ? defaultApiBase() : v;
}
void Settings::setApiBase(const QString &url) { m_s.setValue("api/base", url.trimmed()); }

QStringList Settings::wowFolders() const { return m_s.value("sync/wowFolders").toStringList(); }
void Settings::setWowFolders(const QStringList &folders) { m_s.setValue("sync/wowFolders", folders); }
QStringList Settings::extraFiles() const { return m_s.value("sync/extraFiles").toStringList(); }
void Settings::setExtraFiles(const QStringList &files) { m_s.setValue("sync/extraFiles", files); }

bool Settings::autoUpload() const { return m_s.value("sync/auto", true).toBool(); }
void Settings::setAutoUpload(bool on) { m_s.setValue("sync/auto", on); }
bool Settings::closeToTray() const { return m_s.value("ui/closeToTray", true).toBool(); }
void Settings::setCloseToTray(bool on) { m_s.setValue("ui/closeToTray", on); }
bool Settings::startMinimized() const { return m_s.value("ui/startMinimized", false).toBool(); }
void Settings::setStartMinimized(bool on) { m_s.setValue("ui/startMinimized", on); }
bool Settings::notifications() const { return m_s.value("ui/notifications", true).toBool(); }
void Settings::setNotifications(bool on) { m_s.setValue("ui/notifications", on); }

QString Settings::locale() const { return m_s.value("ui/locale", "enUS").toString(); }
void Settings::setLocale(const QString &locale) { m_s.setValue("ui/locale", locale); }
QString Settings::theme() const { return m_s.value("ui/theme", "system").toString(); }
void Settings::setTheme(const QString &theme) { m_s.setValue("ui/theme", theme); }

bool Settings::updateAutoCheck() const { return m_s.value("update/autoCheck", true).toBool(); }
void Settings::setUpdateAutoCheck(bool on) { m_s.setValue("update/autoCheck", on); }
bool Settings::updatePrereleases() const {
    return m_s.value("update/prereleases", update::isPrerelease(update::currentVersion())).toBool();
}
void Settings::setUpdatePrereleases(bool on) { m_s.setValue("update/prereleases", on); }
QString Settings::skippedVersion() const { return m_s.value("update/skipped").toString(); }
void Settings::setSkippedVersion(const QString &version) { m_s.setValue("update/skipped", version); }
QDateTime Settings::lastUpdateCheck() const { return m_s.value("update/lastCheck").toDateTime(); }
void Settings::setLastUpdateCheck(const QDateTime &at) { m_s.setValue("update/lastCheck", at); }

UploadRecord Settings::uploadRecord(const QString &file) const {
    const QString k = fileKey(file);
    UploadRecord r;
    r.uid = m_s.value(k + "/uid").toString();
    r.rev = m_s.value(k + "/rev", -1).toLongLong();
    r.outcome = m_s.value(k + "/outcome").toString();
    r.message = m_s.value(k + "/message").toString();
    r.at = m_s.value(k + "/at").toDateTime();
    r.fileHash = m_s.value(k + "/hash").toByteArray();
    r.baseUid = m_s.value(k + "/baseUid").toString();
    r.base = m_s.value(k + "/base", -1).toLongLong();
    // Records of app versions before delta uploads have no base. Their successful upload was a full one of
    // a SavedVariables file, sealed at logout: a valid base for the next delta.
    static const QStringList stored{"created", "replaced", "unchanged", "outdated"};
    if (!m_s.contains(k + "/base") && stored.contains(r.outcome) && r.rev > 0 && !r.uid.isEmpty()) {
        r.baseUid = r.uid;
        r.base = r.rev;
    }
    return r;
}

void Settings::setUploadRecord(const QString &file, const UploadRecord &r) {
    const QString k = fileKey(file);
    m_s.setValue(k + "/uid", r.uid);
    m_s.setValue(k + "/rev", r.rev);
    m_s.setValue(k + "/outcome", r.outcome);
    m_s.setValue(k + "/message", r.message);
    m_s.setValue(k + "/at", r.at);
    m_s.setValue(k + "/hash", r.fileHash);
    m_s.setValue(k + "/baseUid", r.baseUid);
    m_s.setValue(k + "/base", r.base);
}

QByteArray Settings::windowGeometry() const { return m_s.value("ui/geometry").toByteArray(); }
void Settings::setWindowGeometry(const QByteArray &g) { m_s.setValue("ui/geometry", g); }
QByteArray Settings::splitterState(const QString &name) const { return m_s.value("ui/splitter/" + name).toByteArray(); }
void Settings::setSplitterState(const QString &name, const QByteArray &s) { m_s.setValue("ui/splitter/" + name, s); }

} // namespace wcx
