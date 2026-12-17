#include "UpdateSupport.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QVersionNumber>
#include <QtEndian>

#include <monocypher-ed25519.h>
#include <utility>
#include <zlib.h>

namespace wcx::update {

namespace {

QStringView stripTag(QStringView v) {
    v = v.trimmed();
    if (v.startsWith(u'v') || v.startsWith(u'V'))
        v = v.mid(1);
    if (const qsizetype plus = v.indexOf(u'+'); plus >= 0) // build metadata does not count
        v = v.left(plus);
    return v;
}

template <typename T>
int threeWay(const T &a, const T &b) {
    if (a < b)
        return -1;
    return b < a ? 1 : 0;
}

// -1, 0, 1 for one dot-separated pre-release identifier: numbers sort numerically and before words.
int compareIdentifier(QStringView a, QStringView b) {
    bool aNum = false;
    bool bNum = false;
    const qulonglong an = a.toULongLong(&aNum);
    const qulonglong bn = b.toULongLong(&bNum);
    if (aNum && bNum)
        return threeWay(an, bn);
    if (aNum != bNum)
        return aNum ? -1 : 1;
    // words with a number at the end (RC2, beta10) compare the number as a number
    auto digitsAt = [](QStringView v) {
        qsizetype i = v.size();
        while (i > 0 && v[i - 1].isDigit())
            --i;
        return i;
    };
    const qsizetype aDigits = digitsAt(a);
    const qsizetype bDigits = digitsAt(b);
    if (aDigits < a.size() && bDigits < b.size()) {
        if (const int c = threeWay(a.left(aDigits).compare(b.left(bDigits), Qt::CaseInsensitive), 0); c != 0)
            return c;
        return threeWay(a.mid(aDigits).toULongLong(), b.mid(bDigits).toULongLong());
    }
    return threeWay(a.compare(b, Qt::CaseInsensitive), 0);
}

} // namespace

int compareVersions(QStringView a, QStringView b) {
    a = stripTag(a);
    b = stripTag(b);
    const qsizetype aDash = a.indexOf(u'-');
    const qsizetype bDash = b.indexOf(u'-');
    const QStringView aPre = aDash < 0 ? QStringView() : a.mid(aDash + 1);
    const QStringView bPre = bDash < 0 ? QStringView() : b.mid(bDash + 1);
    const QVersionNumber aNum = QVersionNumber::fromString(aDash < 0 ? a : a.left(aDash)).normalized();
    const QVersionNumber bNum = QVersionNumber::fromString(bDash < 0 ? b : b.left(bDash)).normalized();
    if (const int c = QVersionNumber::compare(aNum, bNum); c != 0)
        return c < 0 ? -1 : 1;
    if (aPre.isEmpty() || bPre.isEmpty()) // a release sorts after its pre-releases
        return threeWay(aPre.isEmpty(), bPre.isEmpty());
    const QList<QStringView> aIds = aPre.split(u'.');
    const QList<QStringView> bIds = bPre.split(u'.');
    for (qsizetype i = 0; i < std::min(aIds.size(), bIds.size()); ++i)
        if (const int c = compareIdentifier(aIds[i], bIds[i]); c != 0)
            return c;
    return threeWay(aIds.size(), bIds.size());
}

bool isPrerelease(QStringView version) { return stripTag(version).contains(u'-'); }

QString currentVersion() {
    const QString tag = QString::fromLatin1(WCX_VERSION_TAG);
    return stripTag(tag.isEmpty() ? QStringLiteral(WCX_VERSION) : tag).toString();
}

QString assetSuffix() {
#if defined(Q_OS_WIN) && defined(Q_PROCESSOR_X86_64)
    return QStringLiteral("-Windows-x64.zip");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("-macOS.dmg");
#elif defined(Q_OS_LINUX) && defined(Q_PROCESSOR_X86_64)
    return QStringLiteral("-Linux-x86_64.AppImage");
#else
    return {};
#endif
}

Release pickRelease(const QJsonArray &releases, const QString &current, bool includePrereleases,
                    const QString &suffix) {
    Release best;
    for (const auto &value : releases) {
        const QJsonObject o = value.toObject();
        const bool pre = o.value("prerelease").toBool();
        if (o.value("draft").toBool() || (pre && !includePrereleases))
            continue;
        const QString version = stripTag(o.value("tag_name").toString()).toString();
        if (version.isEmpty() || QVersionNumber::fromString(version).isNull())
            continue;
        if (compareVersions(version, current) <= 0 || (best.isValid() && compareVersions(version, best.version) <= 0))
            continue;
        Release r;
        r.version = version;
        r.notes = o.value("body").toString();
        r.page = QUrl(o.value("html_url").toString());
        r.prerelease = pre;
        for (const auto assets = o.value("assets").toArray(); const auto &av : assets) {
            const QJsonObject a = av.toObject();
            const QString name = a.value("name").toString();
            const QUrl url(a.value("browser_download_url").toString());
            if (name == QLatin1String("SHA256SUMS")) {
                r.checksumsUrl = url;
            } else if (name == QLatin1String("SHA256SUMS.sig")) {
                r.signatureUrl = url;
            } else if (!suffix.isEmpty() && name.endsWith(suffix)) {
                r.assetName = name;
                r.assetUrl = url;
                r.assetSize = a.value("size").toInteger();
            }
        }
        // A release can go out before every build is attached (macOS runners are often busy): offer it
        // here only once it has the build for this platform.
        if (!suffix.isEmpty() && r.assetName.isEmpty())
            continue;
        best = r;
    }
    return best;
}

QHash<QString, QByteArray> parseChecksums(const QByteArray &text) {
    QHash<QString, QByteArray> sums;
    for (const auto lines = text.split('\n'); const QByteArray &raw : lines) {
        const QByteArray line = raw.trimmed();
        const qsizetype space = line.indexOf(' ');
        if (space != 64)
            continue;
        QByteArray name = line.mid(space).trimmed();
        if (name.startsWith('*')) // binary mode marker
            name.remove(0, 1);
        if (!name.isEmpty())
            sums.insert(QString::fromUtf8(name), line.left(space).toLower());
    }
    return sums;
}

bool verifySignature(const QByteArray &message, const QByteArray &signatureBase64, const QByteArray &publicKeyBase64) {
    const auto sig = QByteArray::fromBase64Encoding(signatureBase64.trimmed(), QByteArray::AbortOnBase64DecodingErrors);
    const auto key = QByteArray::fromBase64Encoding(publicKeyBase64.trimmed(), QByteArray::AbortOnBase64DecodingErrors);
    if (!sig || !key || sig.decoded.size() != 64 || key.decoded.size() != 32)
        return false;
    return crypto_ed25519_check(reinterpret_cast<const uint8_t *>(sig.decoded.constData()),
                                reinterpret_cast<const uint8_t *>(key.decoded.constData()),
                                reinterpret_cast<const uint8_t *>(message.constData()),
                                static_cast<size_t>(message.size())) == 0;
}

QByteArray publicKey() { return QByteArrayLiteral(WCX_UPDATE_PUBLIC_KEY); }

// ---------------------------------------------------------------------------------------- ZIP

namespace {

constexpr quint32 kEndOfCentralDir = 0x06054b50;
constexpr quint32 kCentralHeader = 0x02014b50;
constexpr quint32 kLocalHeader = 0x04034b50;
constexpr qsizetype kZip64Marker = 0xFFFFFFFF; // the real value is in a ZIP64 extra field

template <typename T>
T readLE(const QByteArray &data, qsizetype pos) {
    return qFromLittleEndian<T>(data.constData() + pos);
}

bool fail(QString *error, const QString &message) {
    if (error)
        *error = message;
    return false;
}

// A relative path below the destination, or empty when the entry name is unsafe.
QString safeRelativePath(QString name) {
    name.replace(u'\\', u'/');
    if (name.startsWith(u'/') || (name.size() > 1 && name[1] == u':'))
        return {};
    QString clean = QDir::cleanPath(name);
    if (clean == QLatin1String("..") || clean.startsWith(QLatin1String("../")) || clean == QLatin1String("."))
        return {};
    return clean;
}

bool inflateRaw(const char *in, qsizetype inSize, QByteArray &out) {
    z_stream zs{};
    if (inflateInit2(&zs, -15) != Z_OK)
        return false;
    zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(in)); // zlib's API is not const
    zs.avail_in = static_cast<uInt>(inSize);
    zs.next_out = reinterpret_cast<Bytef *>(out.data());
    zs.avail_out = static_cast<uInt>(out.size());
    const int rc = inflate(&zs, Z_FINISH);
    const bool ok = rc == Z_STREAM_END && std::cmp_equal(zs.total_out, out.size());
    inflateEnd(&zs);
    return ok;
}

} // namespace

