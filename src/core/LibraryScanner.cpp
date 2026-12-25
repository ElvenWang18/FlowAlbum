#include "LibraryScanner.h"

#include "ColorExtractor.h"
#include "CueSheetParser.h"
#include "MetadataReader.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMetaObject>
#include <QRegularExpression>
#include <QSet>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>

namespace core {

namespace {

bool isDiscFolderName(const QString& dirName, int& outDiscNumber) {
    static const QRegularExpression kDiscRe(
        QStringLiteral(R"(^(?:cd|disc|disk|d)\s*0*(\d+)(?:\s*[-_.\s(\x{FF08}].*)?$)"),
        QRegularExpression::CaseInsensitiveOption
    );
    const auto m = kDiscRe.match(dirName.trimmed());
    if (!m.hasMatch()) {
        return false;
    }
    const int num = m.captured(1).toInt();
    if (num <= 0 || num > 99) {
        return false;
    }
    outDiscNumber = num;
    return true;
}

QString deriveAlbumTitleFromFolder(const QString& folderPath, int& inOutYear) {
    const QString folderName = QDir(folderPath).dirName();
    if (folderName.isEmpty()) {
        return QStringLiteral("未命名专辑");
    }
    static const QRegularExpression kYearPrefix(QStringLiteral(R"(^\s*((?:19|20)\d{2})\s*[-–_ ]\s*(.+)$)"));
    const auto m = kYearPrefix.match(folderName);
    if (m.hasMatch()) {
        if (inOutYear <= 0) {
            inOutYear = m.captured(1).toInt();
        }
        return m.captured(2).trimmed();
    }
    return folderName;
}

QString deriveArtistFromParentFolder(const QString& albumFolder) {
    QDir parent(albumFolder);
    if (parent.cdUp() && !parent.dirName().isEmpty()) {
        return parent.dirName();
    }
    return QStringLiteral("未知歌手");
}

QString normalizeLookupKey(const QString& path) {
    const QString cleaned = QDir::cleanPath(path);
#ifdef _WIN32
    return cleaned.toLower();
#else
    return cleaned;
#endif
}

struct NormalFileItem {
    QString filePath;
    QString sourceFolder;
    int inferredDisc = 0;
};

struct CueWorkItem {
    CueSheetAlbum cueAlbum;
    QString sourceFolder;
    int inferredDisc = 0;
};

struct AlbumWorkGroup {
    QString albumFolder;
    QStringList coverSearchFolders;
    QVector<CueWorkItem> cueItems;
    QVector<NormalFileItem> normalItems;
};

} // namespace

LibraryScanner::LibraryScanner(LibraryDatabase& db, QString coverCacheDir, QObject* parent)
    : QObject(parent)
    , m_db(db)
    , m_coverCacheDir(std::move(coverCacheDir)) {
    QDir().mkpath(m_coverCacheDir);
}

bool LibraryScanner::detectDiscSubfolder(const QString& folderPath,
                                         const QString& rootFolder,
                                         QString& outParentFolder,
                                         int& outDiscNumber) {
    const QString cleanFolder = QDir::cleanPath(folderPath);
    const QString cleanRoot = QDir::cleanPath(rootFolder);

    // Never climb above the selected root folder itself
    if (normalizeLookupKey(cleanFolder) == normalizeLookupKey(cleanRoot)) {
        return false;
    }

    QDir dir(cleanFolder);
    int discNum = 0;
    if (!isDiscFolderName(dir.dirName(), discNum)) {
        return false;
    }

    if (!dir.cdUp()) {
        return false;
    }
    const QString parentPath = QDir::cleanPath(dir.absolutePath());
    if (parentPath.isEmpty() || normalizeLookupKey(parentPath) == normalizeLookupKey(cleanFolder)) {
        return false;
    }

    outParentFolder = parentPath;
    outDiscNumber = discNum;
    return true;
}

void LibraryScanner::scanFolderAsync(const QString& rootFolder) {
    if (rootFolder.isEmpty() || m_scanning.exchange(true)) {
        return;
    }

    emit scanStarted(rootFolder);

    // Snapshot existing (file_path -> {album_folder, file_mtime}) on DB's owning thread for incremental skipping
    auto existingTrackMap = m_db.loadTrackFolderMtimeMap();

    (void)QtConcurrent::run([this, rootFolder, existingTrackMap = std::move(existingTrackMap)]() {
        const QString cleanRoot = QDir::cleanPath(rootFolder);

        // 1. Walk directory tree and separate .cue files from audio files
        QStringList cueFiles;
        QStringList audioFiles;
        QDirIterator it(cleanRoot, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = QDir::cleanPath(it.next());
            const QString ext = QFileInfo(path).suffix().toLower();
            if (ext == QStringLiteral("cue")) {
                cueFiles.push_back(path);
            } else if (MetadataReader::isSupportedAudioFile(path)) {
                audioFiles.push_back(path);
            }
        }
        cueFiles.sort(Qt::CaseInsensitive);
        audioFiles.sort(Qt::CaseInsensitive);

        auto addCoverSearchFolder = [](AlbumWorkGroup& grp, const QString& folder) {
            if (!grp.coverSearchFolders.contains(folder)) {
                grp.coverSearchFolders.push_back(folder);
            }
        };

        // 2. Parse all .cue sheets first & record referenced monolithic audio files so they aren't double-imported
        QHash<QString, AlbumWorkGroup> groups;
        QSet<QString> cueConsumedAudioKeys;
        QStringList staleMonolithicPaths;

        for (const QString& cuePath : cueFiles) {
            CueSheetAlbum cueAlbum;
            if (!CueSheetParser::parseCueFile(cuePath, cueAlbum)) {
                continue;
            }
            for (const QString& refAudio : cueAlbum.referencedAudioFiles) {
                cueConsumedAudioKeys.insert(normalizeLookupKey(refAudio));
                if (existingTrackMap.contains(refAudio)) {
                    staleMonolithicPaths.push_back(refAudio);
                }
            }

            const QString sourceFolder = QDir::cleanPath(QFileInfo(cuePath).absolutePath());
            QString albumFolder = sourceFolder;
            int inferredDisc = 0;
            detectDiscSubfolder(sourceFolder, cleanRoot, albumFolder, inferredDisc);

            AlbumWorkGroup& grp = groups[albumFolder];
            if (grp.albumFolder.isEmpty()) {
                grp.albumFolder = albumFolder;
                addCoverSearchFolder(grp, albumFolder);
            }
            addCoverSearchFolder(grp, sourceFolder);
            grp.cueItems.push_back(CueWorkItem{std::move(cueAlbum), sourceFolder, inferredDisc});
        }

        // 3. Group remaining non-CUE audio files (with smart multi-disc subfolder merging)
        for (const QString& audioPath : audioFiles) {
            if (cueConsumedAudioKeys.contains(normalizeLookupKey(audioPath))) {
                continue; // Monolithic audio file already owned by a .cue sheet
            }

            const QString sourceFolder = QDir::cleanPath(QFileInfo(audioPath).absolutePath());
            QString albumFolder = sourceFolder;
            int inferredDisc = 0;
            detectDiscSubfolder(sourceFolder, cleanRoot, albumFolder, inferredDisc);

            AlbumWorkGroup& grp = groups[albumFolder];
            if (grp.albumFolder.isEmpty()) {
                grp.albumFolder = albumFolder;
                addCoverSearchFolder(grp, albumFolder);
            }
            addCoverSearchFolder(grp, sourceFolder);
            grp.normalItems.push_back(NormalFileItem{audioPath, sourceFolder, inferredDisc});
        }

        // 4. Decode metadata & extract covers/palettes off the UI thread (with incremental mtime skip)
        QVector<ScannedAlbumBatch> batches;
        batches.reserve(groups.size());
        int totalTracks = 0;
        int unchangedAlbums = 0;

        for (auto iter = groups.cbegin(); iter != groups.cend(); ++iter) {
            const AlbumWorkGroup& grp = iter.value();

            // Determine which normal files & CUE items actually changed since last scan
            QVector<NormalFileItem> dirtyNormals;
            dirtyNormals.reserve(grp.normalItems.size());
            int skippedInAlbum = 0;

            for (const NormalFileItem& item : grp.normalItems) {
                const std::int64_t mtime = QFileInfo(item.filePath).lastModified().toSecsSinceEpoch();
                const auto found = existingTrackMap.constFind(item.filePath);
                if (found != existingTrackMap.constEnd() &&
                    found.value().first == grp.albumFolder &&
                    mtime > 0 && found.value().second == mtime) {
                    ++skippedInAlbum;
                    ++totalTracks;
                    continue;
                }
                dirtyNormals.push_back(item);
            }

            QVector<CueWorkItem> dirtyCues;
            dirtyCues.reserve(grp.cueItems.size());
            for (const CueWorkItem& cueItem : grp.cueItems) {
                const std::int64_t cueMtime = QFileInfo(cueItem.cueAlbum.cueFilePath).lastModified().toSecsSinceEpoch();
                bool allUnchanged = !cueItem.cueAlbum.tracks.isEmpty();
                for (const CueSheetTrack& tr : cueItem.cueAlbum.tracks) {
                    const std::int64_t audioMtime = QFileInfo(tr.audioFilePath).lastModified().toSecsSinceEpoch();
                    const std::int64_t combinedMtime = std::max(cueMtime, audioMtime);
                    const QString virtualPath = makeCueTrackFilePath(tr.audioFilePath, tr.trackNumber);
                    const auto found = existingTrackMap.constFind(virtualPath);
                    if (found == existingTrackMap.constEnd() ||
                        found.value().first != grp.albumFolder ||
                        combinedMtime <= 0 || found.value().second != combinedMtime) {
                        allUnchanged = false;
                        break;
                    }
                }
                if (allUnchanged) {
                    skippedInAlbum += static_cast<int>(cueItem.cueAlbum.tracks.size());
                    totalTracks += static_cast<int>(cueItem.cueAlbum.tracks.size());
                    continue;
                }
                dirtyCues.push_back(cueItem);
            }

            if (dirtyNormals.isEmpty() && dirtyCues.isEmpty()) {
                if (skippedInAlbum > 0) {
                    ++unchangedAlbums;
                }
                continue;
            }

            ScannedAlbumBatch batch;
            batch.album.folderPath = grp.albumFolder;
            batch.album.sourceType = QStringLiteral("local");

            QByteArray embeddedCover;
            QString embeddedMime;

            // 4a. Process CUE sheets
            for (const CueWorkItem& cueItem : dirtyCues) {
                const CueSheetAlbum& cueAlbum = cueItem.cueAlbum;
                const std::int64_t cueMtime = QFileInfo(cueAlbum.cueFilePath).lastModified().toSecsSinceEpoch();

                if (batch.album.title.isEmpty() && !cueAlbum.title.isEmpty()) {
                    batch.album.title = cueAlbum.title;
                }
                if (batch.album.artist.isEmpty() && !cueAlbum.performer.isEmpty()) {
                    batch.album.artist = cueAlbum.performer;
                }
                if (batch.album.year <= 0 && cueAlbum.year > 0) {
                    batch.album.year = cueAlbum.year;
                }

                // Cache MetadataReader::read() once per referenced audio image file
                QHash<QString, ParsedTrackMetadata> probedAudioCache;
                for (const CueSheetTrack& cueTrack : cueAlbum.tracks) {
                    const QString& realPath = cueTrack.audioFilePath;
                    if (!probedAudioCache.contains(realPath)) {
                        ParsedTrackMetadata audioMeta = MetadataReader::read(realPath);
                        if (embeddedCover.isEmpty() && !audioMeta.embeddedCoverData.isEmpty()) {
                            embeddedCover = audioMeta.embeddedCoverData;
                            embeddedMime = audioMeta.embeddedCoverMime;
                        }
                        if (batch.album.year <= 0 && audioMeta.year > 0) {
                            batch.album.year = audioMeta.year;
                        }
                        probedAudioCache.insert(realPath, std::move(audioMeta));
                    }
                    const ParsedTrackMetadata& audioMeta = probedAudioCache[realPath];
                    const std::int64_t audioMtime = QFileInfo(realPath).lastModified().toSecsSinceEpoch();

                    TrackInfo track;
                    track.discNumber = (cueItem.inferredDisc > 0) ? cueItem.inferredDisc : 1;
                    track.trackNumber = cueTrack.trackNumber;
                    track.title = !cueTrack.title.isEmpty()
                                      ? cueTrack.title
                                      : QStringLiteral("Track %1").arg(cueTrack.trackNumber, 2, 10, QLatin1Char('0'));
                    track.artist = !cueTrack.performer.isEmpty()
                                       ? cueTrack.performer
                                       : (!cueAlbum.performer.isEmpty() ? cueAlbum.performer : audioMeta.artist);
                    track.filePath = makeCueTrackFilePath(realPath, cueTrack.trackNumber);
                    track.cueStartMs = cueTrack.startMs;
                    track.cueEndMs = cueTrack.endMs;
                    track.cueSheetPath = cueAlbum.cueFilePath;
                    track.fileMtime = std::max(cueMtime, audioMtime);
                    if (cueTrack.endMs > cueTrack.startMs) {
                        track.durationMs = cueTrack.endMs - cueTrack.startMs;
                    } else if (audioMeta.durationMs > cueTrack.startMs) {
                        track.durationMs = audioMeta.durationMs - cueTrack.startMs;
                    } else {
                        track.durationMs = 0;
                    }
                    track.sampleRate = audioMeta.sampleRate;
                    track.bitDepth = audioMeta.bitDepth;
                    track.codec = audioMeta.codec;

                    batch.tracks.push_back(std::move(track));
                    ++totalTracks;
                }
            }

            // 4b. Process normal audio files
            int fallbackIndex = 1;
            for (const NormalFileItem& item : dirtyNormals) {
                const ParsedTrackMetadata meta = MetadataReader::read(item.filePath);
                const std::int64_t mtime = QFileInfo(item.filePath).lastModified().toSecsSinceEpoch();

                if (batch.album.title.isEmpty() && !meta.album.isEmpty()) {
                    int dummyDisc = 0;
                    // Avoid letting a "CD1" subfolder fallback name overwrite the true parent album title
                    if (!(item.inferredDisc > 0 && isDiscFolderName(meta.album, dummyDisc))) {
                        batch.album.title = meta.album;
                    }
                }
                if (batch.album.artist.isEmpty()) {
                    const QString candidate = !meta.albumArtist.isEmpty() ? meta.albumArtist : meta.artist;
                    int dummyDisc = 0;
                    if (!candidate.isEmpty() && !(item.inferredDisc > 0 && isDiscFolderName(candidate, dummyDisc))) {
                        batch.album.artist = candidate;
                    }
                }
                if (batch.album.year <= 0 && meta.year > 0) {
                    batch.album.year = meta.year;
                }
                if (embeddedCover.isEmpty() && !meta.embeddedCoverData.isEmpty()) {
                    embeddedCover = meta.embeddedCoverData;
                    embeddedMime = meta.embeddedCoverMime;
                }

                TrackInfo track;
                track.discNumber = (item.inferredDisc > 0)
                                       ? item.inferredDisc
                                       : (meta.discNumber > 0 ? meta.discNumber : 1);
                track.trackNumber = meta.trackNumber > 0 ? meta.trackNumber : fallbackIndex;
                track.title = meta.title;
                track.artist = meta.artist;
                track.filePath = item.filePath;
                track.durationMs = meta.durationMs;
                track.sampleRate = meta.sampleRate;
                track.bitDepth = meta.bitDepth;
                track.codec = meta.codec;
                track.fileMtime = mtime;
                batch.tracks.push_back(std::move(track));

                ++fallbackIndex;
                ++totalTracks;
            }

            // Album title/artist fallbacks anchored to the unified parent album folder
            if (batch.album.title.isEmpty()) {
                batch.album.title = deriveAlbumTitleFromFolder(grp.albumFolder, batch.album.year);
            }
            if (batch.album.artist.isEmpty()) {
                batch.album.artist = deriveArtistFromParentFolder(grp.albumFolder);
            }

            // Search cover art in parent album folder first, then disc subfolders, then embedded art
            QString coverPath;
            for (const QString& folder : grp.coverSearchFolders) {
                coverPath = MetadataReader::findFolderCover(folder);
                if (!coverPath.isEmpty()) {
                    break;
                }
            }
            if (coverPath.isEmpty() && !embeddedCover.isEmpty()) {
                const QString ext = embeddedMime.contains(QStringLiteral("png"), Qt::CaseInsensitive)
                                        ? QStringLiteral("png")
                                        : QStringLiteral("jpg");
                const QString hash = QString::fromLatin1(
                    QCryptographicHash::hash(grp.albumFolder.toUtf8(), QCryptographicHash::Sha1).toHex()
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

        // 5. Commit to SQLite strictly on the database's owning (main) thread.
        QMetaObject::invokeMethod(
            this,
            [this,
             rootFolder,
             batches = std::move(batches),
             staleMonolithicPaths = std::move(staleMonolithicPaths),
             totalTracks,
             unchangedAlbums]() mutable {
                m_db.addLibraryFolder(rootFolder);

                // Clean up legacy single-file monolithic tracks that are now represented by .cue sheets
                for (const QString& stalePath : staleMonolithicPaths) {
                    m_db.deleteTrackByFilePath(stalePath);
                }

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
                emit scanFinished(savedAlbums + unchangedAlbums, totalTracks);
            },
            Qt::QueuedConnection
        );
    });
}

} // namespace core
