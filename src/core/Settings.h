#pragma once

#include <QDateTime>
#include <QSettings>
#include <QString>
#include <QStringList>

namespace wcx {

// Result of the last upload of one SavedVariables file.
struct UploadRecord {
    QString uid;
    qint64 rev = -1;
    QString outcome; // created, replaced, unchanged, ... or "error"
    QString message;
    QDateTime at;
    QByteArray fileHash; // hash of the file content that was uploaded
    // The revision of installation baseUid the server is known to hold, sealed: the base of the next delta
    // upload (-1: none, the next upload is a full one). Kept across failed uploads.
    QString baseUid;
    qint64 base = -1;
};

// Typed access to the persistent settings (QSettings: registry, plist or ini depending on the OS).
// Never stores the API token: that lives in the OS credential store (TokenStore).
class Settings {
public:
    static Settings &instance();

    // Portable mode: a file named "portable" next to the executable keeps settings and the catalog
    // in a "data" folder beside the app instead of the user profile. Call before instance().
    static bool enablePortableModeIfRequested();
    static bool isPortable();
    static QString dataDir(); // catalog and other app data

    static QString defaultApiBase() { return QStringLiteral("https://worldcodex.net/api/v1"); }

    QString apiBase() const;
    void setApiBase(const QString &url);

    QStringList wowFolders() const; // folders searched for WTF/Account/*/SavedVariables/WorldCodex.lua
    void setWowFolders(const QStringList &folders);
    QStringList extraFiles() const; // WorldCodex.lua files added by hand
    void setExtraFiles(const QStringList &files);

    bool autoUpload() const;
    void setAutoUpload(bool on);
    bool closeToTray() const;
    void setCloseToTray(bool on);
    bool startMinimized() const;
    void setStartMinimized(bool on);
    bool notifications() const;
    void setNotifications(bool on);

    QString locale() const; // preferred client locale for names, e.g. deDE
    void setLocale(const QString &locale);

    QString theme() const; // system, light, dark
    void setTheme(const QString &theme);

    bool updateAutoCheck() const; // look for a new release on GitHub once a day
    void setUpdateAutoCheck(bool on);
    bool updatePrereleases() const; // offer pre-releases (default: when this build is one)
    void setUpdatePrereleases(bool on);
    QString skippedVersion() const; // "Skip this version": not offered again by the automatic check
    void setSkippedVersion(const QString &version);
    QDateTime lastUpdateCheck() const;
    void setLastUpdateCheck(const QDateTime &at);

    UploadRecord uploadRecord(const QString &file) const;
    void setUploadRecord(const QString &file, const UploadRecord &record);

    QByteArray windowGeometry() const;
    void setWindowGeometry(const QByteArray &g);
    QByteArray splitterState(const QString &name) const;
    void setSplitterState(const QString &name, const QByteArray &s);

    void sync() { m_s.sync(); } // write pending changes now, e.g. before a restart

private:
    Settings() = default;
    mutable QSettings m_s;
};

} // namespace wcx
