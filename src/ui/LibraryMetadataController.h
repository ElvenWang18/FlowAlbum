#pragma once

#include "core/LibraryDatabase.h"
#include "core/OnlineMetadataService.h"
#include "core/TagWriter.h"
#include "core/Types.h"

#include <QObject>
#include <QQueue>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVector>

#include <cstdint>

namespace ui {

// QML controller for:
//   1. Single Local Album Metadata & HD Cover Editor (with async TagLib 2.0 write-back)
//   2. Batch Library Metadata & Cover Scraper (throttled ~250ms per album)
class LibraryMetadataController : public QObject {
    Q_OBJECT

    // Single Local Album Editor properties
    Q_PROPERTY(qint64 albumId READ albumId NOTIFY albumLoadedChanged)
    Q_PROPERTY(QString albumTitle READ albumTitle NOTIFY albumLoadedChanged)
    Q_PROPERTY(QString albumArtist READ albumArtist NOTIFY albumLoadedChanged)
    Q_PROPERTY(int albumYear READ albumYear NOTIFY albumLoadedChanged)
    Q_PROPERTY(QString coverUrl READ coverUrl NOTIFY albumLoadedChanged)
    Q_PROPERTY(QVariantList editableTracks READ editableTracks NOTIFY albumLoadedChanged)

    Q_PROPERTY(bool isSearching READ isSearching NOTIFY searchStateChanged)
    Q_PROPERTY(QString searchStatusText READ searchStatusText NOTIFY searchStateChanged)
    Q_PROPERTY(QVariantList searchResults READ searchResults NOTIFY searchStateChanged)
    Q_PROPERTY(QVariantList coverResults READ coverResults NOTIFY coverResultsChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)
    Q_PROPERTY(bool isWritingTags READ isWritingTags NOTIFY writingStateChanged)

    // Batch Library Scraper properties
    Q_PROPERTY(QVariantList batchItems READ batchItems NOTIFY batchStateChanged)
    Q_PROPERTY(bool isBatchScraping READ isBatchScraping NOTIFY batchStateChanged)
    Q_PROPERTY(double batchProgress READ batchProgress NOTIFY batchStateChanged)
    Q_PROPERTY(QString batchStatusText READ batchStatusText NOTIFY batchStateChanged)

public:
    explicit LibraryMetadataController(QObject* parent = nullptr);
    LibraryMetadataController(core::LibraryDatabase* db,
                              const QString& coversDir,
                              QObject* parent = nullptr);
    ~LibraryMetadataController() override;

    void initialize(core::LibraryDatabase* db, const QString& coversDir);

    // Single album editor getters
    qint64 albumId() const { return static_cast<qint64>(m_albumId); }
    QString albumTitle() const { return m_albumTitle; }
    QString albumArtist() const { return m_albumArtist; }
    int albumYear() const { return m_albumYear; }
    QString coverUrl() const;
    QVariantList editableTracks() const { return m_editableTracks; }

    bool isSearching() const { return m_isSearching; }
    QString searchStatusText() const { return m_searchStatusText; }
    QVariantList searchResults() const;
    QVariantList coverResults() const;
    QString statusMessage() const { return m_statusMessage; }
    bool isWritingTags() const { return m_isWritingTags; }

    // Batch scraper getters
    QVariantList batchItems() const;
    bool isBatchScraping() const { return m_isBatchScraping; }
    double batchProgress() const { return m_batchProgress; }
    QString batchStatusText() const { return m_batchStatusText; }

    // Single album editor invokables
    Q_INVOKABLE void openAlbum(qint64 albumId);
    Q_INVOKABLE void searchOnline(const QString& query,
                                  const QString& sourceFilter = QStringLiteral("all"));
    Q_INVOKABLE void applySearchResult(int index);
    Q_INVOKABLE void searchCovers(const QString& query);
    Q_INVOKABLE void applyCoverResult(int index);
    Q_INVOKABLE void saveEdits(const QString& title,
                               const QString& artist,
                               int year,
                               const QVariantList& tracksList,
                               const QString& customCoverUrl,
                               bool writeToFiles);

