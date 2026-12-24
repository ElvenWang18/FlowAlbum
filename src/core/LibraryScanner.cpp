#include "LibraryScanner.h"

#include "ColorExtractor.h"
#include "MetadataReader.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMetaObject>
#include <QtConcurrent/QtConcurrent>

namespace core {

LibraryScanner::LibraryScanner(LibraryDatabase& db, QString coverCacheDir, QObject* parent)
    : QObject(parent)
    , m_db(db)
    , m_coverCacheDir(std::move(coverCacheDir)) {
    QDir().mkpath(m_coverCacheDir);
}

void LibraryScanner::scanFolderAsync(const QString& rootFolder) {
    if (rootFolder.isEmpty() || m_scanning.exchange(true)) {
        return;
    }

    emit scanStarted(rootFolder);

    (void)QtConcurrent::run([this, rootFolder]() {
        // Perform all disk I/O, metadata decoding, and color extraction off the UI thread.
        QHash<QString, QStringList> folderFiles;
        QDirIterator it(rootFolder, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            if (MetadataReader::isSupportedAudioFile(path)) {
                const QString albumFolder = QDir::cleanPath(QFileInfo(path).absolutePath());
                folderFiles[albumFolder].push_back(QDir::cleanPath(path));
            }
        }

        QVector<ScannedAlbumBatch> batches;
        batches.reserve(folderFiles.size());
        int totalTracks = 0;

        for (auto iter = folderFiles.cbegin(); iter != folderFiles.cend(); ++iter) {
            const QString& folderPath = iter.key();
            QStringList files = iter.value();
            files.sort(Qt::CaseInsensitive);

            ScannedAlbumBatch batch;
            batch.album.folderPath = folderPath;
            batch.album.sourceType = QStringLiteral("local");
            batch.tracks.reserve(files.size());

            QByteArray embeddedCover;
            QString embeddedMime;
            int fallbackIndex = 1;

            for (const QString& filePath : files) {
                const ParsedTrackMetadata meta = MetadataReader::read(filePath);
                if (batch.album.title.isEmpty()) batch.album.title = meta.album;
                if (batch.album.artist.isEmpty()) {
                    batch.album.artist = !meta.albumArtist.isEmpty() ? meta.albumArtist : meta.artist;
                }
                if (batch.album.year <= 0 && meta.year > 0) batch.album.year = meta.year;
                if (embeddedCover.isEmpty() && !meta.embeddedCoverData.isEmpty()) {
                    embeddedCover = meta.embeddedCoverData;
                    embeddedMime = meta.embeddedCoverMime;
                }

                TrackInfo track;
                track.discNumber = meta.discNumber > 0 ? meta.discNumber : 1;
                track.trackNumber = meta.trackNumber > 0 ? meta.trackNumber : fallbackIndex;
                track.title = meta.title;
                track.artist = meta.artist;
                track.filePath = filePath;
                track.durationMs = meta.durationMs;
                track.sampleRate = meta.sampleRate;
                track.bitDepth = meta.bitDepth;
                track.codec = meta.codec;
                batch.tracks.push_back(std::move(track));

                ++fallbackIndex;
                ++totalTracks;
            }

            QString coverPath = MetadataReader::findFolderCover(folderPath);
            if (coverPath.isEmpty() && !embeddedCover.isEmpty()) {
                const QString ext = embeddedMime.contains(QStringLiteral("png"), Qt::CaseInsensitive)
                                        ? QStringLiteral("png")
                                        : QStringLiteral("jpg");
                const QString hash = QString::fromLatin1(
                    QCryptographicHash::hash(folderPath.toUtf8(), QCryptographicHash::Sha1).toHex()
                );
                const QString cachedPath = QDir(m_coverCacheDir).filePath(hash + QLatin1Char('.') + ext);
                QFile out(cachedPath);
                if (out.open(QIODevice::WriteOnly)) {
                    out.write(embeddedCover);
                    out.close();
                    coverPath = cachedPath;
                }
            }
            batch.album.coverPath = coverPath;

            const AlbumPalette palette = ColorExtractor::extractFromImage(coverPath);
            batch.album.accentColor = palette.accentHex;
            batch.album.secondaryColor = palette.secondaryHex;
            batch.album.highlightColor = palette.highlightHex;
            batch.album.ambientColor = palette.ambientHex;

            const QString albumTitle = batch.album.title;
            batches.push_back(std::move(batch));
            emit scanProgress(totalTracks, albumTitle);
        }

        // Commit to SQLite strictly on the database's owning (main) thread.
        QMetaObject::invokeMethod(this, [this, rootFolder, batches = std::move(batches), totalTracks]() mutable {
            m_db.addLibraryFolder(rootFolder);
            int savedAlbums = 0;
            for (auto& batch : batches) {
                const std::int64_t albumId = m_db.upsertAlbum(batch.album);
                if (albumId > 0) {
                    for (TrackInfo& t : batch.tracks) {
                        t.albumId = albumId;
                        m_db.upsertTrack(t);
                    }
                    m_db.refreshAlbumStats(albumId);
                    ++savedAlbums;
                }
            }
            m_scanning.store(false);
            emit scanFinished(savedAlbums, totalTracks);
        }, Qt::QueuedConnection);
    });
}

} // namespace core
