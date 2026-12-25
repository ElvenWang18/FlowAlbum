#pragma once

#include "audio/GaplessAudioEngine.h"
#include "core/LibraryDatabase.h"
#include "core/LibraryScanner.h"
#include "lyrics/LyricService.h"
#include "ui/AlbumListModel.h"
#include "ui/AudioOutputController.h"
#include "ui/CdController.h"
#include "ui/EqController.h"
#include "ui/LibraryMetadataController.h"
#include "ui/LyricModel.h"
#include "ui/TrackListModel.h"
#include "ui/WindowHelper.h"

#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include <atomic>
#include <cstdint>
#include <memory>

namespace ui {

class AppController : public QObject {
    Q_OBJECT

    // Models & Helpers
    Q_PROPERTY(AlbumListModel* albumModel READ albumModel CONSTANT)
    Q_PROPERTY(TrackListModel* trackModel READ trackModel CONSTANT)
    Q_PROPERTY(LyricModel* lyricModel READ lyricModel CONSTANT)
    Q_PROPERTY(EqController* eqController READ eqController CONSTANT)
    Q_PROPERTY(AudioOutputController* audioOutputController READ audioOutputController CONSTANT)
    Q_PROPERTY(CdController* cdController READ cdController CONSTANT)
    Q_PROPERTY(LibraryMetadataController* libraryMetaController READ libraryMetaController CONSTANT)
    Q_PROPERTY(WindowHelper* windowHelper READ windowHelper CONSTANT)

    // Library & scan state
    Q_PROPERTY(bool isScanning READ isScanning NOTIFY scanStateChanged)
    Q_PROPERTY(QString scanStatusText READ scanStatusText NOTIFY scanStateChanged)

    // Selected album (detail view — unified for both local albums and physical Audio CD)
    Q_PROPERTY(bool hasSelectedAlbum READ hasSelectedAlbum NOTIFY selectedAlbumChanged)
    Q_PROPERTY(bool isViewingPhysicalCd READ isViewingPhysicalCd NOTIFY selectedAlbumChanged)
    Q_PROPERTY(qint64 selectedAlbumId READ selectedAlbumId NOTIFY selectedAlbumChanged)
    Q_PROPERTY(QString selectedAlbumTitle READ selectedAlbumTitle NOTIFY selectedAlbumChanged)
    Q_PROPERTY(QString selectedAlbumArtist READ selectedAlbumArtist NOTIFY selectedAlbumChanged)
    Q_PROPERTY(int selectedAlbumYear READ selectedAlbumYear NOTIFY selectedAlbumChanged)
    Q_PROPERTY(QString selectedAlbumCoverUrl READ selectedAlbumCoverUrl NOTIFY selectedAlbumChanged)
    Q_PROPERTY(bool selectedAlbumFavorite READ selectedAlbumFavorite NOTIFY selectedAlbumChanged)
    Q_PROPERTY(QString selectedAlbumMetaText READ selectedAlbumMetaText NOTIFY selectedAlbumChanged)
    Q_PROPERTY(bool selectedAlbumHasMultipleDiscs READ selectedAlbumHasMultipleDiscs NOTIFY selectedAlbumChanged)
    Q_PROPERTY(QVariantList selectedDiscNumbers READ selectedDiscNumbers NOTIFY selectedAlbumChanged)

    // Browsing theme (isolated for AlbumDetailView to prevent cross-album color bleed)
    Q_PROPERTY(QString selectedAccentColor READ selectedAccentColor NOTIFY selectedThemeChanged)
    Q_PROPERTY(QString selectedSecondaryColor READ selectedSecondaryColor NOTIFY selectedThemeChanged)
    Q_PROPERTY(QString selectedHighlightColor READ selectedHighlightColor NOTIFY selectedThemeChanged)
    Q_PROPERTY(QString selectedAmbientColor READ selectedAmbientColor NOTIFY selectedThemeChanged)

    // Booklet scan results for selected & playing albums
    Q_PROPERTY(QVariantList selectedBookletPages READ selectedBookletPages NOTIFY selectedBookletChanged)
    Q_PROPERTY(int selectedBookletCount READ selectedBookletCount NOTIFY selectedBookletChanged)
    Q_PROPERTY(QVariantList playingBookletPages READ playingBookletPages NOTIFY playingBookletChanged)
    Q_PROPERTY(int playingBookletCount READ playingBookletCount NOTIFY playingBookletChanged)

