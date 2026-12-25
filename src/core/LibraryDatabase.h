#pragma once

#include "Types.h"

#include <QHash>
#include <QMutex>
#include <QSqlDatabase>
#include <QStringList>
#include <QVector>
#include <utility>

namespace core {

class LibraryDatabase {
public:
    explicit LibraryDatabase(const QString& dbPath);
    ~LibraryDatabase();

    bool initialize();

    std::int64_t upsertAlbum(const AlbumInfo& album);
    bool upsertTrack(const TrackInfo& track);
    bool deleteTrackByFilePath(const QString& filePath);
    void refreshAlbumStats(std::int64_t albumId);

    QVector<AlbumInfo> loadAllAlbums() const;
    QVector<AlbumInfo> loadAlbumsNeedingEnrichment() const;
    QVector<TrackInfo> loadTracksForAlbum(std::int64_t albumId) const;
    AlbumInfo loadAlbumById(std::int64_t albumId) const;
    QHash<QString, std::pair<QString, std::int64_t>> loadTrackFolderMtimeMap() const;

    bool setAlbumFavorite(std::int64_t albumId, bool isFavorite);
    bool setTrackLoved(std::int64_t trackId, bool isLoved);
    bool updateAlbumPalette(std::int64_t albumId, const AlbumPalette& palette);
    bool updateAlbumMetadata(std::int64_t albumId,
                             const QString& title,
                             const QString& artist,
                             int year,
                             const QString& coverPath,
                             const AlbumPalette& pal,
                             bool markUserEdited = true);
    bool updateTrackMetadata(std::int64_t trackId,
                             const QString& title,
                             const QString& artist,
                             int discNumber,
                             int trackNumber);
    bool setTrackLyricOffset(std::int64_t trackId, int offsetMs);
    bool setTrackLyricOverride(std::int64_t trackId, const QString& lyricPath);

    QStringList loadLibraryFolders() const;
    bool addLibraryFolder(const QString& folderPath);

    PlaybackSnapshot loadPlaybackSnapshot() const;
    bool savePlaybackSnapshot(const PlaybackSnapshot& snapshot);

    UiPreferences loadUiPreferences() const;
    bool saveUiPreferences(const UiPreferences& prefs);

    QString loadRawState(const QString& key) const;
    bool saveRawState(const QString& key, const QString& value);

private:
    bool ensureColumnExists(QSqlDatabase& db,
                            const QString& table,
                            const QString& column,
                            const QString& columnDef);
    QSqlDatabase database() const;

    QString m_dbPath;
    QString m_connectionName;
    mutable QMutex m_mutex;
};

} // namespace core
