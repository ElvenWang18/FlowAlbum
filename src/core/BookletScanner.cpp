#include "BookletScanner.h"

#include "MetadataReader.h"

#include <QCollator>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>

#include <algorithm>

namespace core {
namespace {

constexpr qint64 kMinImageBytes = 8 * 1024;      // 8 KB threshold to filter junk thumbnails
constexpr qint64 kFingerprintChunk = 64 * 1024;  // Head 64 KB + Tail 64 KB fingerprint
constexpr int kMaxScanDepth = 2;

bool isSupportedImageFile(const QFileInfo& fi) {
    const QString name = fi.fileName();
    if (name.startsWith(QLatin1Char('.')) || name.startsWith(QStringLiteral("._"))) {
        return false;
    }
    const QString ext = fi.suffix().toLower();
    return ext == QStringLiteral("jpg") ||
           ext == QStringLiteral("jpeg") ||
           ext == QStringLiteral("png") ||
           ext == QStringLiteral("webp") ||
           ext == QStringLiteral("bmp");
}

bool directoryContainsAudio(const QDir& dir) {
    const QFileInfoList files = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
    for (const QFileInfo& fi : files) {
        if (MetadataReader::isSupportedAudioFile(fi.absoluteFilePath())) {
            return true;
        }
    }
    return false;
}

QString normalizedPathKey(const QString& path) {
    if (path.isEmpty()) {
        return {};
    }
    const QFileInfo fi(path);
    const QString canon = fi.canonicalFilePath();
    const QString clean = QDir::cleanPath(canon.isEmpty() ? fi.absoluteFilePath() : canon);
#ifdef Q_OS_WIN
    return clean.toLower();
#else
    return clean;
#endif
}

QByteArray computeImageFingerprint(const QString& filePath) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    const qint64 size = file.size();
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(QByteArray::number(size));
    hash.addData(QByteArrayView("|"));

    if (size <= kFingerprintChunk * 2) {
        hash.addData(file.readAll());
    } else {
        hash.addData(file.read(kFingerprintChunk));
        if (file.seek(size - kFingerprintChunk)) {
            hash.addData(file.read(kFingerprintChunk));
        }
    }
    return hash.result().toHex();
}

void collectImagesRecursive(const QString& dirPath,
                            int depth,
                            const QString& primaryPathKey,
                            QSet<QByteArray>& seenFingerprints,
                            QVector<BookletImage>& out) {
    const QDir dir(dirPath);
    if (!dir.exists()) {
        return;
    }

    // For subdirectories (depth >= 1), abort immediately if this folder holds audio tracks
    // so we never accidentally sweep another disc or nested sub-album's covers.
    if (depth >= 1 && directoryContainsAudio(dir)) {
        return;
    }

    const QFileInfoList files = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
    for (const QFileInfo& fi : files) {
        if (!isSupportedImageFile(fi)) {
            continue;
        }
        if (fi.size() < kMinImageBytes) {
            continue;
        }

        const QString absPath = QDir::cleanPath(fi.absoluteFilePath());
        if (!primaryPathKey.isEmpty() && normalizedPathKey(absPath) == primaryPathKey) {
            continue;
        }

        const QByteArray fp = computeImageFingerprint(absPath);
        if (!fp.isEmpty()) {
            if (seenFingerprints.contains(fp)) {
                continue;
            }
            seenFingerprints.insert(fp);
        }

        BookletImage img;
        img.filePath = absPath;
        img.fileName = fi.fileName();
        img.fileSize = fi.size();
        out.push_back(std::move(img));
    }

    if (depth >= kMaxScanDepth) {
        return;
    }

    const QFileInfoList subDirs = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    for (const QFileInfo& sub : subDirs) {
        const QString name = sub.fileName();
        if (name.startsWith(QLatin1Char('.'))) {
            continue;
        }
        collectImagesRecursive(sub.absoluteFilePath(), depth + 1, primaryPathKey, seenFingerprints, out);
    }
}

} // namespace

QVector<BookletImage> BookletScanner::scanAlbumBooklet(const QString& albumFolder,
                                                       const QString& primaryCoverPath) {
    QVector<BookletImage> results;
    if (albumFolder.isEmpty() || !QDir(albumFolder).exists()) {
        return results;
    }

    const QString primaryKey = normalizedPathKey(primaryCoverPath);
    QSet<QByteArray> seenFingerprints;
    if (!primaryCoverPath.isEmpty() && QFileInfo::exists(primaryCoverPath)) {
        const QByteArray primaryFp = computeImageFingerprint(primaryCoverPath);
        if (!primaryFp.isEmpty()) {
            seenFingerprints.insert(primaryFp);
        }
    }

    collectImagesRecursive(albumFolder, 0, primaryKey, seenFingerprints, results);

    // Natural sort (e.g. Page 2 before Page 10)
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);

    const QDir baseDir(albumFolder);
    std::stable_sort(results.begin(), results.end(), [&](const BookletImage& a, const BookletImage& b) {
        const QString relA = baseDir.relativeFilePath(a.filePath);
        const QString relB = baseDir.relativeFilePath(b.filePath);
        return collator.compare(relA, relB) < 0;
    });

    return results;
}

} // namespace core
