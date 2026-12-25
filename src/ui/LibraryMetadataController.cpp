#include "LibraryMetadataController.h"

#include "core/ColorExtractor.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QMetaObject>
#include <QPointer>
#include <QUrl>
#include <QVariantMap>
#include <QtConcurrent>

#include <algorithm>
#include <utility>

namespace ui {

namespace {

QString formatDurationText(std::int64_t ms) {
    if (ms <= 0) return QStringLiteral("00:00");
    const std::int64_t totalSec = ms / 1000;
    const std::int64_t mins = totalSec / 60;
    const std::int64_t secs = totalSec % 60;
    return QStringLiteral("%1:%2")
        .arg(mins, 2, 10, QLatin1Char('0'))
        .arg(secs, 2, 10, QLatin1Char('0'));
}

bool isPlaceholderArtist(const QString& artist) {
    const QString t = artist.trimmed();
    return t.isEmpty() ||
           t == QStringLiteral("未知歌手") ||
           t == QStringLiteral("未知艺术家") ||
           t.compare(QStringLiteral("Unknown Artist"), Qt::CaseInsensitive) == 0 ||
           t.compare(QStringLiteral("Various Artists"), Qt::CaseInsensitive) == 0;
}

bool isPlaceholderTitle(const QString& title) {
    const QString t = title.trimmed();
    return t.isEmpty() ||
           t == QStringLiteral("未命名专辑") ||
           t == QStringLiteral("未知专辑") ||
           t.compare(QStringLiteral("Unknown Album"), Qt::CaseInsensitive) == 0;
}

QString toLocalCoverUrlWithRev(const QString& localPath, int rev) {
    if (localPath.isEmpty() || !QFileInfo::exists(localPath)) {
        return {};
    }
    const QString base = QUrl::fromLocalFile(localPath).toString();
    return (rev > 0) ? QStringLiteral("%1?rev=%2").arg(base).arg(rev) : base;
}

QString resolveLocalFileFromUrlOrPath(const QString& input) {
    const QString trimmed = input.trimmed();
    if (trimmed.isEmpty()) return {};
    if (trimmed.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive)) {
        QUrl u(trimmed);
        u.setQuery(QString());
        return u.toLocalFile();
    }
    if (trimmed.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive) ||
        trimmed.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive)) {
        return {};
    }
    // Strip optional "?rev=..." suffix if passed back from QML
    const qsizetype qIdx = trimmed.indexOf(QLatin1Char('?'));
    return (qIdx >= 0) ? trimmed.left(qIdx) : trimmed;
}

bool isRemoteHttpUrl(const QString& input) {
    const QString trimmed = input.trimmed();
    return trimmed.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive) ||
           trimmed.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive);
}

QByteArray readFileBytes(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
}

QString mimeForImagePath(const QString& path) {
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == QStringLiteral("png")) return QStringLiteral("image/png");
    if (ext == QStringLiteral("webp")) return QStringLiteral("image/webp");
    return QStringLiteral("image/jpeg");
}

QVariantList buildEditableTracksList(const QVector<core::TrackInfo>& tracks) {
    QVariantList list;
    list.reserve(tracks.size());
    for (const auto& t : tracks) {
        QVariantMap m;
        m.insert(QStringLiteral("trackId"), static_cast<qint64>(t.id));
        m.insert(QStringLiteral("discNumber"), std::max(1, t.discNumber));
        m.insert(QStringLiteral("trackNumber"), t.trackNumber);
        m.insert(QStringLiteral("title"), t.title);
        m.insert(QStringLiteral("artist"), t.artist);
        m.insert(QStringLiteral("durationText"), formatDurationText(t.durationMs));
        m.insert(QStringLiteral("isCueTrack"), t.filePath.contains(QStringLiteral("|cue:"), Qt::CaseInsensitive));
        list.push_back(std::move(m));
    }
    return list;
}

} // namespace

LibraryMetadataController::LibraryMetadataController(QObject* parent)
    : QObject(parent)
    , m_editorService({}, this)
    , m_batchService({}, this) {
    setupConnections();
}

LibraryMetadataController::LibraryMetadataController(core::LibraryDatabase* db,
                                                     const QString& coversDir,
                                                     QObject* parent)
    : QObject(parent)
    , m_editorService(coversDir, this)
    , m_batchService(coversDir, this) {
    setupConnections();
    initialize(db, coversDir);
}

LibraryMetadataController::~LibraryMetadataController() {
    cancelBatchScrape();
    m_editorService.cancelAll();
}

void LibraryMetadataController::initialize(core::LibraryDatabase* db, const QString& coversDir) {
    m_db = db;
    m_coversDir = coversDir;
    if (!m_coversDir.isEmpty()) {
        QDir().mkpath(m_coversDir);
    }
    m_editorService.setCoversDir(m_coversDir);
    m_batchService.setCoversDir(m_coversDir);
}

