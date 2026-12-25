#pragma once

#include "audio/GaplessAudioEngine.h"
#include "cd/CdDriveMonitor.h"
#include "cd/CdDriveScheduler.h"
#include "cd/CdMetadataLookup.h"
#include "cd/CdRipper.h"
#include "cd/CdTypes.h"
#include "core/LibraryDatabase.h"
#include "core/Types.h"
#include "ui/CdTrackListModel.h"

#include <QObject>
#include <QUrl>
#include <QVariantList>

#include <memory>

namespace ui {

// High-level QML controller for physical Audio CD insertion, metadata resolution,
// direct gapless playback, one-click / listen-and-rip lossless archiving, and safe ejection.
class CdController : public QObject {
    Q_OBJECT

    Q_PROPERTY(CdTrackListModel* trackModel READ trackModel CONSTANT)
    Q_PROPERTY(bool hasDisc READ hasDisc NOTIFY discStateChanged)
    Q_PROPERTY(bool isEjecting READ isEjecting NOTIFY discStateChanged)
    Q_PROPERTY(int insertSequence READ insertSequence NOTIFY discStateChanged)
    Q_PROPERTY(QString driveLetter READ driveLetter NOTIFY discStateChanged)
    Q_PROPERTY(QString driveModel READ driveModel NOTIFY discStateChanged)
    Q_PROPERTY(QString discId READ discId NOTIFY discStateChanged)
    Q_PROPERTY(bool isEnhancedCd READ isEnhancedCd NOTIFY discStateChanged)

    Q_PROPERTY(bool isLoadingMetadata READ isLoadingMetadata NOTIFY metadataChanged)
    Q_PROPERTY(QString metadataStatusText READ metadataStatusText NOTIFY metadataChanged)
    Q_PROPERTY(QString albumTitle READ albumTitle NOTIFY metadataChanged)
    Q_PROPERTY(QString albumArtist READ albumArtist NOTIFY metadataChanged)
    Q_PROPERTY(int albumYear READ albumYear NOTIFY metadataChanged)
    Q_PROPERTY(int discNumber READ discNumber NOTIFY metadataChanged)
    Q_PROPERTY(int discTotal READ discTotal NOTIFY metadataChanged)
    Q_PROPERTY(QString coverUrl READ coverUrl NOTIFY metadataChanged)
    Q_PROPERTY(QString coverLocalPath READ coverLocalPath NOTIFY metadataChanged)
    Q_PROPERTY(QString metaText READ metaText NOTIFY metadataChanged)
    Q_PROPERTY(int trackCount READ trackCount NOTIFY metadataChanged)
    Q_PROPERTY(QString accentColor READ accentColor NOTIFY metadataChanged)
    Q_PROPERTY(QString secondaryColor READ secondaryColor NOTIFY metadataChanged)
    Q_PROPERTY(QString highlightColor READ highlightColor NOTIFY metadataChanged)
    Q_PROPERTY(QString ambientColor READ ambientColor NOTIFY metadataChanged)
    Q_PROPERTY(QVariantList candidates READ candidates NOTIFY metadataChanged)
    Q_PROPERTY(int selectedCandidateIndex READ selectedCandidateIndex NOTIFY metadataChanged)
    Q_PROPERTY(QVariantList availableDiscs READ availableDiscs NOTIFY metadataChanged)
    Q_PROPERTY(QVariantList editableTracks READ editableTracks NOTIFY metadataChanged)

    Q_PROPERTY(bool isSearchingOnline READ isSearchingOnline NOTIFY searchStateChanged)
    Q_PROPERTY(QString searchStatusText READ searchStatusText NOTIFY searchStateChanged)
    Q_PROPERTY(QVariantList searchResults READ searchResults NOTIFY searchStateChanged)

    Q_PROPERTY(bool isRipping READ isRipping NOTIFY ripStateChanged)
    Q_PROPERTY(double ripProgress READ ripProgress NOTIFY ripStateChanged)
    Q_PROPERTY(QString ripStatusText READ ripStatusText NOTIFY ripStateChanged)
    Q_PROPERTY(QString ripFormat READ ripFormat WRITE setRipFormat NOTIFY ripStateChanged)
    Q_PROPERTY(bool listenAndRipEnabled READ listenAndRipEnabled WRITE setListenAndRipEnabled NOTIFY ripStateChanged)
    Q_PROPERTY(QString ripOutputRoot READ ripOutputRoot NOTIFY ripStateChanged)
    Q_PROPERTY(bool ffmpegAvailable READ ffmpegAvailable CONSTANT)

public:
    explicit CdController(audio::GaplessAudioEngine& audioEngine, QObject* parent = nullptr);
    ~CdController() override;

    void initialize(core::LibraryDatabase* db, const QString& dataDir);
    void shutdown();

    CdTrackListModel* trackModel() { return &m_trackModel; }

    bool hasDisc() const { return m_hasDisc; }
    bool isEjecting() const { return m_isEjecting; }
    int insertSequence() const { return m_insertSequence; }
    QString driveLetter() const { return m_toc.driveLetter; }
    QString driveModel() const { return m_toc.modelName; }
    QString discId() const { return m_toc.discId; }
    bool isEnhancedCd() const { return m_toc.isEnhancedCd; }