    // Batch library scraper invokables
    Q_INVOKABLE void scanLibraryGaps();
    Q_INVOKABLE void startBatchScrape();
    Q_INVOKABLE void cancelBatchScrape();
    Q_INVOKABLE void toggleBatchItemSelected(int index);
    Q_INVOKABLE void selectAllBatchItems(bool selected);
    Q_INVOKABLE void applyBatchItem(int index, bool writeToFiles);
    Q_INVOKABLE void applyAllSelectedBatch(bool writeToFiles);

    // Flush any deferred tag writes once playback stops or changes track
    Q_INVOKABLE void flushDeferredTagWrites();

signals:
    void albumLoadedChanged();
    void searchStateChanged();
    void coverResultsChanged();
    void statusMessageChanged();
    void writingStateChanged();
    void batchStateChanged();

    // Emitted whenever local album/track metadata or cover art is persisted to SQLite
    void libraryMetadataUpdated(qint64 albumId);

private:
    struct PendingSaveRequest {
        bool active = false;
        std::int64_t albumId = 0;
        QString title;
        QString artist;
        int year = 0;
        QVariantList tracksList;
        QString remoteCoverUrl;
        QString cacheKey;
        bool writeToFiles = false;
    };

    struct BatchScrapeEntry {
        std::int64_t albumId = 0;
        QString currentTitle;
        QString currentArtist;
        int currentYear = 0;
        QString currentCoverPath;
        int currentCoverRev = 0;
        int trackCount = 0;
        bool missingCover = false;
        bool missingYear = false;
        bool missingMeta = false;
        bool matched = false;
        QString matchedTitle;
        QString matchedArtist;
        int matchedYear = 0;
        QString matchedCoverUrl;
        QString matchedSource;
        QString status;
        bool selected = false;
        core::OnlineAlbumHit bestHit;
    };

    struct PendingBatchApply {
        int itemIndex = -1;
        bool writeToFiles = false;
        QString cacheKey;
    };

    void setupConnections();
    void setStatusMessage(const QString& msg);

    QString installLocalCoverToCache(std::int64_t albumId, const QString& sourceImagePath);
    void finalizeSaveEdits(std::int64_t albumId,
                           const QString& title,
                           const QString& artist,
                           int year,
                           const QVariantList& tracksList,
                           const QString& finalCoverPath,
                           bool coverChanged,
                           bool writeToFiles);
    void dispatchAsyncTagWrites(const QVector<QPair<QString, core::TagWritePayload>>& jobs,
                                const QString& contextLabel);

    void scrapeNextBatchItem();
    void onBatchSearchFinished(const QVector<core::OnlineAlbumHit>& hits, bool finished, const QString& status);
    void processNextBatchApply();
    void finalizeBatchItemApply(int itemIndex,
                                const QString& downloadedCoverPath,
                                const core::AlbumPalette* downloadedPalette,
                                bool writeToFiles);

    core::LibraryDatabase* m_db = nullptr;
    QString m_coversDir;

    core::OnlineMetadataService m_editorService;
    core::OnlineMetadataService m_batchService;

    // Single album editor state
    std::int64_t m_albumId = 0;
    core::AlbumInfo m_currentAlbum;
    QVector<core::TrackInfo> m_currentTracks;
    QString m_albumTitle;
    QString m_albumArtist;
    int m_albumYear = 0;
    QString m_coverPreviewUrl;
    QString m_coverLocalPath;
    QString m_downloadedCoverRemoteUrl;
    QString m_downloadedCoverLocalPath;
    QVariantList m_editableTracks;

    bool m_isSearching = false;
    QString m_searchStatusText;
    QVector<core::OnlineAlbumHit> m_searchHits;
    QVector<core::OnlineCoverHit> m_coverHits;
    QString m_statusMessage;
    bool m_isWritingTags = false;
    int m_coverNonce = 0;
    QString m_activePreviewCacheKey;
    PendingSaveRequest m_pendingSave;

    // Batch library scraper state
    QVector<BatchScrapeEntry> m_batchEntries;
    bool m_isBatchScraping = false;
    int m_batchScrapeIndex = -1;
    double m_batchProgress = 0.0;
    QString m_batchStatusText;
    QTimer m_batchThrottleTimer;

    QQueue<PendingBatchApply> m_batchApplyQueue;
    PendingBatchApply m_activeBatchApply;
    int m_batchApplyTotal = 0;
    int m_batchApplyDone = 0;
    bool m_batchApplyRunning = false;
};

} // namespace ui