void LibraryMetadataController::setupConnections() {
    m_batchThrottleTimer.setSingleShot(true);
    connect(&m_batchThrottleTimer, &QTimer::timeout, this, &LibraryMetadataController::scrapeNextBatchItem);

    // Single-album editor online metadata service connections
    connect(&m_editorService, &core::OnlineMetadataService::albumSearchUpdated,
            this, [this](const QVector<core::OnlineAlbumHit>& hits, bool finished, const QString& status) {
        m_searchHits = hits;
        m_isSearching = !finished;
        m_searchStatusText = status;
        emit searchStateChanged();
    });

    connect(&m_editorService, &core::OnlineMetadataService::albumDetailReady,
            this, [this](const core::OnlineAlbumDetail& detail) {
        m_isSearching = false;
        m_searchStatusText = QStringLiteral("已匹配 %1：《%2》").arg(detail.sourceName, detail.title);

        if (!detail.title.isEmpty()) m_albumTitle = detail.title;
        if (!detail.artist.isEmpty()) m_albumArtist = detail.artist;
        if (detail.year > 0) m_albumYear = detail.year;

        // Map online tracks onto local editable tracks by (discNumber, trackNumber) first,
        // falling back to positional index so trackIds and local file paths remain intact.
        QHash<qint64, const core::OnlineTrackItem*> keyMap;
        for (const auto& ot : detail.allTracks) {
            const qint64 key = (static_cast<qint64>(std::max(1, ot.discNumber)) << 16) |
                               static_cast<qint64>(std::max(0, ot.trackNumber));
            keyMap.insert(key, &ot);
        }

        for (int i = 0; i < m_editableTracks.size(); ++i) {
            QVariantMap row = m_editableTracks[i].toMap();
            const int dn = std::max(1, row.value(QStringLiteral("discNumber"), 1).toInt());
            const int tn = row.value(QStringLiteral("trackNumber"), i + 1).toInt();
            const qint64 key = (static_cast<qint64>(dn) << 16) | static_cast<qint64>(std::max(0, tn));

            const core::OnlineTrackItem* matched = keyMap.value(key, nullptr);
            if (!matched && i < detail.allTracks.size()) {
                matched = &detail.allTracks[i];
            }
            if (matched) {
                if (!matched->title.isEmpty()) {
                    row.insert(QStringLiteral("title"), matched->title);
                }
                if (!matched->artist.isEmpty()) {
                    row.insert(QStringLiteral("artist"), matched->artist);
                }
            }
            m_editableTracks[i] = row;
        }

        if (!detail.coverUrl.isEmpty()) {
            m_coverPreviewUrl = detail.coverUrl;
            m_downloadedCoverRemoteUrl.clear();
            m_downloadedCoverLocalPath.clear();
            m_activePreviewCacheKey = QStringLiteral("album_%1_preview_%2").arg(m_albumId).arg(++m_coverNonce);
            m_editorService.downloadCoverToCache(m_activePreviewCacheKey, detail.coverUrl);
        }

        emit albumLoadedChanged();
        emit searchStateChanged();
        setStatusMessage(QStringLiteral("已填入 %1 的专辑与曲目信息，点击保存即可应用").arg(detail.sourceName));
    });

    connect(&m_editorService, &core::OnlineMetadataService::albumDetailFailed,
            this, [this](const QString& reason) {
        m_isSearching = false;
        m_searchStatusText = reason;
        emit searchStateChanged();
        setStatusMessage(reason);
    });

    connect(&m_editorService, &core::OnlineMetadataService::coverSearchReady,
            this, [this](const QVector<core::OnlineCoverHit>& covers, const QString& status) {
        m_coverHits = covers;
        m_isSearching = false;
        m_searchStatusText = status;
        emit coverResultsChanged();
        emit searchStateChanged();
    });

    connect(&m_editorService, &core::OnlineMetadataService::coverDownloaded,
            this, [this](const QString& cacheKey, const QString& localPath, const core::AlbumPalette&) {
        if (m_pendingSave.active && cacheKey == m_pendingSave.cacheKey) {
            const PendingSaveRequest req = m_pendingSave;
            m_pendingSave = {};
            finalizeSaveEdits(req.albumId, req.title, req.artist, req.year,
                              req.tracksList, localPath, true, req.writeToFiles);
            return;
        }

        if (cacheKey == m_activePreviewCacheKey) {
            m_downloadedCoverRemoteUrl = m_coverPreviewUrl;
            m_downloadedCoverLocalPath = localPath;
            m_coverLocalPath = localPath;
            m_coverPreviewUrl.clear();
            emit albumLoadedChanged();
            setStatusMessage(QStringLiteral("高清封面已缓存，点击保存应用更改"));
        }
    });

    connect(&m_editorService, &core::OnlineMetadataService::coverDownloadFailed,
            this, [this](const QString& cacheKey, const QString& reason) {
        if (m_pendingSave.active && cacheKey == m_pendingSave.cacheKey) {
            const PendingSaveRequest req = m_pendingSave;
            m_pendingSave = {};
            setStatusMessage(QStringLiteral("封面下载失败（%1），将保留原封面保存其余标签").arg(reason));
            finalizeSaveEdits(req.albumId, req.title, req.artist, req.year,
                              req.tracksList, m_currentAlbum.coverPath, false, req.writeToFiles);
            return;
        }
        if (cacheKey == m_activePreviewCacheKey) {
            setStatusMessage(reason);
        }
    });

    // Batch library scraper online metadata service connections
    connect(&m_batchService, &core::OnlineMetadataService::albumSearchUpdated,
            this, &LibraryMetadataController::onBatchSearchFinished);

    connect(&m_batchService, &core::OnlineMetadataService::coverDownloaded,
            this, [this](const QString& cacheKey, const QString& localPath, const core::AlbumPalette& palette) {
        if (m_activeBatchApply.itemIndex >= 0 && cacheKey == m_activeBatchApply.cacheKey) {
            const int idx = m_activeBatchApply.itemIndex;
            const bool writeToFiles = m_activeBatchApply.writeToFiles;
            m_activeBatchApply = {};
            finalizeBatchItemApply(idx, localPath, &palette, writeToFiles);
        }
    });

    connect(&m_batchService, &core::OnlineMetadataService::coverDownloadFailed,
            this, [this](const QString& cacheKey, const QString&) {
        if (m_activeBatchApply.itemIndex >= 0 && cacheKey == m_activeBatchApply.cacheKey) {
            const int idx = m_activeBatchApply.itemIndex;
            const bool writeToFiles = m_activeBatchApply.writeToFiles;
            m_activeBatchApply = {};
            finalizeBatchItemApply(idx, {}, nullptr, writeToFiles);
        }
    });
}

void LibraryMetadataController::setStatusMessage(const QString& msg) {
    if (m_statusMessage == msg) return;
    m_statusMessage = msg;
    emit statusMessageChanged();
}

