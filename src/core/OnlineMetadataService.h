#pragma once

#include "Types.h"

#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVector>

#include <cstdint>

class QNetworkReply;

namespace core {

struct OnlineTrackItem {
    int discNumber = 1;
    int trackNumber = 0;
    QString title;
    QString artist;
    std::int64_t durationMs = 0;
};

struct OnlineDiscTracklist {
    int discNumber = 1;
    QString title;
    QVector<OnlineTrackItem> tracks;
};

struct OnlineAlbumHit {
    QString sourceName;     // "网易云" | "Apple Music" | "MusicBrainz"
    QString sourceId;
    QString releaseGroupId;
    QString title;
    QString artist;
    int year = 0;
    QString country;
    QString label;
    int discTotal = 1;
    int totalTrackCount = 0;
    QString coverUrl;
    QString resolutionText;
    int matchScore = 0;
};

struct OnlineAlbumDetail {
    QString sourceName;
    QString sourceId;
    QString releaseGroupId;
    QString title;
    QString artist;
    int year = 0;
    QString country;
    QString label;
    QString coverUrl;
    QVector<OnlineDiscTracklist> discs;
    QVector<OnlineTrackItem> allTracks;
};

struct OnlineCoverHit {
    QString sourceName;
    QString title;
    QString artist;
    QString coverUrl;
    QString resolutionText;
};

// Reusable multi-source online metadata & HD cover art service (completely decoupled from CD TOC).
// Queries NetEase Cloud Music, Apple Music / iTunes (1200px HD), and MusicBrainz + Cover Art Archive.
class OnlineMetadataService : public QObject {
    Q_OBJECT

public:
    explicit OnlineMetadataService(QString coversDir = {}, QObject* parent = nullptr);
    ~OnlineMetadataService() override;

    void setCoversDir(const QString& coversDir);
    QString coversDir() const { return m_coversDir; }

    // Multi-source fuzzy album search: sourceFilter = "all" | "netease" | "itunes" | "musicbrainz"
    void searchAlbums(const QString& query,
                      const QString& sourceFilter = QStringLiteral("all"),
                      int expectedTrackCount = 0);

    // Fetch full multi-disc tracklist + HD cover URL for a chosen OnlineAlbumHit.
    void fetchAlbumDetail(const OnlineAlbumHit& hit);

    // Search HD album covers across Apple Music, NetEase, and MusicBrainz Cover Art Archive.
    void searchCovers(const QString& query);

    // Download a remote cover image to local cache, validate & save JPEG, and extract 4-color palette.
    void downloadCoverToCache(const QString& cacheKey,
                              const QString& remoteUrl,
                              const QString& fallbackUrl = {});

    void cancelAlbumSearch();
    void cancelDetailFetch();
    void cancelCoverSearch();
    void cancelAll();

signals:
    void albumSearchUpdated(const QVector<core::OnlineAlbumHit>& hits,
                            bool finished,
                            const QString& status);
    void albumDetailReady(const core::OnlineAlbumDetail& detail);
    void albumDetailFailed(const QString& reason);

    void coverSearchReady(const QVector<core::OnlineCoverHit>& covers,
                          const QString& status);

    void coverDownloaded(const QString& cacheKey,
                         const QString& localPath,
                         const core::AlbumPalette& palette);
    void coverDownloadFailed(const QString& cacheKey, const QString& reason);

private:
    void dispatchNetEaseAlbumSearch(std::uint64_t token, const QString& query, int expectedTrackCount);
    void dispatchItunesAlbumSearch(std::uint64_t token, const QString& query, int expectedTrackCount);
    void dispatchMusicBrainzAlbumSearch(std::uint64_t token, const QString& query, int expectedTrackCount);
    void onAlbumProviderFinished(std::uint64_t token, const QVector<OnlineAlbumHit>& hits);

    void dispatchItunesCoverSearch(std::uint64_t token, const QString& query);
    void dispatchNetEaseCoverSearch(std::uint64_t token, const QString& query);
    void dispatchMusicBrainzCoverSearch(std::uint64_t token, const QString& query);
    void onCoverProviderFinished(std::uint64_t token, const QVector<OnlineCoverHit>& covers);

    void startCoverDownloadInternal(const QString& cacheKey,
                                    const QString& remoteUrl,
                                    const QString& fallbackUrl);

    QString coverCachePathForKey(const QString& cacheKey) const;

    QString m_coversDir;
    QNetworkAccessManager m_nam;

    std::uint64_t m_albumSearchToken = 0;
    int m_pendingAlbumProviders = 0;
    QVector<OnlineAlbumHit> m_albumSearchResults;
    QVector<QPointer<QNetworkReply>> m_activeAlbumSearchReplies;

    std::uint64_t m_detailToken = 0;
    QPointer<QNetworkReply> m_activeDetailReply;

    std::uint64_t m_coverSearchToken = 0;
    int m_pendingCoverProviders = 0;
    QVector<OnlineCoverHit> m_coverSearchResults;
    QVector<QPointer<QNetworkReply>> m_activeCoverSearchReplies;

    QHash<QString, QPointer<QNetworkReply>> m_activeCoverDownloads;
};

} // namespace core