    bool isLoadingMetadata() const { return m_isLoadingMetadata; }
    QString metadataStatusText() const { return m_metadataStatusText; }
    QString albumTitle() const { return m_metadata.title; }
    QString albumArtist() const { return m_metadata.artist; }
    int albumYear() const { return m_metadata.year; }
    int discNumber() const { return std::max(1, m_metadata.discNumber); }
    int discTotal() const { return std::max(discNumber(), m_metadata.discTotal); }
    QString coverUrl() const;
    QString coverLocalPath() const { return m_metadata.coverPath; }
    QString metaText() const;
    int trackCount() const { return static_cast<int>(m_toc.tracks.size()); }

    QString accentColor() const { return m_metadata.palette.accentHex; }
    QString secondaryColor() const { return m_metadata.palette.secondaryHex; }
    QString highlightColor() const { return m_metadata.palette.highlightHex; }
    QString ambientColor() const { return m_metadata.palette.ambientHex; }

    QVariantList candidates() const;
    int selectedCandidateIndex() const { return m_metadata.selectedCandidateIndex; }
    QVariantList availableDiscs() const;
    QVariantList editableTracks() const;

    bool isSearchingOnline() const { return m_isSearchingOnline; }
    QString searchStatusText() const { return m_searchStatusText; }
    QVariantList searchResults() const;

    bool isRipping() const { return m_isRipping; }
    double ripProgress() const { return m_ripProgress; }
    QString ripStatusText() const { return m_ripStatusText; }
    QString ripFormat() const { return m_ripFormat; }
    void setRipFormat(const QString& fmt);
    bool listenAndRipEnabled() const { return m_listenAndRipEnabled; }
    void setListenAndRipEnabled(bool enabled);
    QString ripOutputRoot() const { return m_ripOutputRoot; }
    bool ffmpegAvailable() const { return m_ffmpegAvailable; }

    // Build synthetic AlbumInfo & TrackInfo queue representing the loaded Audio CD.
    core::AlbumInfo buildVirtualAlbumInfo() const;
    QVector<core::TrackInfo> buildVirtualTracks() const;

    void setActivePlayingTrackId(std::int64_t trackId);
    void handleHardwareLost();

    Q_INVOKABLE void ejectDisc();
    Q_INVOKABLE void startRip();
    Q_INVOKABLE void startRipToFolder(const QUrl& folderUrl);
    Q_INVOKABLE void cancelRip();
    Q_INVOKABLE void setRipOutputRoot(const QUrl& folderUrl);
    Q_INVOKABLE void selectReleaseCandidate(int index);
    Q_INVOKABLE void selectAvailableDisc(int discIndex);
    Q_INVOKABLE void searchOnline(const QString& query, const QString& sourceFilter = QStringLiteral("all"));
    Q_INVOKABLE void applySearchResult(int index);
    Q_INVOKABLE void applyMetadataEdits(const QString& title,
                                        const QString& artist,
                                        int year,
                                        int discNumber,
                                        int discTotal,
                                        const QVariantList& trackTitles,
                                        const QUrl& customCoverUrl);
    Q_INVOKABLE void refreshMetadataOnline();
    Q_INVOKABLE void refreshDriveNow();

    static constexpr std::int64_t kVirtualCdAlbumId = -9000;
    static constexpr std::int64_t virtualTrackIdForNumber(int trackNumber) {
        return -10000 - static_cast<std::int64_t>(trackNumber);
    }

signals:
    void discStateChanged();
    void metadataChanged();
    void ripStateChanged();
    void searchStateChanged();

    void cdDiscInserted();
    void cdDiscRemoved();
    void cdMetadataUpdated();
    void cdRipCompleted(const QString& archiveFolder);
    void ripFolderSelectionRequired();

private:
    void onDiscInserted(const cd::CdToc& toc);
    void onDiscRemoved(const QString& driveLetter);
    void rebuildTrackModel();
    void saveRipPrefs();
    cd::RipFormat currentRipFormatEnum() const;
    void executePhysicalEject();

    audio::GaplessAudioEngine& m_audioEngine;
    core::LibraryDatabase* m_db = nullptr;

    std::shared_ptr<cd::CdDriveScheduler> m_scheduler;
    std::unique_ptr<cd::CdDriveMonitor> m_monitor;
    std::unique_ptr<cd::CdMetadataLookup> m_lookup;
    std::unique_ptr<cd::CdRipper> m_ripper;

    CdTrackListModel m_trackModel;
    cd::CdToc m_toc;
    cd::CdMetadata m_metadata;

    bool m_hasDisc = false;
    bool m_isEjecting = false;
    int m_insertSequence = 0;

    bool m_isLoadingMetadata = false;
    QString m_metadataStatusText;

    bool m_isSearchingOnline = false;
    QString m_searchStatusText;
    QVector<cd::CdReleaseCandidate> m_searchResults;

    bool m_isRipping = false;
    double m_ripProgress = 0.0;
    QString m_ripStatusText;
    QString m_ripFormat = QStringLiteral("flac");
    bool m_listenAndRipEnabled = false;
    QString m_ripOutputRoot;
    bool m_ffmpegAvailable = false;
    int m_coverRev = 0;
};

} // namespace ui