QString LibraryMetadataController::coverUrl() const {
    if (!m_coverPreviewUrl.isEmpty()) {
        return m_coverPreviewUrl;
    }
    const int rev = std::max(m_currentAlbum.coverRev, m_coverNonce);
    return toLocalCoverUrlWithRev(m_coverLocalPath, rev);
}

QVariantList LibraryMetadataController::searchResults() const {
    QVariantList list;
    list.reserve(m_searchHits.size());
    for (int i = 0; i < m_searchHits.size(); ++i) {
        const auto& h = m_searchHits[i];
        QVariantMap m;
        m.insert(QStringLiteral("index"), i);
        m.insert(QStringLiteral("sourceName"), h.sourceName);
        m.insert(QStringLiteral("title"), h.title);
        m.insert(QStringLiteral("artist"), h.artist);
        m.insert(QStringLiteral("year"), h.year);
        m.insert(QStringLiteral("discTotal"), h.discTotal);
        m.insert(QStringLiteral("totalTrackCount"), h.totalTrackCount);
        m.insert(QStringLiteral("coverUrl"), h.coverUrl);
        m.insert(QStringLiteral("resolutionText"), h.resolutionText);
        m.insert(QStringLiteral("country"), h.country);
        m.insert(QStringLiteral("label"), h.label);
        list.push_back(std::move(m));
    }
    return list;
}

QVariantList LibraryMetadataController::coverResults() const {
    QVariantList list;
    list.reserve(m_coverHits.size());
    for (int i = 0; i < m_coverHits.size(); ++i) {
        const auto& c = m_coverHits[i];
        QVariantMap m;
        m.insert(QStringLiteral("index"), i);
        m.insert(QStringLiteral("sourceName"), c.sourceName);
        m.insert(QStringLiteral("title"), c.title);
        m.insert(QStringLiteral("artist"), c.artist);
        m.insert(QStringLiteral("coverUrl"), c.coverUrl);
        m.insert(QStringLiteral("resolutionText"), c.resolutionText);
        list.push_back(std::move(m));
    }
    return list;
}

// =============================================================================
// SINGLE LOCAL ALBUM EDITOR
// =============================================================================

void LibraryMetadataController::openAlbum(qint64 albumId) {
    if (!m_db || albumId <= 0) return;

    m_editorService.cancelAlbumSearch();
    m_editorService.cancelDetailFetch();
    m_editorService.cancelCoverSearch();
    m_pendingSave = {};
    m_activePreviewCacheKey.clear();

    m_currentAlbum = m_db->loadAlbumById(albumId);
    m_currentTracks = m_db->loadTracksForAlbum(albumId);

    m_albumId = m_currentAlbum.id;
    m_albumTitle = m_currentAlbum.title;
    m_albumArtist = m_currentAlbum.artist;
    m_albumYear = m_currentAlbum.year;
    m_coverLocalPath = m_currentAlbum.coverPath;
    m_coverPreviewUrl.clear();
    m_downloadedCoverRemoteUrl.clear();
    m_downloadedCoverLocalPath.clear();
    m_editableTracks = buildEditableTracksList(m_currentTracks);

    m_isSearching = false;
    m_searchStatusText.clear();
    m_searchHits.clear();
    m_coverHits.clear();
    m_statusMessage.clear();

    emit albumLoadedChanged();
    emit searchStateChanged();
    emit coverResultsChanged();
    emit statusMessageChanged();
}

void LibraryMetadataController::searchOnline(const QString& query, const QString& sourceFilter) {
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        m_searchStatusText = QStringLiteral("请输入专辑名或歌手关键词");
        emit searchStateChanged();
        return;
    }

    m_isSearching = true;
    m_searchHits.clear();
    m_searchStatusText = QStringLiteral("正在多曲库检索匹配专辑...");
    emit searchStateChanged();

    m_editorService.searchAlbums(trimmed, sourceFilter, static_cast<int>(m_currentTracks.size()));
}

void LibraryMetadataController::applySearchResult(int index) {
    if (index < 0 || index >= m_searchHits.size()) {
        return;
    }
    m_isSearching = true;
    m_searchStatusText = QStringLiteral("正在拉取完整专辑曲目与高清封面...");
    emit searchStateChanged();

    m_editorService.fetchAlbumDetail(m_searchHits[index]);
}

void LibraryMetadataController::searchCovers(const QString& query) {
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        m_searchStatusText = QStringLiteral("请输入专辑名或歌手关键词以搜索高清封面");
        emit searchStateChanged();
        return;
    }

    m_isSearching = true;
    m_coverHits.clear();
    m_searchStatusText = QStringLiteral("正在搜索 Apple Music / 网易云 / CAA 高清封面...");
    emit coverResultsChanged();
    emit searchStateChanged();

    m_editorService.searchCovers(trimmed);
}

void LibraryMetadataController::applyCoverResult(int index) {
    if (index < 0 || index >= m_coverHits.size()) {
        return;
    }
    const auto& hit = m_coverHits[index];
    m_coverPreviewUrl = hit.coverUrl;
    m_downloadedCoverRemoteUrl.clear();
    m_downloadedCoverLocalPath.clear();
    emit albumLoadedChanged();

    m_activePreviewCacheKey = QStringLiteral("album_%1_cover_%2").arg(m_albumId).arg(++m_coverNonce);
    setStatusMessage(QStringLiteral("正在下载来自 %1 的封面（%2）...").arg(hit.sourceName, hit.resolutionText));
    m_editorService.downloadCoverToCache(m_activePreviewCacheKey, hit.coverUrl);
}