    // Active playback state
    Q_PROPERTY(bool hasActivePlayback READ hasActivePlayback NOTIFY playbackInfoChanged)
    Q_PROPERTY(bool isPlayingPhysicalCd READ isPlayingPhysicalCd NOTIFY playbackInfoChanged)
    Q_PROPERTY(bool isPlaying READ isPlaying NOTIFY playbackStateChanged)
    Q_PROPERTY(qint64 playingAlbumId READ playingAlbumId NOTIFY playbackInfoChanged)
    Q_PROPERTY(qint64 playingTrackId READ playingTrackId NOTIFY playbackInfoChanged)
    Q_PROPERTY(QString playingTrackTitle READ playingTrackTitle NOTIFY playbackInfoChanged)
    Q_PROPERTY(QString playingTrackArtist READ playingTrackArtist NOTIFY playbackInfoChanged)
    Q_PROPERTY(QString playingAlbumTitle READ playingAlbumTitle NOTIFY playbackInfoChanged)
    Q_PROPERTY(QString playingCoverUrl READ playingCoverUrl NOTIFY playbackInfoChanged)
    Q_PROPERTY(QString playingQualityBadge READ playingQualityBadge NOTIFY playbackInfoChanged)
    Q_PROPERTY(bool playingTrackLoved READ playingTrackLoved NOTIFY playbackInfoChanged)
    Q_PROPERTY(bool canGoPrevious READ canGoPrevious NOTIFY playbackInfoChanged)
    Q_PROPERTY(bool canGoNext READ canGoNext NOTIFY playbackInfoChanged)
    Q_PROPERTY(qint64 positionMs READ positionMs NOTIFY positionChanged)
    Q_PROPERTY(qint64 durationMs READ durationMs NOTIFY positionChanged)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool isMuted READ isMuted NOTIFY volumeChanged)

    // Playing theme (4-color palette driving FluidBackdrop, PlayerBar, NowPlayingOverlay)
    Q_PROPERTY(QString playingAccentColor READ playingAccentColor NOTIFY playingThemeChanged)
    Q_PROPERTY(QString playingSecondaryColor READ playingSecondaryColor NOTIFY playingThemeChanged)
    Q_PROPERTY(QString playingHighlightColor READ playingHighlightColor NOTIFY playingThemeChanged)
    Q_PROPERTY(QString playingAmbientColor READ playingAmbientColor NOTIFY playingThemeChanged)

    // Compatibility aliases
    Q_PROPERTY(QString themeAccentColor READ playingAccentColor NOTIFY playingThemeChanged)
    Q_PROPERTY(QString themeAmbientColor READ playingAmbientColor NOTIFY playingThemeChanged)

    // Persisted UI preferences (desktop lyrics + translation/romaji toggles)
    Q_PROPERTY(bool desktopLyricEnabled READ desktopLyricEnabled WRITE setDesktopLyricEnabled NOTIFY uiPreferencesChanged)
    Q_PROPERTY(bool desktopLyricLocked READ desktopLyricLocked WRITE setDesktopLyricLocked NOTIFY uiPreferencesChanged)
    Q_PROPERTY(int desktopLyricX READ desktopLyricX NOTIFY uiPreferencesChanged)
    Q_PROPERTY(int desktopLyricY READ desktopLyricY NOTIFY uiPreferencesChanged)
    Q_PROPERTY(int desktopLyricWidth READ desktopLyricWidth WRITE setDesktopLyricWidth NOTIFY uiPreferencesChanged)
    Q_PROPERTY(int desktopLyricFontSize READ desktopLyricFontSize WRITE setDesktopLyricFontSize NOTIFY uiPreferencesChanged)
    Q_PROPERTY(bool showTranslation READ showTranslation WRITE setShowTranslation NOTIFY uiPreferencesChanged)
    Q_PROPERTY(bool showRomaji READ showRomaji WRITE setShowRomaji NOTIFY uiPreferencesChanged)
    Q_PROPERTY(QString albumViewMode READ albumViewMode WRITE setAlbumViewMode NOTIFY uiPreferencesChanged)
    Q_PROPERTY(QString detailTrackLayout READ detailTrackLayout WRITE setDetailTrackLayout NOTIFY uiPreferencesChanged)
    Q_PROPERTY(QString themeId READ themeId WRITE setThemeId NOTIFY uiPreferencesChanged)
    Q_PROPERTY(bool lyricBlurEnabled READ lyricBlurEnabled WRITE setLyricBlurEnabled NOTIFY uiPreferencesChanged)
    Q_PROPERTY(bool writeTagsToFiles READ writeTagsToFiles WRITE setWriteTagsToFiles NOTIFY uiPreferencesChanged)
    Q_PROPERTY(QString lyricChineseMode READ lyricChineseMode WRITE setLyricChineseMode NOTIFY uiPreferencesChanged)

public:
    explicit AppController(QObject* parent = nullptr);
    ~AppController() override;

    bool initialize(const QString& dataDirOverride = {});