bool extractZip(const QString &zipPath, const QString &destDir, QString *error) {
    QFile file(zipPath);
    if (!file.open(QIODevice::ReadOnly))
        return fail(error, QObject::tr("Cannot open %1: %2").arg(zipPath, file.errorString()));
    const QByteArray zip = file.readAll();
    file.close();

    // the end-of-central-directory record sits in the last 64 KiB + 22 bytes (after an optional comment)
    qsizetype eocd = -1;
    for (qsizetype pos = zip.size() - 22; pos >= 0 && pos >= zip.size() - 22 - 0xFFFF; --pos) {
        if (readLE<quint32>(zip, pos) == kEndOfCentralDir) {
            eocd = pos;
            break;
        }
    }
    if (eocd < 0)
        return fail(error, QObject::tr("Not a ZIP archive."));
    const auto count = readLE<quint16>(zip, eocd + 10);
    const auto cdSize = static_cast<qsizetype>(readLE<quint32>(zip, eocd + 12));
    const auto cdOffset = static_cast<qsizetype>(readLE<quint32>(zip, eocd + 16));
    if (count == 0xFFFF || cdOffset == kZip64Marker || cdOffset + cdSize > eocd)
        return fail(error, QObject::tr("Unsupported or damaged ZIP archive."));

    const QDir dest(destDir);
    qsizetype pos = cdOffset;
    for (quint16 i = 0; i < count; ++i) {
        if (pos + 46 > eocd || readLE<quint32>(zip, pos) != kCentralHeader)
            return fail(error, QObject::tr("Damaged ZIP archive."));
        const auto flags = readLE<quint16>(zip, pos + 8);
        const auto method = readLE<quint16>(zip, pos + 10);
        const auto crc = readLE<quint32>(zip, pos + 16);
        const auto packed = static_cast<qsizetype>(readLE<quint32>(zip, pos + 20));
        const auto size = static_cast<qsizetype>(readLE<quint32>(zip, pos + 24));
        const auto nameLen = static_cast<qsizetype>(readLE<quint16>(zip, pos + 28));
        const auto extraLen = static_cast<qsizetype>(readLE<quint16>(zip, pos + 30));
        const auto commentLen = static_cast<qsizetype>(readLE<quint16>(zip, pos + 32));
        const auto local = static_cast<qsizetype>(readLE<quint32>(zip, pos + 42));
        if (pos + 46 + nameLen > eocd)
            return fail(error, QObject::tr("Damaged ZIP archive."));
        const QString name = QString::fromUtf8(zip.mid(pos + 46, nameLen));
        pos += 46 + nameLen + extraLen + commentLen;

        if ((flags & 0x1U) != 0)
            return fail(error, QObject::tr("Encrypted ZIP entries are not supported."));
        if (packed == kZip64Marker || size == kZip64Marker || local == kZip64Marker)
            return fail(error, QObject::tr("ZIP64 archives are not supported."));
        const QString rel = safeRelativePath(name);
        if (rel.isEmpty())
            return fail(error, QObject::tr("Unsafe path in the archive: %1").arg(name));
        const bool isDir = name.endsWith(u'/') || name.endsWith(u'\\');
        if (isDir) {
            if (!dest.mkpath(rel))
                return fail(error, QObject::tr("Cannot create folder %1").arg(dest.filePath(rel)));
            continue;
        }

        if (local + 30 > zip.size() || readLE<quint32>(zip, local) != kLocalHeader)
            return fail(error, QObject::tr("Damaged ZIP archive."));
        const qsizetype dataPos = local + 30 + readLE<quint16>(zip, local + 26) + readLE<quint16>(zip, local + 28);
        if (dataPos + packed > zip.size())
            return fail(error, QObject::tr("Damaged ZIP archive."));

        QByteArray content;
        if (method == 0) {
            if (packed != size)
                return fail(error, QObject::tr("Damaged ZIP archive."));
            content = zip.mid(dataPos, size);
        } else if (method == 8) {
            content.resize(size);
            if (size > 0 && !inflateRaw(zip.constData() + dataPos, packed, content))
                return fail(error, QObject::tr("Cannot unpack %1.").arg(name));
        } else {
            return fail(error, QObject::tr("Unsupported compression in %1.").arg(name));
        }
        if (crc32(0L, reinterpret_cast<const Bytef *>(content.constData()), static_cast<uInt>(content.size())) != crc)
            return fail(error, QObject::tr("Checksum error in %1.").arg(name));

        const QString target = dest.filePath(rel);
        if (!QDir().mkpath(QFileInfo(target).absolutePath()))
            return fail(error, QObject::tr("Cannot create folder for %1").arg(target));
        QFile out(target);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(content) != content.size())
            return fail(error, QObject::tr("Cannot write %1: %2").arg(target, out.errorString()));
    }
    return true;
}

} // namespace wcx::update