QString LibraryMetadataController::installLocalCoverToCache(std::int64_t albumId,
                                                            const QString& sourceImagePath) {
    QImage img(sourceImagePath);
    if (img.isNull()) {
        return {};
    }
    if (img.width() > 1400 || img.height() > 1400) {
        img = img.scaled(1400, 1400, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    if (!m_coversDir.isEmpty()) {
        QDir().mkpath(m_coversDir);
    }
    const QString dst = QDir(m_coversDir).filePath(
        QStringLiteral("album_%1_custom_%2.jpg").arg(albumId).arg(++m_coverNonce));
    if (!img.save(dst, "JPEG", 92)) {
        return {};
    }
    return dst;
}

void LibraryMetadataController::saveEdits(const QString& title,
                                          const QString& artist,
                                          int year,
                                          const QVariantList& tracksList,
                                          const QString& customCoverUrl,
                                          bool writeToFiles) {
    if (!m_db || m_albumId <= 0) {
        setStatusMessage(QStringLiteral("未加载任何本地专辑"));
        return;
    }

    const QString trimmedCover = customCoverUrl.trimmed();

    // Case 1: Caller passed a remote HTTP(S) cover URL (e.g., clicked Save before preview finished)
    if (isRemoteHttpUrl(trimmedCover)) {
        if (trimmedCover == m_downloadedCoverRemoteUrl &&
            !m_downloadedCoverLocalPath.isEmpty() &&
            QFileInfo::exists(m_downloadedCoverLocalPath)) {
            finalizeSaveEdits(m_albumId, title, artist, year, tracksList,
                              m_downloadedCoverLocalPath, true, writeToFiles);
            return;
        }
        m_pendingSave.active = true;
        m_pendingSave.albumId = m_albumId;
        m_pendingSave.title = title;
        m_pendingSave.artist = artist;
        m_pendingSave.year = year;
        m_pendingSave.tracksList = tracksList;
        m_pendingSave.remoteCoverUrl = trimmedCover;
        m_pendingSave.cacheKey = QStringLiteral("album_%1_save_%2").arg(m_albumId).arg(++m_coverNonce);
        m_pendingSave.writeToFiles = writeToFiles;
        setStatusMessage(QStringLiteral("正在下载选定封面并保存..."));
        m_editorService.downloadCoverToCache(m_pendingSave.cacheKey, trimmedCover);
        return;
    }

    // Case 2: Caller passed a custom local file URL/path
    QString finalCoverPath = m_currentAlbum.coverPath;
    bool coverChanged = false;

    if (!trimmedCover.isEmpty()) {
        const QString localSrc = resolveLocalFileFromUrlOrPath(trimmedCover);
        if (!localSrc.isEmpty() && QFileInfo::exists(localSrc)) {
            if (QDir::cleanPath(localSrc).compare(QDir::cleanPath(m_currentAlbum.coverPath), Qt::CaseInsensitive) != 0) {
                // If it's already inside our covers dir (e.g. downloaded preview), use it directly;
                // otherwise copy & normalize into covers dir.
                const QString cleanCoversDir = QDir::cleanPath(m_coversDir);
                if (!cleanCoversDir.isEmpty() &&
                    QDir::cleanPath(localSrc).startsWith(cleanCoversDir, Qt::CaseInsensitive)) {
                    finalCoverPath = localSrc;
                    coverChanged = true;
                } else {
                    const QString cached = installLocalCoverToCache(m_albumId, localSrc);
                    if (!cached.isEmpty()) {
                        finalCoverPath = cached;
                        coverChanged = true;
                    }
                }
            }
        }
    } else if (!m_coverPreviewUrl.isEmpty() && isRemoteHttpUrl(m_coverPreviewUrl)) {
        // User applied an online cover preview that hasn't finished downloading yet
        m_pendingSave.active = true;
        m_pendingSave.albumId = m_albumId;
        m_pendingSave.title = title;
        m_pendingSave.artist = artist;
        m_pendingSave.year = year;
        m_pendingSave.tracksList = tracksList;
        m_pendingSave.remoteCoverUrl = m_coverPreviewUrl;
        m_pendingSave.cacheKey = QStringLiteral("album_%1_save_%2").arg(m_albumId).arg(++m_coverNonce);
        m_pendingSave.writeToFiles = writeToFiles;
        setStatusMessage(QStringLiteral("正在完成在线封面下载并保存..."));
        m_editorService.downloadCoverToCache(m_pendingSave.cacheKey, m_coverPreviewUrl);
        return;
    } else if (!m_coverLocalPath.isEmpty() &&
               QFileInfo::exists(m_coverLocalPath) &&
               QDir::cleanPath(m_coverLocalPath).compare(QDir::cleanPath(m_currentAlbum.coverPath), Qt::CaseInsensitive) != 0) {
        finalCoverPath = m_coverLocalPath;
        coverChanged = true;
    }

    finalizeSaveEdits(m_albumId, title, artist, year, tracksList, finalCoverPath, coverChanged, writeToFiles);
}

void LibraryMetadataController::finalizeSaveEdits(std::int64_t albumId,
                                                  const QString& title,
                                                  const QString& artist,
                                                  int year,
                                                  const QVariantList& tracksList,
                                                  const QString& finalCoverPath,
                                                  bool coverChanged,
                                                  bool writeToFiles) {
    if (!m_db || albumId <= 0) return;

    const QString cleanTitle = title.trimmed().isEmpty() ? m_currentAlbum.title : title.trimmed();
    const QString cleanArtist = artist.trimmed().isEmpty() ? m_currentAlbum.artist : artist.trimmed();
    const int cleanYear = (year >= 1900 && year <= 2100) ? year : 0;

    core::AlbumPalette palette;
    palette.accentHex = m_currentAlbum.accentColor;
    palette.secondaryHex = m_currentAlbum.secondaryColor;
    palette.highlightHex = m_currentAlbum.highlightColor;
    palette.ambientHex = m_currentAlbum.ambientColor;

    if (!finalCoverPath.isEmpty() && QFileInfo::exists(finalCoverPath) &&
        (coverChanged || m_currentAlbum.coverPath.isEmpty())) {
        palette = core::ColorExtractor::extractFromImage(finalCoverPath);
    }

    m_db->updateAlbumMetadata(albumId, cleanTitle, cleanArtist, cleanYear, finalCoverPath, palette, true);

    // Map existing tracks by trackId so we know exact file paths and disc totals
    QHash<std::int64_t, core::TrackInfo> trackById;
    int maxDisc = 1;
    for (const auto& t : m_currentTracks) {
        trackById.insert(t.id, t);
        maxDisc = std::max(maxDisc, t.discNumber);
    }

    QVector<QPair<QString, core::TagWritePayload>> tagJobs;
    QByteArray coverBytes;
    QString coverMime;
    if (writeToFiles && coverChanged && !finalCoverPath.isEmpty() && QFileInfo::exists(finalCoverPath)) {
        coverBytes = readFileBytes(finalCoverPath);
        coverMime = mimeForImagePath(finalCoverPath);
    }

    // Determine max disc from edited list too
    for (const auto& v : tracksList) {
        const QVariantMap row = v.toMap();
        maxDisc = std::max(maxDisc, row.value(QStringLiteral("discNumber"), 1).toInt());
    }

    for (const auto& v : tracksList) {
        const QVariantMap row = v.toMap();
        const std::int64_t tid = static_cast<std::int64_t>(row.value(QStringLiteral("trackId")).toLongLong());
        if (tid <= 0) continue;

        const core::TrackInfo orig = trackById.value(tid);
        const QString tTitle = row.value(QStringLiteral("title")).toString().trimmed();
        const QString tArtist = row.value(QStringLiteral("artist")).toString().trimmed();
        const int discNum = std::max(1, row.value(QStringLiteral("discNumber"), std::max(1, orig.discNumber)).toInt());
        const int trackNum = row.value(QStringLiteral("trackNumber"), orig.trackNumber).toInt();

        const QString finalTrackTitle = tTitle.isEmpty() ? orig.title : tTitle;
        const QString finalTrackArtist = tArtist.isEmpty() ? cleanArtist : tArtist;

        m_db->updateTrackMetadata(tid, finalTrackTitle, finalTrackArtist, discNum, trackNum);

        if (writeToFiles && !orig.filePath.isEmpty()) {
            core::TagWritePayload payload;
            payload.title = finalTrackTitle;
            payload.artist = finalTrackArtist;
            payload.album = cleanTitle;
            payload.albumArtist = cleanArtist;
            payload.year = cleanYear;
            payload.trackNumber = trackNum;
            payload.discNumber = discNum;
            payload.discTotal = maxDisc;
            if (!coverBytes.isEmpty()) {
                payload.coverImageBytes = coverBytes;
                payload.coverMime = coverMime;
                payload.writeCover = true;
            }
            tagJobs.push_back(qMakePair(orig.filePath, std::move(payload)));
        }
    }

    // Refresh local editor snapshot from DB
    m_currentAlbum = m_db->loadAlbumById(albumId);
    m_currentTracks = m_db->loadTracksForAlbum(albumId);
    m_albumTitle = m_currentAlbum.title;
    m_albumArtist = m_currentAlbum.artist;
    m_albumYear = m_currentAlbum.year;
    m_coverLocalPath = m_currentAlbum.coverPath;
    m_coverPreviewUrl.clear();
    m_editableTracks = buildEditableTracksList(m_currentTracks);

    emit albumLoadedChanged();
    emit libraryMetadataUpdated(static_cast<qint64>(albumId));

    if (writeToFiles && !tagJobs.isEmpty()) {
        if (!core::TagWriter::isAvailable()) {
            setStatusMessage(QStringLiteral("已保存到曲库（当前构建未启用 TagLib 写入）"));
        } else {
            dispatchAsyncTagWrites(tagJobs, QStringLiteral("《%1》").arg(cleanTitle));
        }
    } else {
        setStatusMessage(QStringLiteral("已保存《%1》元数据到曲库").arg(cleanTitle));
    }
}

void LibraryMetadataController::dispatchAsyncTagWrites(
    const QVector<QPair<QString, core::TagWritePayload>>& jobs,
    const QString& contextLabel) {
    if (jobs.isEmpty()) return;

    m_isWritingTags = true;
    emit writingStateChanged();
    setStatusMessage(QStringLiteral("已保存到曲库，正在后台安全写回 %1 首音频文件标签...").arg(jobs.size()));

    QPointer<LibraryMetadataController> self(this);
    (void)QtConcurrent::run([self, jobs, contextLabel]() {
        int written = 0;
        int deferred = 0;
        int skippedCue = 0;
        int failed = 0;
        QString lastErr;

        for (const auto& job : jobs) {
            const QString& path = job.first;
            const core::TagWritePayload& payload = job.second;
            if (path.contains(QStringLiteral("|cue:"), Qt::CaseInsensitive)) {
                ++skippedCue;
                continue;
            }

            bool locked = false;
            QString err;
            if (core::TagWriter::writeTagsAtomic(path, payload, &err, &locked)) {
                ++written;
            } else if (locked) {
                core::DeferredTagWriteQueue::instance().enqueue(path, payload);
                ++deferred;
            } else {
                ++failed;
                lastErr = err;
            }
        }

        if (!self) return;
        QMetaObject::invokeMethod(self, [self, contextLabel, written, deferred, skippedCue, failed, lastErr]() {
            if (!self) return;
            self->m_isWritingTags = false;
            emit self->writingStateChanged();

            QStringList parts;
            parts << QStringLiteral("写入 %1 首").arg(written);
            if (deferred > 0) parts << QStringLiteral("%1 首正被播放已延迟队列").arg(deferred);
            if (skippedCue > 0) parts << QStringLiteral("跳过 %1 首 CUE 分轨").arg(skippedCue);
            if (failed > 0) parts << QStringLiteral("失败 %1 首%2").arg(failed).arg(lastErr.isEmpty() ? QString() : QStringLiteral("（%1）").arg(lastErr));

            self->setStatusMessage(QStringLiteral("%1 标签写回完成：%2").arg(contextLabel, parts.join(QStringLiteral("，"))));
        }, Qt::QueuedConnection);
    });
}

void LibraryMetadataController::flushDeferredTagWrites() {
    if (core::DeferredTagWriteQueue::instance().pendingCount() <= 0) {
        return;
    }
    QPointer<LibraryMetadataController> self(this);
    (void)QtConcurrent::run([self]() {
        QStringList errors;
        const int flushed = core::DeferredTagWriteQueue::instance().flushAll(&errors);
        if (!self || flushed <= 0) return;
        QMetaObject::invokeMethod(self, [self, flushed]() {
            if (!self) return;
            self->setStatusMessage(QStringLiteral("已完成 %1 首延迟音频文件的标签写入").arg(flushed));
        }, Qt::QueuedConnection);
    });
}

// =============================================================================
// BATCH LIBRARY SCRAPER
// =============================================================================

QVariantList LibraryMetadataController::batchItems() const {
    QVariantList list;
    list.reserve(m_batchEntries.size());
    for (int i = 0; i < m_batchEntries.size(); ++i) {
        const auto& e = m_batchEntries[i];
        QVariantMap m;
        m.insert(QStringLiteral("index"), i);
        m.insert(QStringLiteral("albumId"), static_cast<qint64>(e.albumId));
        m.insert(QStringLiteral("currentTitle"), e.currentTitle);
        m.insert(QStringLiteral("currentArtist"), e.currentArtist);
        m.insert(QStringLiteral("currentYear"), e.currentYear);
        m.insert(QStringLiteral("currentCoverUrl"), toLocalCoverUrlWithRev(e.currentCoverPath, e.currentCoverRev));
        m.insert(QStringLiteral("missingCover"), e.missingCover);
        m.insert(QStringLiteral("missingYear"), e.missingYear);
        m.insert(QStringLiteral("missingMeta"), e.missingMeta);
        m.insert(QStringLiteral("matched"), e.matched);
        m.insert(QStringLiteral("matchedTitle"), e.matchedTitle);
        m.insert(QStringLiteral("matchedArtist"), e.matchedArtist);
        m.insert(QStringLiteral("matchedYear"), e.matchedYear);
        m.insert(QStringLiteral("matchedCoverUrl"), e.matchedCoverUrl);
        m.insert(QStringLiteral("matchedSource"), e.matchedSource);
        m.insert(QStringLiteral("status"), e.status);
        m.insert(QStringLiteral("selected"), e.selected);
        list.push_back(std::move(m));
    }
    return list;
}

void LibraryMetadataController::scanLibraryGaps() {
    cancelBatchScrape();
    m_batchEntries.clear();

    if (!m_db) {
        m_batchStatusText = QStringLiteral("曲库数据库未初始化");
        emit batchStateChanged();
        return;
    }

    const QVector<core::AlbumInfo> albums = m_db->loadAlbumsNeedingEnrichment();
    m_batchEntries.reserve(albums.size());
    for (const auto& a : albums) {
        const bool missingCover = a.coverPath.isEmpty() || !QFileInfo::exists(a.coverPath);
        const bool missingYear = (a.year <= 0);
        const bool missingMeta = isPlaceholderArtist(a.artist) || isPlaceholderTitle(a.title);

        if (!missingCover && !missingYear && !missingMeta) {
            continue;
        }

        BatchScrapeEntry entry;
        entry.albumId = a.id;
        entry.currentTitle = a.title;
        entry.currentArtist = a.artist;
        entry.currentYear = a.year;
        entry.currentCoverPath = a.coverPath;
        entry.currentCoverRev = a.coverRev;
        entry.trackCount = a.trackCount;
        entry.missingCover = missingCover;
        entry.missingYear = missingYear;
        entry.missingMeta = missingMeta;
        entry.status = QStringLiteral("待刮削");
        entry.selected = false;
        m_batchEntries.push_back(std::move(entry));
    }

    m_batchProgress = 0.0;
    if (m_batchEntries.isEmpty()) {
        m_batchStatusText = QStringLiteral("曲库元数据与封面完整，无需补全");
    } else {
        m_batchStatusText = QStringLiteral("检测到 %1 张专辑缺失封面、年份或元数据").arg(m_batchEntries.size());
    }
    emit batchStateChanged();
}

void LibraryMetadataController::startBatchScrape() {
    if (m_isBatchScraping) return;
    if (m_batchEntries.isEmpty()) {
        scanLibraryGaps();
    }
    if (m_batchEntries.isEmpty()) {
        return;
    }

    m_isBatchScraping = true;
    m_batchScrapeIndex = 0;
    m_batchProgress = 0.0;
    m_batchStatusText = QStringLiteral("开始批量刮削 %1 张专辑...").arg(m_batchEntries.size());

    for (auto& e : m_batchEntries) {
        if (e.status != QStringLiteral("已应用")) {
            e.matched = false;
            e.selected = false;
            e.status = QStringLiteral("排队中");
        }
    }
    emit batchStateChanged();

    scrapeNextBatchItem();
}

void LibraryMetadataController::cancelBatchScrape() {
    m_batchThrottleTimer.stop();
    m_batchService.cancelAlbumSearch();
    m_batchService.cancelDetailFetch();
    m_batchApplyQueue.clear();
    m_batchApplyRunning = false;

    if (m_isBatchScraping) {
        m_isBatchScraping = false;
        m_batchStatusText = QStringLiteral("已取消批量刮削");
        emit batchStateChanged();
    }
}

void LibraryMetadataController::scrapeNextBatchItem() {
    if (!m_isBatchScraping) return;

    while (m_batchScrapeIndex < m_batchEntries.size() &&
           m_batchEntries[m_batchScrapeIndex].status == QStringLiteral("已应用")) {
        ++m_batchScrapeIndex;
    }

    if (m_batchScrapeIndex >= m_batchEntries.size()) {
        m_isBatchScraping = false;
        m_batchProgress = 1.0;
        int matchedCount = 0;
        for (const auto& e : m_batchEntries) {
            if (e.matched) ++matchedCount;
        }
        m_batchStatusText = QStringLiteral("批量刮削完成：成功匹配 %1 / %2 张专辑")
                                .arg(matchedCount)
                                .arg(m_batchEntries.size());
        emit batchStateChanged();
        return;
    }

    auto& entry = m_batchEntries[m_batchScrapeIndex];
    entry.status = QStringLiteral("刮削中...");
    m_batchProgress = static_cast<double>(m_batchScrapeIndex) /
                      static_cast<double>(std::max<qsizetype>(1, m_batchEntries.size()));
    m_batchStatusText = QStringLiteral("正在刮削 (%1/%2)：%3")
                            .arg(m_batchScrapeIndex + 1)
                            .arg(m_batchEntries.size())
                            .arg(entry.currentTitle);
    emit batchStateChanged();

    QString query;
    const bool goodTitle = !isPlaceholderTitle(entry.currentTitle);
    const bool goodArtist = !isPlaceholderArtist(entry.currentArtist);
    if (goodArtist && goodTitle) {
        query = QStringLiteral("%1 %2").arg(entry.currentArtist, entry.currentTitle);
    } else if (goodTitle) {
        query = entry.currentTitle;
    } else if (goodArtist) {
        query = entry.currentArtist;
    }

    if (query.trimmed().isEmpty()) {
        entry.matched = false;
        entry.selected = false;
        entry.status = QStringLiteral("缺少检索关键词");
        ++m_batchScrapeIndex;
        m_batchThrottleTimer.start(50);
        return;
    }

    m_batchService.searchAlbums(query, QStringLiteral("all"), entry.trackCount);
}

void LibraryMetadataController::onBatchSearchFinished(const QVector<core::OnlineAlbumHit>& hits,
                                                      bool finished,
                                                      const QString&) {
    if (!m_isBatchScraping || !finished) return;
    if (m_batchScrapeIndex < 0 || m_batchScrapeIndex >= m_batchEntries.size()) return;

    auto& entry = m_batchEntries[m_batchScrapeIndex];

    const core::OnlineAlbumHit* chosen = nullptr;
    int bestExtraScore = -1;
    for (const auto& h : hits) {
        int score = h.matchScore;
        if (entry.missingCover && !h.coverUrl.isEmpty()) score += 20;
        if (entry.missingYear && h.year > 0) score += 12;
        if (score > bestExtraScore) {
            bestExtraScore = score;
            chosen = &h;
        }
    }

    if (chosen && bestExtraScore >= 30) {
        entry.matched = true;
        entry.bestHit = *chosen;
        entry.matchedTitle = chosen->title;
        entry.matchedArtist = chosen->artist;
        entry.matchedYear = chosen->year;
        entry.matchedCoverUrl = chosen->coverUrl;
        entry.matchedSource = chosen->sourceName;
        entry.selected = true;
        entry.status = QStringLiteral("已匹配");
    } else {
        entry.matched = false;
        entry.selected = false;
        entry.status = QStringLiteral("未找到匹配");
    }

    ++m_batchScrapeIndex;
    m_batchProgress = static_cast<double>(m_batchScrapeIndex) /
                      static_cast<double>(std::max<qsizetype>(1, m_batchEntries.size()));
    emit batchStateChanged();

    // Throttle consecutive online queries by 250ms to respect provider rate limits
    m_batchThrottleTimer.start(250);
}

void LibraryMetadataController::toggleBatchItemSelected(int index) {
    if (index < 0 || index >= m_batchEntries.size()) return;
    if (!m_batchEntries[index].matched) return;
    m_batchEntries[index].selected = !m_batchEntries[index].selected;
    emit batchStateChanged();
}

void LibraryMetadataController::selectAllBatchItems(bool selected) {
    for (auto& e : m_batchEntries) {
        if (e.matched && e.status != QStringLiteral("已应用")) {
            e.selected = selected;
        }
    }
    emit batchStateChanged();
}

void LibraryMetadataController::applyBatchItem(int index, bool writeToFiles) {
    if (index < 0 || index >= m_batchEntries.size()) return;
    if (!m_batchEntries[index].matched) return;

    PendingBatchApply job;
    job.itemIndex = index;
    job.writeToFiles = writeToFiles;
    m_batchApplyQueue.enqueue(job);
    if (!m_batchApplyRunning) {
        m_batchApplyTotal = 1;
        m_batchApplyDone = 0;
        m_batchApplyRunning = true;
        processNextBatchApply();
    } else {
        ++m_batchApplyTotal;
    }
}

void LibraryMetadataController::applyAllSelectedBatch(bool writeToFiles) {
    int queued = 0;
    for (int i = 0; i < m_batchEntries.size(); ++i) {
        if (m_batchEntries[i].matched && m_batchEntries[i].selected &&
            m_batchEntries[i].status != QStringLiteral("已应用")) {
            PendingBatchApply job;
            job.itemIndex = i;
            job.writeToFiles = writeToFiles;
            m_batchApplyQueue.enqueue(job);
            ++queued;
        }
    }
    if (queued == 0) {
        m_batchStatusText = QStringLiteral("没有已勾选的匹配专辑");
        emit batchStateChanged();
        return;
    }

    if (!m_batchApplyRunning) {
        m_batchApplyTotal = queued;
        m_batchApplyDone = 0;
        m_batchApplyRunning = true;
        processNextBatchApply();
    } else {
        m_batchApplyTotal += queued;
    }
}

void LibraryMetadataController::processNextBatchApply() {
    if (m_batchApplyQueue.isEmpty()) {
        m_batchApplyRunning = false;
        m_batchProgress = 1.0;
        m_batchStatusText = QStringLiteral("已应用 %1 张专辑的补全结果").arg(m_batchApplyDone);
        emit batchStateChanged();
        return;
    }

    const PendingBatchApply job = m_batchApplyQueue.dequeue();
    if (job.itemIndex < 0 || job.itemIndex >= m_batchEntries.size()) {
        processNextBatchApply();
        return;
    }

    auto& entry = m_batchEntries[job.itemIndex];
    entry.status = QStringLiteral("应用中...");
    m_batchStatusText = QStringLiteral("正在应用 (%1/%2)：%3")
                            .arg(m_batchApplyDone + 1)
                            .arg(std::max(1, m_batchApplyTotal))
                            .arg(entry.currentTitle);
    emit batchStateChanged();

    const bool needCoverDownload = entry.missingCover && !entry.matchedCoverUrl.isEmpty();
    if (needCoverDownload) {
        m_activeBatchApply = job;
        m_activeBatchApply.cacheKey = QStringLiteral("album_%1_batch_%2").arg(entry.albumId).arg(++m_coverNonce);
        m_batchService.downloadCoverToCache(m_activeBatchApply.cacheKey, entry.matchedCoverUrl);
    } else {
        finalizeBatchItemApply(job.itemIndex, {}, nullptr, job.writeToFiles);
    }
}

void LibraryMetadataController::finalizeBatchItemApply(int itemIndex,
                                                       const QString& downloadedCoverPath,
                                                       const core::AlbumPalette* downloadedPalette,
                                                       bool writeToFiles) {
    if (m_db && itemIndex >= 0 && itemIndex < m_batchEntries.size()) {
        auto& entry = m_batchEntries[itemIndex];
        const core::AlbumInfo album = m_db->loadAlbumById(entry.albumId);

        const QString finalTitle = isPlaceholderTitle(album.title) && !entry.matchedTitle.isEmpty()
                                       ? entry.matchedTitle
                                       : album.title;
        const QString finalArtist = isPlaceholderArtist(album.artist) && !entry.matchedArtist.isEmpty()
                                        ? entry.matchedArtist
                                        : album.artist;
        const int finalYear = (album.year <= 0 && entry.matchedYear > 0)
                                  ? entry.matchedYear
                                  : album.year;

        const bool coverUpdated = !downloadedCoverPath.isEmpty() && QFileInfo::exists(downloadedCoverPath);
        const QString finalCoverPath = coverUpdated ? downloadedCoverPath : album.coverPath;

        core::AlbumPalette palette;
        if (coverUpdated && downloadedPalette) {
            palette = *downloadedPalette;
        } else if (coverUpdated) {
            palette = core::ColorExtractor::extractFromImage(finalCoverPath);
        } else {
            palette.accentHex = album.accentColor;
            palette.secondaryHex = album.secondaryColor;
            palette.highlightHex = album.highlightColor;
            palette.ambientHex = album.ambientColor;
        }

        m_db->updateAlbumMetadata(entry.albumId, finalTitle, finalArtist, finalYear, finalCoverPath, palette, true);

        entry.currentTitle = finalTitle;
        entry.currentArtist = finalArtist;
        entry.currentYear = finalYear;
        entry.currentCoverPath = finalCoverPath;
        entry.currentCoverRev = album.coverRev + 1;
        entry.missingCover = finalCoverPath.isEmpty() || !QFileInfo::exists(finalCoverPath);
        entry.missingYear = (finalYear <= 0);
        entry.missingMeta = isPlaceholderArtist(finalArtist) || isPlaceholderTitle(finalTitle);
        entry.status = QStringLiteral("已应用");
        entry.selected = false;

        emit libraryMetadataUpdated(static_cast<qint64>(entry.albumId));

        if (writeToFiles && core::TagWriter::isAvailable()) {
            const QVector<core::TrackInfo> tracks = m_db->loadTracksForAlbum(entry.albumId);
            QByteArray coverBytes;
            QString coverMime;
            if (coverUpdated) {
                coverBytes = readFileBytes(finalCoverPath);
                coverMime = mimeForImagePath(finalCoverPath);
            }
            int maxDisc = 1;
            for (const auto& t : tracks) maxDisc = std::max(maxDisc, t.discNumber);

            QVector<QPair<QString, core::TagWritePayload>> jobs;
            jobs.reserve(tracks.size());
            for (const auto& t : tracks) {
                if (t.filePath.isEmpty() || t.filePath.contains(QStringLiteral("|cue:"), Qt::CaseInsensitive)) {
                    continue;
                }
                core::TagWritePayload payload;
                payload.title = t.title;
                payload.artist = isPlaceholderArtist(t.artist) ? finalArtist : t.artist;
                payload.album = finalTitle;
                payload.albumArtist = finalArtist;
                payload.year = finalYear;
                payload.trackNumber = t.trackNumber;
                payload.discNumber = std::max(1, t.discNumber);
                payload.discTotal = maxDisc;
                if (!coverBytes.isEmpty()) {
                    payload.coverImageBytes = coverBytes;
                    payload.coverMime = coverMime;
                    payload.writeCover = true;
                }
                jobs.push_back(qMakePair(t.filePath, std::move(payload)));
            }
            if (!jobs.isEmpty()) {
                dispatchAsyncTagWrites(jobs, QStringLiteral("《%1》").arg(finalTitle));
            }
        }
    }

    ++m_batchApplyDone;
    m_batchProgress = static_cast<double>(m_batchApplyDone) /
                      static_cast<double>(std::max(1, m_batchApplyTotal));
    emit batchStateChanged();

    // Small 150ms spacing before applying next queued item
    QTimer::singleShot(150, this, &LibraryMetadataController::processNextBatchApply);
}

} // namespace ui