    AlbumListModel* albumModel() { return &m_albumModel; }
    TrackListModel* trackModel() { return &m_trackModel; }
    LyricModel* lyricModel() { return &m_lyricModel; }
    EqController* eqController() { return &m_eqController; }
    AudioOutputController* audioOutputController() { return &m_audioOutputController; }
    CdController* cdController() { return &m_cdController; }
    LibraryMetadataController* libraryMetaController() { return &m_libraryMetaController; }
    WindowHelper* windowHelper() { return &m_windowHelper; }

    bool isScanning() const { return m_isScanning; }
    QString scanStatusText() const { return m_scanStatusText; }

    bool hasSelectedAlbum() const { return m_isViewingPhysicalCd || m_selectedAlbum.id > 0; }
    bool isViewingPhysicalCd() const { return m_isViewingPhysicalCd; }
    qint64 selectedAlbumId() const { return m_isViewingPhysicalCd ? CdController::kVirtualCdAlbumId : static_cast<qint64>(m_selectedAlbum.id); }
    QString selectedAlbumTitle() const;
    QString selectedAlbumArtist() const;
    int selectedAlbumYear() const;
    QString selectedAlbumCoverUrl() const;
    bool selectedAlbumFavorite() const { return !m_isViewingPhysicalCd && m_selectedAlbum.isFavorite; }
    QString selectedAlbumMetaText() const;
    bool selectedAlbumHasMultipleDiscs() const { return !m_isViewingPhysicalCd && m_selectedHasMultipleDiscs; }
    QVariantList selectedDiscNumbers() const { return m_selectedDiscNumbers; }

    QString selectedAccentColor() const;
    QString selectedSecondaryColor() const;
    QString selectedHighlightColor() const;
    QString selectedAmbientColor() const;

    QVariantList selectedBookletPages() const { return m_selectedBookletPages; }
    int selectedBookletCount() const { return static_cast<int>(m_selectedBookletPages.size()); }
    QVariantList playingBookletPages() const { return m_playingBookletPages; }
    int playingBookletCount() const { return static_cast<int>(m_playingBookletPages.size()); }

    bool hasActivePlayback() const { return m_playingTrack.id != 0; }
    bool isPlayingPhysicalCd() const { return m_isPlayingPhysicalCd; }
    bool isPlaying() const { return m_audioEngine.isPlaying(); }
    qint64 playingAlbumId() const { return static_cast<qint64>(m_playingAlbum.id); }
    qint64 playingTrackId() const { return static_cast<qint64>(m_playingTrack.id); }
    QString playingTrackTitle() const { return m_playingTrack.title; }
    QString playingTrackArtist() const { return m_playingTrack.artist; }
    QString playingAlbumTitle() const { return m_playingAlbum.title; }
    QString playingCoverUrl() const;
    QString playingQualityBadge() const;
    bool playingTrackLoved() const { return m_playingTrack.isLoved; }
    bool canGoPrevious() const { return m_audioEngine.canGoPrevious(); }
    bool canGoNext() const { return m_audioEngine.canGoNext(); }
    qint64 positionMs() const { return m_positionMs; }
    qint64 durationMs() const { return m_durationMs; }
    double volume() const { return m_audioEngine.volume(); }
    void setVolume(double v);
    bool isMuted() const { return m_audioEngine.isMuted(); }

    QString playingAccentColor() const;
    QString playingSecondaryColor() const;
    QString playingHighlightColor() const;
    QString playingAmbientColor() const;

    bool desktopLyricEnabled() const { return m_uiPrefs.desktopLyricEnabled; }
    void setDesktopLyricEnabled(bool enabled);
    bool desktopLyricLocked() const { return m_uiPrefs.desktopLyricLocked; }
    void setDesktopLyricLocked(bool locked);
    int desktopLyricX() const { return m_uiPrefs.desktopLyricX; }
    int desktopLyricY() const { return m_uiPrefs.desktopLyricY; }
    int desktopLyricWidth() const { return m_uiPrefs.desktopLyricWidth; }
    void setDesktopLyricWidth(int width);
    int desktopLyricFontSize() const { return m_uiPrefs.desktopLyricFontSize; }
    void setDesktopLyricFontSize(int size);
    bool showTranslation() const { return m_uiPrefs.showTranslation; }
    void setShowTranslation(bool show);
    bool showRomaji() const { return m_uiPrefs.showRomaji; }
    void setShowRomaji(bool show);
    QString albumViewMode() const { return m_uiPrefs.albumViewMode; }
    void setAlbumViewMode(const QString& mode);
    QString detailTrackLayout() const { return m_uiPrefs.detailTrackLayout; }
    void setDetailTrackLayout(const QString& layout);
    QString themeId() const { return m_uiPrefs.themeId; }
    void setThemeId(const QString& themeId);
    bool lyricBlurEnabled() const { return m_uiPrefs.lyricBlurEnabled; }
    void setLyricBlurEnabled(bool enabled);
    bool writeTagsToFiles() const { return m_uiPrefs.writeTagsToFiles; }
    void setWriteTagsToFiles(bool enabled);
    QString lyricChineseMode() const { return m_uiPrefs.lyricChineseMode; }
    void setLyricChineseMode(const QString& mode);

