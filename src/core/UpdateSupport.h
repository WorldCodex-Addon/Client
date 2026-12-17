#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonArray>
#include <QString>
#include <QUrl>

// The parts of the updater that need no network or UI, so the tests can reach them.
namespace wcx::update {

// A GitHub release newer than the running version.
struct Release {
    QString version; // tag without the leading "v": 1.2.0, 1.2.0-beta.1
    QString notes;   // Markdown
    QUrl page;       // the release on github.com
    bool prerelease = false;
    // the build for this platform; empty when the release has none
    QString assetName;
    QUrl assetUrl;
    qint64 assetSize = 0;
    // SHA256SUMS of all builds and its Ed25519 signature
    QUrl checksumsUrl;
    QUrl signatureUrl;

    bool isValid() const { return !version.isEmpty(); }
};

// Compares release versions such as 1.2.0 or v1.2.0-beta.1 (semantic versioning): negative, 0 or
// positive. A pre-release sorts before its release: 1.2.0-beta.2 < 1.2.0-rc.1 < 1.2.0.
int compareVersions(QStringView a, QStringView b);
bool isPrerelease(QStringView version);

// The version of this build: the release tag when built by release.yml, otherwise the project version.
QString currentVersion();

// The end of the release file name built for this platform, e.g. "-Linux-x86_64.AppImage".
// Empty on platforms without a release build.
QString assetSuffix();

// The newest release in GitHub's /releases list that is newer than `current`. Drafts are left out,
// and pre-releases unless `includePrereleases`, and so are releases without a file ending in `suffix`
// (unless `suffix` is empty). Returns an invalid Release when there is none.
Release pickRelease(const QJsonArray &releases, const QString &current, bool includePrereleases, const QString &suffix);

// `sha256sum` output ("<hex>  <name>" per line) as file name -> lowercase hex hash.
QHash<QString, QByteArray> parseChecksums(const QByteArray &text);

// Checks an Ed25519 signature (base64, as `openssl pkeyutl -sign -rawin | base64` writes it) of
// `message` against a base64 public key of 32 bytes.
bool verifySignature(const QByteArray &message, const QByteArray &signatureBase64, const QByteArray &publicKeyBase64);

// The public key that release checksums must be signed with (packaging/update-signing-key.pub).
// Empty in builds without one: those only point to the download page.
QByteArray publicKey();

// Unpacks a ZIP archive (stored or deflated entries, no ZIP64) into `destDir`. Entries that would
// land outside of it are rejected. Returns false with `error` set on any problem.
bool extractZip(const QString &zipPath, const QString &destDir, QString *error);

} // namespace wcx::update
