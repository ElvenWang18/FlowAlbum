#include "LibraryDatabase.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <algorithm>

namespace core {

namespace {

AlbumInfo readAlbumRow(const QSqlQuery& q) {
    AlbumInfo a;
    a.id = q.value(0).toLongLong();
    a.title = q.value(1).toString();
    a.artist = q.value(2).toString();
    a.year = q.value(3).toInt();
    a.folderPath = q.value(4).toString();
    a.coverPath = q.value(5).toString();
    a.accentColor = q.value(6).toString();
    a.secondaryColor = q.value(7).toString();
    a.highlightColor = q.value(8).toString();
    a.ambientColor = q.value(9).toString();
    a.isFavorite = q.value(10).toInt() != 0;
    a.sourceType = q.value(11).toString();
    a.trackCount = q.value(12).toInt();
    a.totalDurationMs = q.value(13).toLongLong();
    a.addedAt = q.value(14).toLongLong();
    a.userEdited = q.value(15).toInt() != 0;
    a.coverRev = q.value(16).toInt();
    return a;
}

} // namespace

LibraryDatabase::LibraryDatabase(const QString& dbPath)
    : m_dbPath(dbPath)
    , m_connectionName(QStringLiteral("album_player_db_%1").arg(reinterpret_cast<quintptr>(this))) {}

LibraryDatabase::~LibraryDatabase() {
    if (QSqlDatabase::contains(m_connectionName)) {
        {
            QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
            if (db.isOpen()) {
                db.close();
            }
        }
        QSqlDatabase::removeDatabase(m_connectionName);
    }
}

QSqlDatabase LibraryDatabase::database() const {
    return QSqlDatabase::database(m_connectionName);
}

bool LibraryDatabase::ensureColumnExists(QSqlDatabase& db,
                                         const QString& table,
                                         const QString& column,
                                         const QString& columnDef) {
    QSqlQuery info(db);
    if (!info.exec(QStringLiteral("PRAGMA table_info(%1);").arg(table))) {
        return false;
    }
    while (info.next()) {
        if (info.value(1).toString().compare(column, Qt::CaseInsensitive) == 0) {
            return true;
        }
    }
    QSqlQuery alter(db);
    if (alter.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3;").arg(table, column, columnDef))) {
        return true;
    }
    // Gracefully ignore duplicate column name error in concurrent/retry upgrade cases
    const QString err = alter.lastError().text();
    return err.contains(QStringLiteral("duplicate column"), Qt::CaseInsensitive);
}

bool LibraryDatabase::initialize() {
    QMutexLocker locker(&m_mutex);

    const QFileInfo fi(m_dbPath);
    QDir().mkpath(fi.absolutePath());

    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    db.setDatabaseName(m_dbPath);
    if (!db.open()) {
        return false;
    }

    QSqlQuery q(db);
    q.exec(QStringLiteral("PRAGMA foreign_keys = ON;"));
    q.exec(QStringLiteral("PRAGMA journal_mode = WAL;"));

    const bool ok1 = q.exec(QStringLiteral(R"(
        CREATE TABLE IF NOT EXISTS albums (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            title TEXT NOT NULL,
            artist TEXT NOT NULL,
            year INTEGER DEFAULT 0,
            folder_path TEXT NOT NULL UNIQUE,
            cover_path TEXT DEFAULT '',
            accent_color TEXT DEFAULT '#5A8AC6',
            secondary_color TEXT DEFAULT '',
            highlight_color TEXT DEFAULT '',
            ambient_color TEXT DEFAULT '#182230',
            is_favorite INTEGER DEFAULT 0,
            source_type TEXT DEFAULT 'local',
            track_count INTEGER DEFAULT 0,
            total_duration_ms INTEGER DEFAULT 0,
            added_at INTEGER DEFAULT 0,
            user_edited INTEGER DEFAULT 0,
            cover_rev INTEGER DEFAULT 0
        );
    )"));

    const bool ok2 = q.exec(QStringLiteral(R"(
        CREATE TABLE IF NOT EXISTS tracks (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            album_id INTEGER NOT NULL,
            disc_number INTEGER DEFAULT 1,
            track_number INTEGER DEFAULT 0,
            title TEXT NOT NULL,
            artist TEXT NOT NULL,
            file_path TEXT NOT NULL UNIQUE,
            duration_ms INTEGER DEFAULT 0,
            sample_rate INTEGER DEFAULT 0,
            bit_depth INTEGER DEFAULT 0,
            codec TEXT DEFAULT '',
            is_loved INTEGER DEFAULT 0,
            lyric_offset_ms INTEGER DEFAULT 0,
            cue_start_ms INTEGER DEFAULT 0,
            cue_end_ms INTEGER DEFAULT 0,
            cue_sheet_path TEXT DEFAULT '',
            file_mtime INTEGER DEFAULT 0,
            lyric_override_path TEXT DEFAULT '',
            FOREIGN KEY(album_id) REFERENCES albums(id) ON DELETE CASCADE
        );
    )"));

    const bool ok3 = q.exec(QStringLiteral(R"(
        CREATE TABLE IF NOT EXISTS playback_state (
            key TEXT PRIMARY KEY,
            value TEXT NOT NULL
        );
    )"));

    // Backward-compatible V0.1 -> V0.2 -> V1.0 schema migrations
    const bool m1 = ensureColumnExists(db, QStringLiteral("albums"), QStringLiteral("secondary_color"), QStringLiteral("TEXT DEFAULT ''"));
    const bool m2 = ensureColumnExists(db, QStringLiteral("albums"), QStringLiteral("highlight_color"), QStringLiteral("TEXT DEFAULT ''"));
    const bool m3 = ensureColumnExists(db, QStringLiteral("tracks"), QStringLiteral("lyric_offset_ms"), QStringLiteral("INTEGER DEFAULT 0"));
    const bool m4 = ensureColumnExists(db, QStringLiteral("albums"), QStringLiteral("user_edited"), QStringLiteral("INTEGER DEFAULT 0"));
    const bool m5 = ensureColumnExists(db, QStringLiteral("albums"), QStringLiteral("cover_rev"), QStringLiteral("INTEGER DEFAULT 0"));
    const bool m6 = ensureColumnExists(db, QStringLiteral("tracks"), QStringLiteral("cue_start_ms"), QStringLiteral("INTEGER DEFAULT 0"));
    const bool m7 = ensureColumnExists(db, QStringLiteral("tracks"), QStringLiteral("cue_end_ms"), QStringLiteral("INTEGER DEFAULT 0"));
    const bool m8 = ensureColumnExists(db, QStringLiteral("tracks"), QStringLiteral("cue_sheet_path"), QStringLiteral("TEXT DEFAULT ''"));
    const bool m9 = ensureColumnExists(db, QStringLiteral("tracks"), QStringLiteral("file_mtime"), QStringLiteral("INTEGER DEFAULT 0"));
    const bool m10 = ensureColumnExists(db, QStringLiteral("tracks"), QStringLiteral("lyric_override_path"), QStringLiteral("TEXT DEFAULT ''"));

    q.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS idx_tracks_album ON tracks(album_id, disc_number, track_number);"));
    return ok1 && ok2 && ok3 && m1 && m2 && m3 && m4 && m5 && m6 && m7 && m8 && m9 && m10;
}

std::int64_t LibraryDatabase::upsertAlbum(const AlbumInfo& album) {
    QMutexLocker locker(&m_mutex);
    QSqlQuery q(database());

    q.prepare(QStringLiteral("SELECT id, user_edited FROM albums WHERE folder_path = :folder"));
    q.bindValue(QStringLiteral(":folder"), album.folderPath);
    if (q.exec() && q.next()) {
        const std::int64_t existingId = q.value(0).toLongLong();
        const bool existingUserEdited = q.value(1).toInt() != 0;

        // Preserve user-edited metadata, cover, cover_rev, and palette during normal scans
        if (existingUserEdited) {
            return existingId;
        }

        QSqlQuery upd(database());
        upd.prepare(QStringLiteral(R"(
            UPDATE albums
               SET title = :title,
                   artist = :artist,
                   year = CASE WHEN :year > 0 THEN :year ELSE year END,
                   cover_path = CASE WHEN :cover != '' THEN :cover ELSE cover_path END,
                   accent_color = CASE WHEN :accent != '' THEN :accent ELSE accent_color END,
                   secondary_color = CASE WHEN :secondary != '' THEN :secondary ELSE secondary_color END,
                   highlight_color = CASE WHEN :highlight != '' THEN :highlight ELSE highlight_color END,
                   ambient_color = CASE WHEN :ambient != '' THEN :ambient ELSE ambient_color END
             WHERE id = :id
        )"));
        upd.bindValue(QStringLiteral(":title"), album.title);
        upd.bindValue(QStringLiteral(":artist"), album.artist);
        upd.bindValue(QStringLiteral(":year"), album.year);
        upd.bindValue(QStringLiteral(":cover"), album.coverPath);
        upd.bindValue(QStringLiteral(":accent"), album.accentColor);
        upd.bindValue(QStringLiteral(":secondary"), album.secondaryColor);
        upd.bindValue(QStringLiteral(":highlight"), album.highlightColor);
        upd.bindValue(QStringLiteral(":ambient"), album.ambientColor);
        upd.bindValue(QStringLiteral(":id"), static_cast<qint64>(existingId));
        upd.exec();
        return existingId;
    }

    QSqlQuery ins(database());
    ins.prepare(QStringLiteral(R"(
        INSERT INTO albums (
            title, artist, year, folder_path, cover_path,
            accent_color, secondary_color, highlight_color, ambient_color,
            is_favorite, source_type, added_at, user_edited, cover_rev
        )
        VALUES (
            :title, :artist, :year, :folder, :cover,
            :accent, :secondary, :highlight, :ambient,
            :fav, :src, :added, :edited, :rev
        )
    )"));
    ins.bindValue(QStringLiteral(":title"), album.title);
    ins.bindValue(QStringLiteral(":artist"), album.artist);
    ins.bindValue(QStringLiteral(":year"), album.year);
    ins.bindValue(QStringLiteral(":folder"), album.folderPath);
    ins.bindValue(QStringLiteral(":cover"), album.coverPath);
    ins.bindValue(QStringLiteral(":accent"), album.accentColor);
    ins.bindValue(QStringLiteral(":secondary"), album.secondaryColor);
    ins.bindValue(QStringLiteral(":highlight"), album.highlightColor);
    ins.bindValue(QStringLiteral(":ambient"), album.ambientColor);
    ins.bindValue(QStringLiteral(":fav"), album.isFavorite ? 1 : 0);
    ins.bindValue(QStringLiteral(":src"), album.sourceType);
    ins.bindValue(QStringLiteral(":added"), static_cast<qint64>(QDateTime::currentSecsSinceEpoch()));
    ins.bindValue(QStringLiteral(":edited"), album.userEdited ? 1 : 0);
    ins.bindValue(QStringLiteral(":rev"), album.coverRev);
    if (!ins.exec()) {
        return 0;
    }
    return ins.lastInsertId().toLongLong();
}

bool LibraryDatabase::upsertTrack(const TrackInfo& track) {
    QMutexLocker locker(&m_mutex);
    QSqlQuery q(database());
    q.prepare(QStringLiteral(R"(
        INSERT INTO tracks (
            album_id, disc_number, track_number, title, artist, file_path,
            duration_ms, sample_rate, bit_depth, codec,
            cue_start_ms, cue_end_ms, cue_sheet_path, file_mtime, lyric_override_path
        )
        VALUES (
            :album_id, :disc, :num, :title, :artist, :path,
            :dur, :sr, :bd, :codec,
            :cue_start, :cue_end, :cue_sheet, :mtime, :lyric_override
        )
        ON CONFLICT(file_path) DO UPDATE SET
            album_id = excluded.album_id,
            disc_number = excluded.disc_number,
            track_number = excluded.track_number,
            title = excluded.title,
            artist = excluded.artist,
            duration_ms = excluded.duration_ms,
            sample_rate = excluded.sample_rate,
            bit_depth = excluded.bit_depth,
            codec = excluded.codec,
            cue_start_ms = excluded.cue_start_ms,
            cue_end_ms = excluded.cue_end_ms,
            cue_sheet_path = excluded.cue_sheet_path,
            file_mtime = excluded.file_mtime,
            lyric_override_path = CASE
                WHEN excluded.lyric_override_path != '' THEN excluded.lyric_override_path
                ELSE tracks.lyric_override_path
            END
    )"));
    q.bindValue(QStringLiteral(":album_id"), static_cast<qint64>(track.albumId));
    q.bindValue(QStringLiteral(":disc"), track.discNumber);
    q.bindValue(QStringLiteral(":num"), track.trackNumber);
    q.bindValue(QStringLiteral(":title"), track.title);
    q.bindValue(QStringLiteral(":artist"), track.artist);
    q.bindValue(QStringLiteral(":path"), track.filePath);
    q.bindValue(QStringLiteral(":dur"), static_cast<qint64>(track.durationMs));
    q.bindValue(QStringLiteral(":sr"), track.sampleRate);
    q.bindValue(QStringLiteral(":bd"), track.bitDepth);
    q.bindValue(QStringLiteral(":codec"), track.codec);
    q.bindValue(QStringLiteral(":cue_start"), static_cast<qint64>(track.cueStartMs));
    q.bindValue(QStringLiteral(":cue_end"), static_cast<qint64>(track.cueEndMs));
    q.bindValue(QStringLiteral(":cue_sheet"), track.cueSheetPath);
    q.bindValue(QStringLiteral(":mtime"), static_cast<qint64>(track.fileMtime));
    q.bindValue(QStringLiteral(":lyric_override"), track.lyricOverridePath);
    return q.exec();
}

bool LibraryDatabase::deleteTrackByFilePath(const QString& filePath) {
    QMutexLocker locker(&m_mutex);
    QSqlQuery q(database());
    q.prepare(QStringLiteral("DELETE FROM tracks WHERE file_path = :path"));
    q.bindValue(QStringLiteral(":path"), filePath);
    return q.exec();
}

void LibraryDatabase::refreshAlbumStats(std::int64_t albumId) {
    QMutexLocker locker(&m_mutex);
    QSqlQuery q(database());
    q.prepare(QStringLiteral(R"(
        UPDATE albums
           SET track_count = (SELECT COUNT(*) FROM tracks WHERE album_id = :id),
               total_duration_ms = COALESCE((SELECT SUM(duration_ms) FROM tracks WHERE album_id = :id), 0)
         WHERE id = :id
    )"));
    q.bindValue(QStringLiteral(":id"), static_cast<qint64>(albumId));
    q.exec();
}

QVector<AlbumInfo> LibraryDatabase::loadAllAlbums() const {
    QMutexLocker locker(&m_mutex);
    QVector<AlbumInfo> result;
    QSqlQuery q(database());
    if (!q.exec(QStringLiteral(R"(
        SELECT id, title, artist, year, folder_path, cover_path,
               accent_color, secondary_color, highlight_color, ambient_color,
               is_favorite, source_type, track_count, total_duration_ms, added_at,
               user_edited, cover_rev
          FROM albums
         WHERE track_count > 0
         ORDER BY is_favorite DESC, year DESC, title COLLATE NOCASE ASC
    )"))) {
        return result;
    }

    while (q.next()) {
        result.push_back(readAlbumRow(q));
    }
    return result;
}

QVector<AlbumInfo> LibraryDatabase::loadAlbumsNeedingEnrichment() const {
    QMutexLocker locker(&m_mutex);
    QVector<AlbumInfo> result;
    QSqlQuery q(database());
    if (!q.exec(QStringLiteral(R"(
        SELECT id, title, artist, year, folder_path, cover_path,
               accent_color, secondary_color, highlight_color, ambient_color,
               is_favorite, source_type, track_count, total_duration_ms, added_at,
               user_edited, cover_rev
          FROM albums
         WHERE track_count > 0
           AND (
                cover_path = ''
             OR year <= 0
             OR artist = ''
             OR artist = '未知歌手'
             OR LOWER(artist) = 'unknown artist'
             OR LOWER(artist) = 'unknown'
             OR title = ''
             OR title = '未命名专辑'
             OR LOWER(title) = 'unknown album'
           )
         ORDER BY added_at DESC, id ASC
    )"))) {
        return result;
    }

    while (q.next()) {
        result.push_back(readAlbumRow(q));
    }
    return result;
}

AlbumInfo LibraryDatabase::loadAlbumById(std::int64_t albumId) const {
    QMutexLocker locker(&m_mutex);
    AlbumInfo a;
    QSqlQuery q(database());
    q.prepare(QStringLiteral(R"(
        SELECT id, title, artist, year, folder_path, cover_path,
               accent_color, secondary_color, highlight_color, ambient_color,
               is_favorite, source_type, track_count, total_duration_ms, added_at,
               user_edited, cover_rev
          FROM albums
         WHERE id = :id
    )"));
    q.bindValue(QStringLiteral(":id"), static_cast<qint64>(albumId));
    if (q.exec() && q.next()) {
        a = readAlbumRow(q);
    }
    return a;
}

QVector<TrackInfo> LibraryDatabase::loadTracksForAlbum(std::int64_t albumId) const {
    QMutexLocker locker(&m_mutex);
    QVector<TrackInfo> result;
    QSqlQuery q(database());
    q.prepare(QStringLiteral(R"(
        SELECT id, album_id, disc_number, track_number, title, artist, file_path,
               duration_ms, sample_rate, bit_depth, codec, is_loved, lyric_offset_ms,
               cue_start_ms, cue_end_ms, cue_sheet_path, file_mtime, lyric_override_path
          FROM tracks
         WHERE album_id = :id
         ORDER BY disc_number ASC, track_number ASC, cue_start_ms ASC, file_path COLLATE NOCASE ASC
    )"));
    q.bindValue(QStringLiteral(":id"), static_cast<qint64>(albumId));
    if (!q.exec()) {
        return result;
    }

    while (q.next()) {
        TrackInfo t;
        t.id = q.value(0).toLongLong();
        t.albumId = q.value(1).toLongLong();
        t.discNumber = q.value(2).toInt();
        t.trackNumber = q.value(3).toInt();
        t.title = q.value(4).toString();
        t.artist = q.value(5).toString();
        t.filePath = q.value(6).toString();
        t.durationMs = q.value(7).toLongLong();
        t.sampleRate = q.value(8).toInt();
        t.bitDepth = q.value(9).toInt();
        t.codec = q.value(10).toString();
        t.isLoved = q.value(11).toInt() != 0;
        t.lyricOffsetMs = q.value(12).toInt();
        t.cueStartMs = q.value(13).toLongLong();
        t.cueEndMs = q.value(14).toLongLong();
        t.cueSheetPath = q.value(15).toString();
        t.fileMtime = q.value(16).toLongLong();
        t.lyricOverridePath = q.value(17).toString();
        result.push_back(std::move(t));
    }
    return result;
}

QHash<QString, std::pair<QString, std::int64_t>> LibraryDatabase::loadTrackFolderMtimeMap() const {
    QMutexLocker locker(&m_mutex);
    QHash<QString, std::pair<QString, std::int64_t>> map;
    QSqlQuery q(database());
    if (!q.exec(QStringLiteral(R"(
        SELECT t.file_path, a.folder_path, t.file_mtime
          FROM tracks t
          JOIN albums a ON a.id = t.album_id
    )"))) {
        return map;
    }
    while (q.next()) {
        map.insert(q.value(0).toString(), {q.value(1).toString(), q.value(2).toLongLong()});
    }
    return map;
}

bool LibraryDatabase::setAlbumFavorite(std::int64_t albumId, bool isFavorite) {
    QMutexLocker locker(&m_mutex);
    QSqlQuery q(database());
    q.prepare(QStringLiteral("UPDATE albums SET is_favorite = :fav WHERE id = :id"));
    q.bindValue(QStringLiteral(":fav"), isFavorite ? 1 : 0);
    q.bindValue(QStringLiteral(":id"), static_cast<qint64>(albumId));
    return q.exec();
}

bool LibraryDatabase::setTrackLoved(std::int64_t trackId, bool isLoved) {
    QMutexLocker locker(&m_mutex);
    QSqlQuery q(database());
    q.prepare(QStringLiteral("UPDATE tracks SET is_loved = :loved WHERE id = :id"));
    q.bindValue(QStringLiteral(":loved"), isLoved ? 1 : 0);
    q.bindValue(QStringLiteral(":id"), static_cast<qint64>(trackId));
    return q.exec();
}

bool LibraryDatabase::updateAlbumPalette(std::int64_t albumId, const AlbumPalette& palette) {
    QMutexLocker locker(&m_mutex);
    QSqlQuery q(database());
    q.prepare(QStringLiteral(R"(
        UPDATE albums
           SET accent_color = :accent,
               secondary_color = :secondary,
               highlight_color = :highlight,
               ambient_color = :ambient
         WHERE id = :id
    )"));
    q.bindValue(QStringLiteral(":accent"), palette.accentHex);
    q.bindValue(QStringLiteral(":secondary"), palette.secondaryHex);
    q.bindValue(QStringLiteral(":highlight"), palette.highlightHex);
    q.bindValue(QStringLiteral(":ambient"), palette.ambientHex);
    q.bindValue(QStringLiteral(":id"), static_cast<qint64>(albumId));
    return q.exec();
}

bool LibraryDatabase::updateAlbumMetadata(std::int64_t albumId,
                                          const QString& title,
                                          const QString& artist,
                                          int year,
                                          const QString& coverPath,
                                          const AlbumPalette& pal,
                                          bool markUserEdited) {
    QMutexLocker locker(&m_mutex);
    QSqlQuery q(database());
    q.prepare(QStringLiteral(R"(
        UPDATE albums
           SET title = CASE WHEN :title != '' THEN :title ELSE title END,
               artist = CASE WHEN :artist != '' THEN :artist ELSE artist END,
               year = :year,
               cover_path = CASE WHEN :cover != '' THEN :cover ELSE cover_path END,
               accent_color = CASE WHEN :accent != '' THEN :accent ELSE accent_color END,
               secondary_color = CASE WHEN :secondary != '' THEN :secondary ELSE secondary_color END,
               highlight_color = CASE WHEN :highlight != '' THEN :highlight ELSE highlight_color END,
               ambient_color = CASE WHEN :ambient != '' THEN :ambient ELSE ambient_color END,
               cover_rev = cover_rev + 1,
               user_edited = CASE WHEN :mark_edited != 0 THEN 1 ELSE user_edited END
         WHERE id = :id
    )"));
    q.bindValue(QStringLiteral(":title"), title);
    q.bindValue(QStringLiteral(":artist"), artist);
    q.bindValue(QStringLiteral(":year"), year);
    q.bindValue(QStringLiteral(":cover"), coverPath);
    q.bindValue(QStringLiteral(":accent"), pal.accentHex);
    q.bindValue(QStringLiteral(":secondary"), pal.secondaryHex);
    q.bindValue(QStringLiteral(":highlight"), pal.highlightHex);
    q.bindValue(QStringLiteral(":ambient"), pal.ambientHex);
    q.bindValue(QStringLiteral(":mark_edited"), markUserEdited ? 1 : 0);
    q.bindValue(QStringLiteral(":id"), static_cast<qint64>(albumId));
    return q.exec();
}

bool LibraryDatabase::updateTrackMetadata(std::int64_t trackId,
                                          const QString& title,
                                          const QString& artist,
                                          int discNumber,
                                          int trackNumber) {
    QMutexLocker locker(&m_mutex);
    QSqlQuery q(database());
    q.prepare(QStringLiteral(R"(
        UPDATE tracks
           SET title = :title,
               artist = :artist,
               disc_number = :disc,
               track_number = :num
         WHERE id = :id
    )"));
    q.bindValue(QStringLiteral(":title"), title);
    q.bindValue(QStringLiteral(":artist"), artist);
    q.bindValue(QStringLiteral(":disc"), std::max(1, discNumber));
    q.bindValue(QStringLiteral(":num"), std::max(0, trackNumber));
    q.bindValue(QStringLiteral(":id"), static_cast<qint64>(trackId));
    return q.exec();
}

bool LibraryDatabase::setTrackLyricOffset(std::int64_t trackId, int offsetMs) {
    QMutexLocker locker(&m_mutex);
    QSqlQuery q(database());
    q.prepare(QStringLiteral("UPDATE tracks SET lyric_offset_ms = :offset WHERE id = :id"));
    q.bindValue(QStringLiteral(":offset"), offsetMs);
    q.bindValue(QStringLiteral(":id"), static_cast<qint64>(trackId));
    return q.exec();
}

bool LibraryDatabase::setTrackLyricOverride(std::int64_t trackId, const QString& lyricPath) {
    QMutexLocker locker(&m_mutex);
    QSqlQuery q(database());
    q.prepare(QStringLiteral("UPDATE tracks SET lyric_override_path = :path WHERE id = :id"));
    q.bindValue(QStringLiteral(":path"), lyricPath);
    q.bindValue(QStringLiteral(":id"), static_cast<qint64>(trackId));
    return q.exec();
}

QStringList LibraryDatabase::loadLibraryFolders() const {
    QMutexLocker locker(&m_mutex);
    QStringList folders;
    QSqlQuery q(database());
    q.prepare(QStringLiteral("SELECT value FROM playback_state WHERE key = 'library_folders'"));
    if (q.exec() && q.next()) {
        const auto doc = QJsonDocument::fromJson(q.value(0).toString().toUtf8());
        if (doc.isArray()) {
            for (const auto& v : doc.array()) {
                const QString path = v.toString();
                if (!path.isEmpty() && !folders.contains(path)) {
                    folders.push_back(path);
                }
            }
        }
    }
    return folders;
}

bool LibraryDatabase::addLibraryFolder(const QString& folderPath) {
    QStringList folders = loadLibraryFolders();
    const QString cleaned = QDir::cleanPath(folderPath);
    if (!folders.contains(cleaned)) {
        folders.push_back(cleaned);
    }

    QJsonArray arr;
    for (const QString& f : folders) {
        arr.append(f);
    }

    QMutexLocker locker(&m_mutex);
    QSqlQuery q(database());
    q.prepare(QStringLiteral(R"(
        INSERT INTO playback_state (key, value) VALUES ('library_folders', :val)
        ON CONFLICT(key) DO UPDATE SET value = excluded.value
    )"));
    q.bindValue(QStringLiteral(":val"), QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
    return q.exec();
}

PlaybackSnapshot LibraryDatabase::loadPlaybackSnapshot() const {
    QMutexLocker locker(&m_mutex);
    PlaybackSnapshot snap;
    QSqlQuery q(database());
    q.prepare(QStringLiteral("SELECT value FROM playback_state WHERE key = 'last_session'"));
    if (q.exec() && q.next()) {
        const auto doc = QJsonDocument::fromJson(q.value(0).toString().toUtf8());
        if (doc.isObject()) {
            const auto obj = doc.object();
            snap.albumId = static_cast<std::int64_t>(obj.value(QStringLiteral("albumId")).toDouble(0));
            snap.trackId = static_cast<std::int64_t>(obj.value(QStringLiteral("trackId")).toDouble(0));
            snap.positionMs = static_cast<std::int64_t>(obj.value(QStringLiteral("positionMs")).toDouble(0));
            snap.volume = obj.value(QStringLiteral("volume")).toDouble(0.85);
        }
    }
    return snap;
}

bool LibraryDatabase::savePlaybackSnapshot(const PlaybackSnapshot& snapshot) {
    QJsonObject obj;
    obj.insert(QStringLiteral("albumId"), static_cast<double>(snapshot.albumId));
    obj.insert(QStringLiteral("trackId"), static_cast<double>(snapshot.trackId));
    obj.insert(QStringLiteral("positionMs"), static_cast<double>(snapshot.positionMs));
    obj.insert(QStringLiteral("volume"), snapshot.volume);

    QMutexLocker locker(&m_mutex);
    QSqlQuery q(database());
    q.prepare(QStringLiteral(R"(
        INSERT INTO playback_state (key, value) VALUES ('last_session', :val)
        ON CONFLICT(key) DO UPDATE SET value = excluded.value
    )"));
    q.bindValue(QStringLiteral(":val"), QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)));
    return q.exec();
}

UiPreferences LibraryDatabase::loadUiPreferences() const {
    QMutexLocker locker(&m_mutex);
    UiPreferences prefs;
    QSqlQuery q(database());
    q.prepare(QStringLiteral("SELECT value FROM playback_state WHERE key = 'ui_preferences'"));
    if (q.exec() && q.next()) {
        const auto doc = QJsonDocument::fromJson(q.value(0).toString().toUtf8());
        if (doc.isObject()) {
            const auto obj = doc.object();
            prefs.desktopLyricEnabled = obj.value(QStringLiteral("desktopLyricEnabled")).toBool(false);
            prefs.desktopLyricLocked = obj.value(QStringLiteral("desktopLyricLocked")).toBool(false);
            prefs.desktopLyricX = obj.value(QStringLiteral("desktopLyricX")).toInt(-1);
            prefs.desktopLyricY = obj.value(QStringLiteral("desktopLyricY")).toInt(-1);
            prefs.desktopLyricWidth = std::clamp(obj.value(QStringLiteral("desktopLyricWidth")).toInt(760), 360, 1600);
            prefs.desktopLyricFontSize = std::clamp(obj.value(QStringLiteral("desktopLyricFontSize")).toInt(26), 16, 48);
            prefs.showTranslation = obj.value(QStringLiteral("showTranslation")).toBool(true);
            prefs.showRomaji = obj.value(QStringLiteral("showRomaji")).toBool(true);
            const QString mode = obj.value(QStringLiteral("albumViewMode")).toString(QStringLiteral("shelf"));
            prefs.albumViewMode = (mode == QStringLiteral("grid")) ? QStringLiteral("grid") : QStringLiteral("shelf");
            const QString layout = obj.value(QStringLiteral("detailTrackLayout")).toString(QStringLiteral("arc"));
            prefs.detailTrackLayout = (layout == QStringLiteral("flat")) ? QStringLiteral("flat") : QStringLiteral("arc");
            const QString theme = obj.value(QStringLiteral("themeId")).toString(QStringLiteral("classic"));
            if (theme == QStringLiteral("christmas") || theme == QStringLiteral("halloween") ||
                theme == QStringLiteral("sakura") || theme == QStringLiteral("ocean")) {
                prefs.themeId = theme;
            } else {
                prefs.themeId = QStringLiteral("classic");
            }
            prefs.lyricBlurEnabled = obj.value(QStringLiteral("lyricBlurEnabled")).toBool(true);
            prefs.writeTagsToFiles = obj.value(QStringLiteral("writeTagsToFiles")).toBool(true);
            const QString zhMode = obj.value(QStringLiteral("lyricChineseMode")).toString(QStringLiteral("original"));
            if (zhMode == QStringLiteral("simplified") || zhMode == QStringLiteral("traditional")) {
                prefs.lyricChineseMode = zhMode;
            } else {
                prefs.lyricChineseMode = QStringLiteral("original");
            }
        }
    }
    return prefs;
}

bool LibraryDatabase::saveUiPreferences(const UiPreferences& prefs) {
    QJsonObject obj;
    obj.insert(QStringLiteral("desktopLyricEnabled"), prefs.desktopLyricEnabled);
    obj.insert(QStringLiteral("desktopLyricLocked"), prefs.desktopLyricLocked);
    obj.insert(QStringLiteral("desktopLyricX"), prefs.desktopLyricX);
    obj.insert(QStringLiteral("desktopLyricY"), prefs.desktopLyricY);
    obj.insert(QStringLiteral("desktopLyricWidth"), prefs.desktopLyricWidth);
    obj.insert(QStringLiteral("desktopLyricFontSize"), prefs.desktopLyricFontSize);
    obj.insert(QStringLiteral("showTranslation"), prefs.showTranslation);
    obj.insert(QStringLiteral("showRomaji"), prefs.showRomaji);
    obj.insert(QStringLiteral("albumViewMode"), prefs.albumViewMode);
    obj.insert(QStringLiteral("detailTrackLayout"), prefs.detailTrackLayout);
    obj.insert(QStringLiteral("themeId"), prefs.themeId);
    obj.insert(QStringLiteral("lyricBlurEnabled"), prefs.lyricBlurEnabled);
    obj.insert(QStringLiteral("writeTagsToFiles"), prefs.writeTagsToFiles);
    obj.insert(QStringLiteral("lyricChineseMode"), prefs.lyricChineseMode);

    QMutexLocker locker(&m_mutex);
    QSqlQuery q(database());
    q.prepare(QStringLiteral(R"(
        INSERT INTO playback_state (key, value) VALUES ('ui_preferences', :val)
        ON CONFLICT(key) DO UPDATE SET value = excluded.value
    )"));
    q.bindValue(QStringLiteral(":val"), QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)));
    return q.exec();
}

QString LibraryDatabase::loadRawState(const QString& key) const {
    QMutexLocker locker(&m_mutex);
    QSqlQuery q(database());
    q.prepare(QStringLiteral("SELECT value FROM playback_state WHERE key = :key"));
    q.bindValue(QStringLiteral(":key"), key);
    if (q.exec() && q.next()) {
        return q.value(0).toString();
    }
    return {};
}

bool LibraryDatabase::saveRawState(const QString& key, const QString& value) {
    QMutexLocker locker(&m_mutex);
    QSqlQuery q(database());
    q.prepare(QStringLiteral(R"(
        INSERT INTO playback_state (key, value) VALUES (:key, :val)
        ON CONFLICT(key) DO UPDATE SET value = excluded.value
    )"));
    q.bindValue(QStringLiteral(":key"), key);
    q.bindValue(QStringLiteral(":val"), value);
    return q.exec();
}

} // namespace core