    Q_INVOKABLE void importFolder(const QUrl& folderUrl);
    Q_INVOKABLE void importFolderPath(const QString& folderPath);
    Q_INVOKABLE void rescanLibrary();

    Q_INVOKABLE void openAlbum(qint64 albumId);
    Q_INVOKABLE void openPhysicalCd();
    Q_INVOKABLE void closeAlbum();
    Q_INVOKABLE void openPlayingAlbum();

    Q_INVOKABLE void playAlbumFromStart(qint64 albumId);
    Q_INVOKABLE void playAlbumAtTrack(qint64 albumId, int trackIndex);
    Q_INVOKABLE void playPhysicalCdFromStart();
    Q_INVOKABLE void playPhysicalCdAtTrack(int trackIndex);
    Q_INVOKABLE void togglePlayPause();
    Q_INVOKABLE void nextTrack();
    Q_INVOKABLE void previousTrack();
    Q_INVOKABLE void seekMs(qint64 positionMs);
    Q_INVOKABLE void seekRelativeMs(qint64 deltaMs);
    Q_INVOKABLE void toggleMute();

    Q_INVOKABLE void toggleAlbumFavorite(qint64 albumId);
    Q_INVOKABLE void toggleTrackLoved(qint64 trackId);
    Q_INVOKABLE QString formatTime(qint64 ms) const;

    // 60 fps lyric synchronization & lyric user tools
    Q_INVOKABLE void syncLyricClock();
    Q_INVOKABLE qint64 interpolatedPositionMs() const;
    Q_INVOKABLE void adjustLyricOffset(int deltaMs);
    Q_INVOKABLE void resetLyricOffset();
    Q_INVOKABLE void refetchLyrics();
    Q_INVOKABLE void importLyricFile(const QUrl& fileUrl);
    Q_INVOKABLE void searchLyricsOnline(const QString& query);
    Q_INVOKABLE void selectLyricCandidate(int index);
    Q_INVOKABLE void exportCurrentLyrics();

    Q_INVOKABLE void saveDesktopLyricGeometry(int x, int y, int width);

    void saveSessionNow();

signals:
    void scanStateChanged();
    void selectedAlbumChanged();
    void selectedThemeChanged();
    void selectedBookletChanged();
    void playingBookletChanged();
    void playbackInfoChanged();
    void playbackStateChanged();
    void positionChanged();
    void volumeChanged();
    void playingThemeChanged();
    void uiPreferencesChanged();

private:
    void reloadAlbumsFromDb();
    void backfillLegacyPalettesAsync(const QVector<core::AlbumInfo>& albums);
    void restoreLastSession();
    void syncCurrentTrackFromEngine(int trackIndex);
    void requestLyricsForPlayingTrack(bool forceRefresh = false);
    void scanBookletAsync(const core::AlbumInfo& album, bool forPlaying);
    void scheduleSaveUiPreferences();

    std::unique_ptr<core::LibraryDatabase> m_db;
    std::unique_ptr<core::LibraryScanner> m_scanner;
    std::unique_ptr<lyrics::LyricService> m_lyricService;
    audio::GaplessAudioEngine m_audioEngine;

    AlbumListModel m_albumModel;
    TrackListModel m_trackModel;
    LyricModel m_lyricModel;
    EqController m_eqController{m_audioEngine, this};
    AudioOutputController m_audioOutputController{m_audioEngine, this};
    CdController m_cdController{m_audioEngine, this};
    LibraryMetadataController m_libraryMetaController{this};
    WindowHelper m_windowHelper;

    core::AlbumInfo m_selectedAlbum;
    bool m_isViewingPhysicalCd = false;
    bool m_selectedHasMultipleDiscs = false;
    QVariantList m_selectedDiscNumbers;
    core::AlbumInfo m_playingAlbum;
    core::TrackInfo m_playingTrack;
    bool m_isPlayingPhysicalCd = false;
    core::UiPreferences m_uiPrefs;

    QVariantList m_selectedBookletPages;
    QVariantList m_playingBookletPages;
    std::atomic<std::uint64_t> m_selectedBookletToken{0};
    std::atomic<std::uint64_t> m_playingBookletToken{0};
    std::atomic<bool> m_backfillingPalettes{false};

    bool m_isScanning = false;
    QString m_scanStatusText;
    QStringList m_pendingRescanFolders;
    qint64 m_pendingManualOverrideTrackId = 0;
    qint64 m_positionMs = 0;
    qint64 m_durationMs = 0;

    QTimer m_sessionSaveTimer;
    QTimer m_prefsSaveTimer;
};

} // namespace ui
