#include "AppController.h"

#include "core/BookletScanner.h"
#include "core/ColorExtractor.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QStandardPaths>
#include <QVariantMap>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>

namespace ui {
namespace {

QVariantList bookletToVariantList(const QVector<core::BookletImage>& images) {
    QVariantList list;
    list.reserve(images.size());
    for (const auto& img : images) {
        QVariantMap m;
        m.insert(QStringLiteral("url"), QUrl::fromLocalFile(img.filePath).toString());
        m.insert(QStringLiteral("fileName"), img.fileName);
        list.push_back(std::move(m));
    }
    return list;
}

} // namespace

AppController::AppController(QObject* parent)
    : QObject(parent) {
    connect(&m_audioEngine, &audio::GaplessAudioEngine::playbackStateChanged, this, [this](bool) {
        emit playbackStateChanged();
        m_lyricModel.updatePlaybackPosition(m_audioEngine.interpolatedPositionMs());
        saveSessionNow();
    });

    connect(&m_audioEngine, &audio::GaplessAudioEngine::currentTrackChanged, this, [this](int index) {
        syncCurrentTrackFromEngine(index);
        m_libraryMetaController.flushDeferredTagWrites();
        saveSessionNow();
    });

    connect(&m_audioEngine, &audio::GaplessAudioEngine::positionChanged, this, [this](qint64 pos, qint64 dur) {
        if (m_positionMs != pos || m_durationMs != dur) {
            m_positionMs = pos;
            m_durationMs = dur;
            emit positionChanged();
        }
        // Feed smoothly interpolated audio clock so lyrics never regress by 50ms jumps
        m_lyricModel.updatePlaybackPosition(m_audioEngine.interpolatedPositionMs());
    });

    connect(&m_audioEngine, &audio::GaplessAudioEngine::albumFinished, this, [this]() {
        m_libraryMetaController.flushDeferredTagWrites();
        saveSessionNow();
    });

    connect(&m_audioEngine, &audio::GaplessAudioEngine::sourceHardwareLost, this, [this]() {
        if (m_isPlayingPhysicalCd) {
            m_isPlayingPhysicalCd = false;
            m_playingAlbum = {};
            m_playingTrack = {};
            m_cdController.setActivePlayingTrackId(0);
            m_lyricModel.clear();
            emit playbackInfoChanged();
            emit playbackStateChanged();
            emit playingThemeChanged();
        }
        m_cdController.handleHardwareLost();
    });

    connect(&m_cdController, &CdController::cdMetadataUpdated, this, [this]() {
        if (m_isViewingPhysicalCd) {
            emit selectedAlbumChanged();
            emit selectedThemeChanged();
        }
        if (m_isPlayingPhysicalCd && m_cdController.hasDisc()) {
            m_playingAlbum = m_cdController.buildVirtualAlbumInfo();
            const auto tracks = m_cdController.buildVirtualTracks();
            for (const auto& t : tracks) {
                if (t.id == m_playingTrack.id) {
                    const bool titleChanged = (m_playingTrack.title != t.title || m_playingTrack.artist != t.artist);
                    m_playingTrack.title = t.title;
                    m_playingTrack.artist = t.artist;
                    if (titleChanged) {
                        requestLyricsForPlayingTrack(false);
                    }
                    break;
                }
            }
            emit playbackInfoChanged();
            emit playingThemeChanged();
        }
    });

    connect(&m_cdController, &CdController::cdDiscRemoved, this, [this]() {
        if (m_isPlayingPhysicalCd) {
            m_audioEngine.stopAndClearQueue();
            m_isPlayingPhysicalCd = false;
            m_playingAlbum = {};
            m_playingTrack = {};
            m_positionMs = 0;
            m_durationMs = 0;
            m_cdController.setActivePlayingTrackId(0);
            m_lyricModel.clear();
            emit playbackInfoChanged();
            emit playbackStateChanged();
            emit positionChanged();
            emit playingThemeChanged();
        }
        if (m_isViewingPhysicalCd) {
            closeAlbum();
        }
    });

    connect(&m_cdController, &CdController::cdRipCompleted, this, [this](const QString& archiveFolder) {
        if (!archiveFolder.isEmpty()) {
            importFolderPath(archiveFolder);
        }
    });

    // Periodically persist playback position every 5 seconds while playing
    m_sessionSaveTimer.setInterval(5000);
    connect(&m_sessionSaveTimer, &QTimer::timeout, this, [this]() {
        if (m_audioEngine.isPlaying()) {
            saveSessionNow();
        }
    });

    // Debounce frequent desktop window drag/resize writes to SQLite
    m_prefsSaveTimer.setSingleShot(true);
    m_prefsSaveTimer.setInterval(350);
    connect(&m_prefsSaveTimer, &QTimer::timeout, this, [this]() {
        if (m_db) {
            m_db->saveUiPreferences(m_uiPrefs);
        }
    });
}

AppController::~AppController() {
    m_cdController.shutdown();
    m_audioOutputController.saveNow();
    m_eqController.saveNow();
    saveSessionNow();
    m_audioEngine.shutdown();
    m_libraryMetaController.flushDeferredTagWrites();
}

bool AppController::initialize(const QString& dataDirOverride) {
    const QString dataDir = dataDirOverride.isEmpty()
                                ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                                : dataDirOverride;
    QDir().mkpath(dataDir);

    // Seamless one-time migration from legacy "AlbumPlayer" data directory so existing albums & EQ stay intact
    if (dataDirOverride.isEmpty()) {
        const QString targetDb = QDir(dataDir).filePath(QStringLiteral("library.sqlite"));
        if (!QFileInfo::exists(targetDb)) {
            const QString genericLocal = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
            const QString legacyDir = QDir(genericLocal).filePath(QStringLiteral("AlbumPlayer/AlbumPlayer"));
            const QString legacyDb = QDir(legacyDir).filePath(QStringLiteral("library.sqlite"));
            if (QFileInfo::exists(legacyDb)) {
                QFile::copy(legacyDb, targetDb);
                for (const QString& sub : {QStringLiteral("covers"), QStringLiteral("lyrics_cache")}) {
                    const QDir srcSub(QDir(legacyDir).filePath(sub));
                    if (srcSub.exists()) {
                        const QString dstSubPath = QDir(dataDir).filePath(sub);
                        QDir().mkpath(dstSubPath);
                        for (const QFileInfo& fi : srcSub.entryInfoList(QDir::Files)) {
                            QFile::copy(fi.absoluteFilePath(), QDir(dstSubPath).filePath(fi.fileName()));
                        }
                    }
                }
            }
        }
    }

    m_db = std::make_unique<core::LibraryDatabase>(QDir(dataDir).filePath(QStringLiteral("library.sqlite")));
    if (!m_db->initialize()) {
        return false;
    }

    m_uiPrefs = m_db->loadUiPreferences();
    m_lyricModel.setChineseMode(m_uiPrefs.lyricChineseMode);
    emit uiPreferencesChanged();

    m_eqController.initialize(m_db.get());
    m_audioOutputController.initialize(m_db.get());

    const QString coversDir = QDir(dataDir).filePath(QStringLiteral("covers"));
    m_libraryMetaController.initialize(m_db.get(), coversDir);
    connect(&m_libraryMetaController, &LibraryMetadataController::libraryMetadataUpdated, this,
            [this](qint64 updatedAlbumId) {
        reloadAlbumsFromDb();
        if (!m_isViewingPhysicalCd && m_selectedAlbum.id == updatedAlbumId && updatedAlbumId > 0) {
            openAlbum(updatedAlbumId);
        }
        if (!m_isPlayingPhysicalCd && m_playingAlbum.id == updatedAlbumId && updatedAlbumId > 0 && m_db) {
            const auto freshAlbum = m_db->loadAlbumById(updatedAlbumId);
            if (freshAlbum.id > 0) {
                m_playingAlbum = freshAlbum;
                const auto freshTracks = m_db->loadTracksForAlbum(updatedAlbumId);
                for (const auto& t : freshTracks) {
                    if (t.id == m_playingTrack.id) {
                        const bool metaChanged = (m_playingTrack.title != t.title || m_playingTrack.artist != t.artist);
                        m_playingTrack.title = t.title;
                        m_playingTrack.artist = t.artist;
                        if (metaChanged) {
                            requestLyricsForPlayingTrack(false);
                        }
                        break;
                    }
                }
                emit playbackInfoChanged();
                emit playingThemeChanged();
            }
        }
    });

    m_scanner = std::make_unique<core::LibraryScanner>(
        *m_db,
        coversDir,
        this
    );

    const QString lyricsCacheDir = QDir(dataDir).filePath(QStringLiteral("lyrics_cache"));
    // Purge legacy V0.5 disk .miss negative cache files on startup so newly matched lyrics load immediately
    {
        const QDir legacyMissDir(lyricsCacheDir);
        if (legacyMissDir.exists()) {
            const QStringList missFiles = legacyMissDir.entryList({QStringLiteral("*.miss")}, QDir::Files);
            for (const QString& mf : missFiles) {
                QFile::remove(legacyMissDir.filePath(mf));
            }
        }
    }

    m_lyricService = std::make_unique<lyrics::LyricService>(
        lyricsCacheDir,
        nullptr,
        this
    );

    connect(m_lyricService.get(), &lyrics::LyricService::lyricsLoading, this, [this](qint64 trackId) {
        if (trackId == m_playingTrack.id) {
            m_lyricModel.setLoading(true);
        }
    });

    connect(m_lyricService.get(), &lyrics::LyricService::lyricsReady, this,
            [this](qint64 trackId, const lyrics::LyricDocument& doc) {
        if (trackId != m_playingTrack.id) {
            return;
        }
        if (m_pendingManualOverrideTrackId == trackId) {
            m_pendingManualOverrideTrackId = 0;
            if (!m_isPlayingPhysicalCd && m_db && trackId > 0 && !doc.sourcePath.isEmpty()) {
                m_playingTrack.lyricOverridePath = doc.sourcePath;
                m_db->setTrackLyricOverride(trackId, doc.sourcePath);
            }
        }
        m_lyricModel.setDocument(doc);
        m_lyricModel.updatePlaybackPosition(m_audioEngine.interpolatedPositionMs());
    });

    connect(m_lyricService.get(), &lyrics::LyricService::candidatesReady, this,
            [this](const QVector<lyrics::LyricCandidate>& candidates, const QString& status) {
        m_lyricModel.setCandidateResults(candidates, status);
    });

    connect(m_scanner.get(), &core::LibraryScanner::scanStarted, this, [this](const QString&) {
        m_isScanning = true;
        m_scanStatusText = QStringLiteral("正在扫描本地专辑...");
        emit scanStateChanged();
    });

    connect(m_scanner.get(), &core::LibraryScanner::scanProgress, this, [this](int files, const QString& album) {
        m_scanStatusText = QStringLiteral("已识别 %1 首 · %2").arg(files).arg(album);
        emit scanStateChanged();
    });

    connect(m_scanner.get(), &core::LibraryScanner::scanFinished, this, [this](int albums, int tracks) {
        if (!m_pendingRescanFolders.isEmpty()) {
            const QString nextFolder = m_pendingRescanFolders.takeFirst();
            reloadAlbumsFromDb();
            m_scanner->scanFolderAsync(nextFolder);
            return;
        }
        m_isScanning = false;
        m_scanStatusText = QStringLiteral("已导入 %1 张专辑 · %2 首曲目").arg(albums).arg(tracks);
        emit scanStateChanged();
        reloadAlbumsFromDb();
        if (!m_isViewingPhysicalCd && m_selectedAlbum.id > 0) {
            openAlbum(m_selectedAlbum.id);
        }
    });

    m_audioEngine.initialize();
    m_cdController.initialize(m_db.get(), dataDir);
    reloadAlbumsFromDb();
    restoreLastSession();
    m_sessionSaveTimer.start();
    return true;
}

QString AppController::selectedAlbumTitle() const {
    return m_isViewingPhysicalCd ? m_cdController.albumTitle() : m_selectedAlbum.title;
}

QString AppController::selectedAlbumArtist() const {
    return m_isViewingPhysicalCd ? m_cdController.albumArtist() : m_selectedAlbum.artist;
}

int AppController::selectedAlbumYear() const {
    return m_isViewingPhysicalCd ? m_cdController.albumYear() : m_selectedAlbum.year;
}

QString AppController::selectedAlbumCoverUrl() const {
    if (m_isViewingPhysicalCd) {
        return m_cdController.coverUrl();
    }
    return m_selectedAlbum.coverPath.isEmpty()
               ? QString()
               : QUrl::fromLocalFile(m_selectedAlbum.coverPath).toString();
}

QString AppController::selectedAlbumMetaText() const {
    if (m_isViewingPhysicalCd) {
        return m_cdController.metaText();
    }
    if (m_selectedAlbum.id <= 0) {
        return {};
    }
    QStringList parts;
    if (m_selectedAlbum.year > 0) {
        parts << QString::number(m_selectedAlbum.year);
    }
    parts << QStringLiteral("%1 首曲目").arg(m_selectedAlbum.trackCount);
    const std::int64_t mins = (m_selectedAlbum.totalDurationMs + 30000) / 60000;
    if (mins > 0) {
        parts << QStringLiteral("%1 分钟").arg(mins);
    }
    return parts.join(QStringLiteral("  ·  "));
}

QString AppController::selectedAccentColor() const {
    if (m_isViewingPhysicalCd) return m_cdController.accentColor();
    if (m_selectedAlbum.id > 0 && !m_selectedAlbum.accentColor.isEmpty()) return m_selectedAlbum.accentColor;
    return QStringLiteral("#6E9CE2");
}

QString AppController::selectedSecondaryColor() const {
    if (m_isViewingPhysicalCd) return m_cdController.secondaryColor();
    if (m_selectedAlbum.id > 0 && !m_selectedAlbum.secondaryColor.isEmpty()) return m_selectedAlbum.secondaryColor;
    return selectedAccentColor();
}

QString AppController::selectedHighlightColor() const {
    if (m_isViewingPhysicalCd) return m_cdController.highlightColor();
    if (m_selectedAlbum.id > 0 && !m_selectedAlbum.highlightColor.isEmpty()) return m_selectedAlbum.highlightColor;
    return QStringLiteral("#A9CCF5");
}

QString AppController::selectedAmbientColor() const {
    if (m_isViewingPhysicalCd) return m_cdController.ambientColor();
    if (m_selectedAlbum.id > 0 && !m_selectedAlbum.ambientColor.isEmpty()) return m_selectedAlbum.ambientColor;
    return QStringLiteral("#151B26");
}

QString AppController::playingCoverUrl() const {
    if (m_isPlayingPhysicalCd && m_cdController.hasDisc()) {
        return m_cdController.coverUrl();
    }
    return m_playingAlbum.coverPath.isEmpty()
               ? QString()
               : QUrl::fromLocalFile(m_playingAlbum.coverPath).toString();
}

QString AppController::playingQualityBadge() const {
    if (m_playingTrack.id == 0) {
        return {};
    }
    if (m_playingTrack.sampleRate > 0 && m_playingTrack.bitDepth > 0 &&
        m_playingTrack.codec != QStringLiteral("MP3")) {
        const double khz = static_cast<double>(m_playingTrack.sampleRate) / 1000.0;
        return QStringLiteral("%1 · %2-bit / %3 kHz")
            .arg(m_playingTrack.codec)
            .arg(m_playingTrack.bitDepth)
            .arg(khz, 0, 'f', (m_playingTrack.sampleRate % 1000 == 0) ? 0 : 1);
    }
    return m_playingTrack.codec;
}

QString AppController::playingAccentColor() const {
    if (m_playingAlbum.id != 0 && !m_playingAlbum.accentColor.isEmpty()) return m_playingAlbum.accentColor;
    return QStringLiteral("#5A8AC6");
}

QString AppController::playingSecondaryColor() const {
    if (m_playingAlbum.id != 0 && !m_playingAlbum.secondaryColor.isEmpty()) return m_playingAlbum.secondaryColor;
    return QStringLiteral("#6E65B8");
}

QString AppController::playingHighlightColor() const {
    if (m_playingAlbum.id != 0 && !m_playingAlbum.highlightColor.isEmpty()) return m_playingAlbum.highlightColor;
    return QStringLiteral("#9DC4F2");
}

QString AppController::playingAmbientColor() const {
    if (m_playingAlbum.id != 0 && !m_playingAlbum.ambientColor.isEmpty()) return m_playingAlbum.ambientColor;
    return QStringLiteral("#161D2B");
}

void AppController::setVolume(double v) {
    const double clamped = std::clamp(v, 0.0, 1.0);
    if (clamped > 0.001 && m_audioEngine.isMuted()) {
        m_audioEngine.setMuted(false);
    }
    m_audioEngine.setVolume(clamped);
    emit volumeChanged();
}

void AppController::toggleMute() {
    m_audioEngine.toggleMute();
    emit volumeChanged();
}

void AppController::setDesktopLyricEnabled(bool enabled) {
    if (m_uiPrefs.desktopLyricEnabled == enabled) return;
    m_uiPrefs.desktopLyricEnabled = enabled;
    emit uiPreferencesChanged();
    scheduleSaveUiPreferences();
}

void AppController::setDesktopLyricLocked(bool locked) {
    if (m_uiPrefs.desktopLyricLocked == locked) return;
    m_uiPrefs.desktopLyricLocked = locked;
    emit uiPreferencesChanged();
    scheduleSaveUiPreferences();
}

void AppController::setDesktopLyricWidth(int width) {
    const int clamped = std::clamp(width, 360, 1600);
    if (m_uiPrefs.desktopLyricWidth == clamped) return;
    m_uiPrefs.desktopLyricWidth = clamped;
    emit uiPreferencesChanged();
    scheduleSaveUiPreferences();
}

void AppController::setDesktopLyricFontSize(int size) {
    const int clamped = std::clamp(size, 16, 48);
    if (m_uiPrefs.desktopLyricFontSize == clamped) return;
    m_uiPrefs.desktopLyricFontSize = clamped;
    emit uiPreferencesChanged();
    scheduleSaveUiPreferences();
}

void AppController::setShowTranslation(bool show) {
    if (m_uiPrefs.showTranslation == show) return;
    m_uiPrefs.showTranslation = show;
    emit uiPreferencesChanged();
    scheduleSaveUiPreferences();
}

void AppController::setShowRomaji(bool show) {
    if (m_uiPrefs.showRomaji == show) return;
    m_uiPrefs.showRomaji = show;
    emit uiPreferencesChanged();
    scheduleSaveUiPreferences();
}

void AppController::setAlbumViewMode(const QString& mode) {
    const QString normalized = (mode == QStringLiteral("grid")) ? QStringLiteral("grid") : QStringLiteral("shelf");
    if (m_uiPrefs.albumViewMode == normalized) return;
    m_uiPrefs.albumViewMode = normalized;
    emit uiPreferencesChanged();
    scheduleSaveUiPreferences();
}

void AppController::setDetailTrackLayout(const QString& layout) {
    const QString normalized = (layout == QStringLiteral("flat")) ? QStringLiteral("flat") : QStringLiteral("arc");
    if (m_uiPrefs.detailTrackLayout == normalized) return;
    m_uiPrefs.detailTrackLayout = normalized;
    emit uiPreferencesChanged();
    scheduleSaveUiPreferences();
}

void AppController::setThemeId(const QString& themeId) {
    QString normalized = QStringLiteral("classic");
    if (themeId == QStringLiteral("walnut") || themeId == QStringLiteral("gallery") ||
        themeId == QStringLiteral("christmas") || themeId == QStringLiteral("halloween") ||
        themeId == QStringLiteral("sakura") || themeId == QStringLiteral("ocean")) {
        normalized = themeId;
    }
    if (m_uiPrefs.themeId == normalized) return;
    m_uiPrefs.themeId = normalized;
    emit uiPreferencesChanged();
    scheduleSaveUiPreferences();
}

void AppController::setLyricBlurEnabled(bool enabled) {
    if (m_uiPrefs.lyricBlurEnabled == enabled) return;
    m_uiPrefs.lyricBlurEnabled = enabled;
    emit uiPreferencesChanged();
    scheduleSaveUiPreferences();
}

void AppController::setWriteTagsToFiles(bool enabled) {
    if (m_uiPrefs.writeTagsToFiles == enabled) return;
    m_uiPrefs.writeTagsToFiles = enabled;
    emit uiPreferencesChanged();
    scheduleSaveUiPreferences();
}

void AppController::setLyricChineseMode(const QString& mode) {
    QString normalized = mode.trimmed().toLower();
    if (normalized != QStringLiteral("simplified") && normalized != QStringLiteral("traditional")) {
        normalized = QStringLiteral("original");
    }
    if (m_uiPrefs.lyricChineseMode == normalized) return;
    m_uiPrefs.lyricChineseMode = normalized;
    m_lyricModel.setChineseMode(normalized);
    emit uiPreferencesChanged();
    scheduleSaveUiPreferences();
}

void AppController::saveDesktopLyricGeometry(int x, int y, int width) {
    const int clampedW = std::clamp(width, 360, 1600);
    if (m_uiPrefs.desktopLyricX == x && m_uiPrefs.desktopLyricY == y && m_uiPrefs.desktopLyricWidth == clampedW) {
        return;
    }
    m_uiPrefs.desktopLyricX = x;
    m_uiPrefs.desktopLyricY = y;
    m_uiPrefs.desktopLyricWidth = clampedW;
    emit uiPreferencesChanged();
    scheduleSaveUiPreferences();
}

void AppController::scheduleSaveUiPreferences() {
    m_prefsSaveTimer.start();
}

void AppController::importFolder(const QUrl& folderUrl) {
    const QString path = folderUrl.isLocalFile() ? folderUrl.toLocalFile() : folderUrl.toString();
    importFolderPath(path);
}

void AppController::importFolderPath(const QString& folderPath) {
    if (m_scanner && !folderPath.isEmpty()) {
        m_scanner->scanFolderAsync(folderPath);
    }
}

void AppController::rescanLibrary() {
    if (!m_db || !m_scanner) {
        return;
    }
    const QStringList folders = m_db->loadLibraryFolders();
    if (folders.isEmpty()) {
        return;
    }
    m_pendingRescanFolders = folders.mid(1);
    m_scanner->scanFolderAsync(folders.first());
}

void AppController::openAlbum(qint64 albumId) {
    if (albumId == CdController::kVirtualCdAlbumId) {
        openPhysicalCd();
        return;
    }
    if (!m_db || albumId <= 0) {
        return;
    }
    m_isViewingPhysicalCd = false;
    m_selectedAlbum = m_db->loadAlbumById(albumId);
    const auto tracks = m_db->loadTracksForAlbum(albumId);

    QVariantList discNums;
    bool multiDisc = false;
    int firstDisc = tracks.isEmpty() ? 1 : tracks.first().discNumber;
    for (const auto& t : tracks) {
        if (!discNums.contains(t.discNumber)) {
            discNums.push_back(t.discNumber);
        }
        if (t.discNumber > 1 || t.discNumber != firstDisc) {
            multiDisc = true;
        }
    }
    m_selectedHasMultipleDiscs = multiDisc;
    m_selectedDiscNumbers = discNums;

    m_trackModel.setTracks(tracks);
    m_trackModel.setActiveTrackId(m_playingTrack.id);
    emit selectedAlbumChanged();
    emit selectedThemeChanged();

    // Reuse booklet pages if the selected album is already the playing album
    if (m_selectedAlbum.id == m_playingAlbum.id && !m_playingBookletPages.isEmpty()) {
        m_selectedBookletPages = m_playingBookletPages;
        emit selectedBookletChanged();
    } else {
        m_selectedBookletPages.clear();
        emit selectedBookletChanged();
        scanBookletAsync(m_selectedAlbum, false);
    }
}

void AppController::openPhysicalCd() {
    if (!m_cdController.hasDisc()) {
        return;
    }
    m_isViewingPhysicalCd = true;
    m_selectedAlbum = {};
    m_selectedHasMultipleDiscs = false;
    m_selectedDiscNumbers = {1};
    m_selectedBookletPages.clear();
    m_selectedBookletToken.fetch_add(1, std::memory_order_acq_rel);
    m_cdController.setActivePlayingTrackId(m_isPlayingPhysicalCd ? m_playingTrack.id : 0);
    emit selectedAlbumChanged();
    emit selectedThemeChanged();
    emit selectedBookletChanged();
}

void AppController::closeAlbum() {
    if (!m_isViewingPhysicalCd && m_selectedAlbum.id == 0) {
        return;
    }
    m_isViewingPhysicalCd = false;
    m_selectedAlbum = {};
    m_selectedHasMultipleDiscs = false;
    m_selectedDiscNumbers.clear();
    m_selectedBookletPages.clear();
    m_selectedBookletToken.fetch_add(1, std::memory_order_acq_rel);
    m_trackModel.setTracks({});
    emit selectedAlbumChanged();
    emit selectedThemeChanged();
    emit selectedBookletChanged();
}

void AppController::openPlayingAlbum() {
    if (m_isPlayingPhysicalCd) {
        openPhysicalCd();
    } else if (m_playingAlbum.id > 0) {
        openAlbum(static_cast<qint64>(m_playingAlbum.id));
    }
}

void AppController::playAlbumFromStart(qint64 albumId) {
    if (albumId == CdController::kVirtualCdAlbumId) {
        playPhysicalCdFromStart();
        return;
    }
    playAlbumAtTrack(albumId, 0);
}

void AppController::playAlbumAtTrack(qint64 albumId, int trackIndex) {
    if (albumId == CdController::kVirtualCdAlbumId) {
        playPhysicalCdAtTrack(trackIndex);
        return;
    }
    if (!m_db || albumId <= 0) {
        return;
    }
    const auto album = m_db->loadAlbumById(albumId);
    const auto tracks = m_db->loadTracksForAlbum(albumId);
    if (album.id <= 0 || tracks.isEmpty()) {
        return;
    }

    const bool albumChanged = (m_isPlayingPhysicalCd || m_playingAlbum.id != album.id);
    m_isPlayingPhysicalCd = false;
    m_cdController.setActivePlayingTrackId(0);
    m_playingAlbum = album;
    if (m_audioEngine.loadAlbumQueue(tracks, trackIndex, 0, true)) {
        // loadAlbumQueue already emits currentTrackChanged -> syncCurrentTrackFromEngine
        emit playingThemeChanged();
        if (albumChanged) {
            if (!m_isViewingPhysicalCd && m_selectedAlbum.id == m_playingAlbum.id && !m_selectedBookletPages.isEmpty()) {
                m_playingBookletPages = m_selectedBookletPages;
                emit playingBookletChanged();
            } else {
                m_playingBookletPages.clear();
                emit playingBookletChanged();
                scanBookletAsync(m_playingAlbum, true);
            }
        }
        saveSessionNow();
    }
}

void AppController::playPhysicalCdFromStart() {
    playPhysicalCdAtTrack(0);
}

void AppController::playPhysicalCdAtTrack(int trackIndex) {
    if (!m_cdController.hasDisc()) {
        return;
    }
    const auto tracks = m_cdController.buildVirtualTracks();
    if (tracks.isEmpty()) {
        return;
    }
    m_isPlayingPhysicalCd = true;
    m_playingAlbum = m_cdController.buildVirtualAlbumInfo();
    m_playingBookletPages.clear();
    emit playingBookletChanged();

    if (m_audioEngine.loadAlbumQueue(tracks, trackIndex, 0, true)) {
        // loadAlbumQueue already emits currentTrackChanged -> syncCurrentTrackFromEngine
        emit playingThemeChanged();
    }
}

void AppController::togglePlayPause() {
    if (!hasActivePlayback()) {
        if (m_isViewingPhysicalCd) {
            playPhysicalCdFromStart();
        } else if (m_selectedAlbum.id > 0) {
            playAlbumFromStart(static_cast<qint64>(m_selectedAlbum.id));
        }
        return;
    }
    m_audioEngine.togglePlayPause();
}

void AppController::nextTrack() {
    m_audioEngine.nextTrack();
}

void AppController::previousTrack() {
    m_audioEngine.previousTrack();
}

void AppController::seekMs(qint64 positionMs) {
    if (m_audioEngine.seekMs(positionMs)) {
        m_lyricModel.updatePlaybackPosition(m_audioEngine.interpolatedPositionMs());
        saveSessionNow();
    }
}

void AppController::seekRelativeMs(qint64 deltaMs) {
    if (!hasActivePlayback()) return;
    const qint64 target = std::clamp<qint64>(m_positionMs + deltaMs, 0, std::max<qint64>(0, m_durationMs));
    seekMs(target);
}

void AppController::toggleAlbumFavorite(qint64 albumId) {
    if (!m_db || albumId <= 0) {
        return;
    }
    const auto album = m_db->loadAlbumById(albumId);
    if (album.id <= 0) {
        return;
    }
    const bool nextFav = !album.isFavorite;
    if (m_db->setAlbumFavorite(albumId, nextFav)) {
        m_albumModel.updateAlbumFavorite(albumId, nextFav);
        if (m_selectedAlbum.id == albumId) {
            m_selectedAlbum.isFavorite = nextFav;
            emit selectedAlbumChanged();
        }
        if (m_playingAlbum.id == albumId) {
            m_playingAlbum.isFavorite = nextFav;
        }
    }
}

void AppController::toggleTrackLoved(qint64 trackId) {
    if (!m_db || trackId <= 0) {
        return;
    }
    bool currentLoved = false;
    bool found = false;
    for (const auto& t : m_trackModel.tracks()) {
        if (t.id == trackId) {
            currentLoved = t.isLoved;
            found = true;
            break;
        }
    }
    if (!found && m_playingTrack.id == trackId) {
        currentLoved = m_playingTrack.isLoved;
        found = true;
    }
    if (!found) {
        return;
    }

    const bool nextLoved = !currentLoved;
    if (m_db->setTrackLoved(trackId, nextLoved)) {
        m_trackModel.updateTrackLoved(trackId, nextLoved);
        if (m_playingTrack.id == trackId) {
            m_playingTrack.isLoved = nextLoved;
            emit playbackInfoChanged();
        }
    }
}

QString AppController::formatTime(qint64 ms) const {
    if (ms < 0) {
        ms = 0;
    }
    const qint64 totalSec = ms / 1000;
    const qint64 mins = totalSec / 60;
    const qint64 secs = totalSec % 60;
    return QStringLiteral("%1:%2").arg(mins).arg(secs, 2, 10, QLatin1Char('0'));
}

void AppController::syncLyricClock() {
    if (!hasActivePlayback()) {
        return;
    }
    m_lyricModel.updatePlaybackPosition(m_audioEngine.interpolatedPositionMs());
}

qint64 AppController::interpolatedPositionMs() const {
    return m_audioEngine.interpolatedPositionMs();
}

void AppController::adjustLyricOffset(int deltaMs) {
    if (m_playingTrack.id == 0) {
        return;
    }
    const int nextOffset = std::clamp(m_playingTrack.lyricOffsetMs + deltaMs, -15000, 15000);
    m_playingTrack.lyricOffsetMs = nextOffset;
    if (!m_isPlayingPhysicalCd && m_db && m_playingTrack.id > 0) {
        m_db->setTrackLyricOffset(m_playingTrack.id, nextOffset);
    }
    m_lyricModel.setUserOffsetMs(nextOffset);
}

void AppController::resetLyricOffset() {
    if (m_playingTrack.id == 0) {
        return;
    }
    m_playingTrack.lyricOffsetMs = 0;
    if (!m_isPlayingPhysicalCd && m_db && m_playingTrack.id > 0) {
        m_db->setTrackLyricOffset(m_playingTrack.id, 0);
    }
    m_lyricModel.setUserOffsetMs(0);
}

void AppController::refetchLyrics() {
    if (m_playingTrack.id == 0) {
        return;
    }
    m_playingTrack.lyricOverridePath.clear();
    if (!m_isPlayingPhysicalCd && m_db && m_playingTrack.id > 0) {
        m_db->setTrackLyricOverride(m_playingTrack.id, {});
    }
    requestLyricsForPlayingTrack(true);
}

void AppController::importLyricFile(const QUrl& fileUrl) {
    if (!m_lyricService || m_playingTrack.id == 0) {
        return;
    }
    const QString localPath = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
    if (localPath.isEmpty()) {
        return;
    }
    lyrics::LyricQuery q;
    q.trackId = m_playingTrack.id;
    q.title = m_playingTrack.title;
    q.artist = !m_playingTrack.artist.isEmpty() ? m_playingTrack.artist : m_playingAlbum.artist;
    q.album = m_playingAlbum.title;
    q.durationMs = m_durationMs > 0 ? m_durationMs : m_playingTrack.durationMs;
    q.filePath = m_isPlayingPhysicalCd ? QString() : m_playingTrack.filePath;
    m_pendingManualOverrideTrackId = m_playingTrack.id;
    m_lyricService->importLocalLyrics(q, localPath);
}

void AppController::searchLyricsOnline(const QString& query) {
    if (!m_lyricService || m_playingTrack.id == 0) {
        return;
    }
    lyrics::LyricQuery q;
    q.trackId = m_playingTrack.id;
    q.title = m_playingTrack.title;
    q.artist = !m_playingTrack.artist.isEmpty() ? m_playingTrack.artist : m_playingAlbum.artist;
    q.album = m_playingAlbum.title;
    q.durationMs = m_durationMs > 0 ? m_durationMs : m_playingTrack.durationMs;
    q.filePath = m_isPlayingPhysicalCd ? QString() : m_playingTrack.filePath;
    m_lyricModel.setCandidateSearching(true, QStringLiteral("正在并发检索网易云 / 酷狗 / QQ 音乐 / LRCLIB..."));
    m_lyricService->searchCandidates(q, query.trimmed());
}

void AppController::selectLyricCandidate(int index) {
    if (!m_lyricService || m_playingTrack.id == 0) {
        return;
    }
    const lyrics::LyricCandidate cand = m_lyricModel.candidateAt(index);
    if (cand.id.isEmpty() && cand.cachedSyncedText.isEmpty()) {
        return;
    }
    lyrics::LyricQuery q;
    q.trackId = m_playingTrack.id;
    q.title = m_playingTrack.title;
    q.artist = !m_playingTrack.artist.isEmpty() ? m_playingTrack.artist : m_playingAlbum.artist;
    q.album = m_playingAlbum.title;
    q.durationMs = m_durationMs > 0 ? m_durationMs : m_playingTrack.durationMs;
    q.filePath = m_isPlayingPhysicalCd ? QString() : m_playingTrack.filePath;
    m_pendingManualOverrideTrackId = m_playingTrack.id;
    m_lyricService->selectManualCandidate(q, cand);
}

void AppController::exportCurrentLyrics() {
    if (!m_lyricService || m_playingTrack.id == 0 || m_isPlayingPhysicalCd) {
        return;
    }
    lyrics::LyricQuery q;
    q.trackId = m_playingTrack.id;
    q.title = m_playingTrack.title;
    q.artist = !m_playingTrack.artist.isEmpty() ? m_playingTrack.artist : m_playingAlbum.artist;
    q.album = m_playingAlbum.title;
    q.durationMs = m_durationMs > 0 ? m_durationMs : m_playingTrack.durationMs;
    q.filePath = core::realAudioFilePath(m_playingTrack.filePath);
    m_lyricService->exportSidecarLyrics(q, m_lyricModel.sourcePath());
}

void AppController::reloadAlbumsFromDb() {
    if (!m_db) {
        return;
    }
    const auto albums = m_db->loadAllAlbums();
    m_albumModel.setAlbums(albums);
    backfillLegacyPalettesAsync(albums);
}

void AppController::backfillLegacyPalettesAsync(const QVector<core::AlbumInfo>& albums) {
    QVector<QPair<std::int64_t, QString>> pending;
    for (const auto& a : albums) {
        if (!a.coverPath.isEmpty() && (a.secondaryColor.isEmpty() || a.highlightColor.isEmpty())) {
            pending.push_back({a.id, a.coverPath});
        }
    }
    if (pending.isEmpty() || m_backfillingPalettes.exchange(true)) {
        return;
    }

    (void)QtConcurrent::run([this, pending = std::move(pending)]() {
        QVector<QPair<std::int64_t, core::AlbumPalette>> computed;
        computed.reserve(pending.size());
        for (const auto& item : pending) {
            computed.push_back({item.first, core::ColorExtractor::extractFromImage(item.second)});
        }

        QMetaObject::invokeMethod(this, [this, computed = std::move(computed)]() {
            if (m_db) {
                bool playingTouched = false;
                bool selectedTouched = false;
                for (const auto& item : computed) {
                    m_db->updateAlbumPalette(item.first, item.second);
                    if (m_playingAlbum.id == item.first) {
                        m_playingAlbum.accentColor = item.second.accentHex;
                        m_playingAlbum.secondaryColor = item.second.secondaryHex;
                        m_playingAlbum.highlightColor = item.second.highlightHex;
                        m_playingAlbum.ambientColor = item.second.ambientHex;
                        playingTouched = true;
                    }
                    if (m_selectedAlbum.id == item.first) {
                        m_selectedAlbum.accentColor = item.second.accentHex;
                        m_selectedAlbum.secondaryColor = item.second.secondaryHex;
                        m_selectedAlbum.highlightColor = item.second.highlightHex;
                        m_selectedAlbum.ambientColor = item.second.ambientHex;
                        selectedTouched = true;
                    }
                }
                if (playingTouched) emit playingThemeChanged();
                if (selectedTouched) emit selectedThemeChanged();
            }
            m_backfillingPalettes.store(false);
        }, Qt::QueuedConnection);
    });
}

void AppController::restoreLastSession() {
    if (!m_db) {
        return;
    }
    const core::PlaybackSnapshot snap = m_db->loadPlaybackSnapshot();
    setVolume(snap.volume);

    if (snap.albumId <= 0) {
        return;
    }

    const auto album = m_db->loadAlbumById(snap.albumId);
    const auto tracks = m_db->loadTracksForAlbum(snap.albumId);
    if (album.id <= 0 || tracks.isEmpty()) {
        return;
    }

    int startIndex = 0;
    for (int i = 0; i < tracks.size(); ++i) {
        if (tracks[i].id == snap.trackId) {
            startIndex = i;
            break;
        }
    }

    m_playingAlbum = album;
    if (m_audioEngine.loadAlbumQueue(tracks, startIndex, snap.positionMs, false)) {
        // loadAlbumQueue already emits currentTrackChanged -> syncCurrentTrackFromEngine
        m_positionMs = m_audioEngine.positionMs();
        m_durationMs = m_audioEngine.durationMs();
        emit positionChanged();
        emit playingThemeChanged();
        scanBookletAsync(m_playingAlbum, true);
    }
}

void AppController::syncCurrentTrackFromEngine(int trackIndex) {
    const auto& queue = m_audioEngine.queue();
    if (trackIndex < 0 || trackIndex >= queue.size()) {
        return;
    }

    m_playingTrack = queue[trackIndex];
    // Refresh loved state, per-track lyric offset & manual lyric override from SQLite
    if (!m_isPlayingPhysicalCd && m_db && m_playingAlbum.id > 0) {
        const auto freshTracks = m_db->loadTracksForAlbum(m_playingAlbum.id);
        for (const auto& t : freshTracks) {
            if (t.id == m_playingTrack.id) {
                m_playingTrack.isLoved = t.isLoved;
                m_playingTrack.lyricOffsetMs = t.lyricOffsetMs;
                m_playingTrack.lyricOverridePath = t.lyricOverridePath;
                break;
            }
        }
    }

    m_trackModel.setActiveTrackId(m_isPlayingPhysicalCd ? 0 : m_playingTrack.id);
    m_cdController.setActivePlayingTrackId(m_isPlayingPhysicalCd ? m_playingTrack.id : 0);
    m_durationMs = m_audioEngine.durationMs();
    m_positionMs = m_audioEngine.positionMs();

    m_pendingManualOverrideTrackId = 0;
    m_lyricModel.clear();
    m_lyricModel.clearCandidates();
    m_lyricModel.setUserOffsetMs(m_playingTrack.lyricOffsetMs);
    emit playbackInfoChanged();
    emit positionChanged();

    requestLyricsForPlayingTrack(false);
}

void AppController::requestLyricsForPlayingTrack(bool forceRefresh) {
    if (!m_lyricService || m_playingTrack.id == 0) {
        return;
    }
    lyrics::LyricQuery q;
    q.trackId = m_playingTrack.id;
    q.title = m_playingTrack.title;
    q.artist = !m_playingTrack.artist.isEmpty() ? m_playingTrack.artist : m_playingAlbum.artist;
    q.album = m_playingAlbum.title;
    q.durationMs = m_durationMs > 0 ? m_durationMs : m_playingTrack.durationMs;
    q.filePath = m_isPlayingPhysicalCd ? QString() : core::realAudioFilePath(m_playingTrack.filePath);
    q.overridePath = m_isPlayingPhysicalCd ? QString() : m_playingTrack.lyricOverridePath;
    m_lyricService->requestLyrics(q, forceRefresh);
}

void AppController::scanBookletAsync(const core::AlbumInfo& album, bool forPlaying) {
    if (album.id <= 0 || album.folderPath.isEmpty()) {
        return;
    }

    auto& tokenCounter = forPlaying ? m_playingBookletToken : m_selectedBookletToken;
    const std::uint64_t token = tokenCounter.fetch_add(1, std::memory_order_acq_rel) + 1;
    const QString folder = album.folderPath;
    const QString cover = album.coverPath;

    (void)QtConcurrent::run([this, token, folder, cover, forPlaying]() {
        const auto pages = core::BookletScanner::scanAlbumBooklet(folder, cover);
        const QVariantList variantPages = bookletToVariantList(pages);

        QMetaObject::invokeMethod(this, [this, token, forPlaying, variantPages]() {
            if (forPlaying) {
                if (m_playingBookletToken.load(std::memory_order_acquire) != token) return;
                m_playingBookletPages = variantPages;
                emit playingBookletChanged();
            } else {
                if (m_selectedBookletToken.load(std::memory_order_acquire) != token) return;
                m_selectedBookletPages = variantPages;
                emit selectedBookletChanged();
            }
        }, Qt::QueuedConnection);
    });
}

void AppController::saveSessionNow() {
    if (!m_db) {
        return;
    }
    // Only overwrite last_session when playing a persistent local library album
    if (!m_isPlayingPhysicalCd && m_playingAlbum.id > 0) {
        core::PlaybackSnapshot snap;
        snap.albumId = m_playingAlbum.id;
        snap.trackId = m_playingTrack.id;
        snap.positionMs = m_audioEngine.positionMs();
        snap.volume = m_audioEngine.volume();
        m_db->savePlaybackSnapshot(snap);
    }
    m_db->saveUiPreferences(m_uiPrefs);
}

} // namespace ui
