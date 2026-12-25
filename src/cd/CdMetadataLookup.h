#pragma once

#include "cd/CdTypes.h"

#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVector>

#include <cstdint>

class QNetworkReply;

namespace cd {

// Queries MusicBrainz DiscID web service AND supports multi-source fuzzy album search across:
//   1. 网易云音乐 (NetEase Cloud Music — richest Chinese/Mandopop + multi-CD disc grouping + HD cover)
//   2. Apple Music / iTunes (TW/HK/Global official catalog + multi-CD disc grouping + 1200px HD cover)
//   3. MusicBrainz (physical pressing editions + exact DiscID + Cover Art Archive 3-tier fallback)
class CdMetadataLookup : public QObject {
    Q_OBJECT

public:
    explicit CdMetadataLookup(QString cacheDir, QObject* parent = nullptr);
    ~CdMetadataLookup() override;

    // Build sensible offline fallback metadata purely from TOC (e.g. "实体音频 CD" / "曲目 01").
    static CdMetadata buildFallbackMetadata(const CdToc& toc);

    // Choose the best matching disc index inside a multi-CD album against an inserted CD's TOC
    // using track count + per-track duration similarity.
    static int pickBestDiscIndexForToc(const CdToc& toc, const QVector<CdDiscTracklist>& discs);

    // Load/Save per-DiscID JSON cache in <cacheDir>/<discId>.json.
    bool loadCachedMetadata(const QString& discId, CdMetadata& outMeta) const;
    bool saveCachedMetadata(const CdMetadata& meta) const;

    // Copy a user-chosen local cover image into cache and extract 4-color palette.
    bool installCustomCover(const QString& discId,
                            const QString& sourceImagePath,
                            QString& outCachedCoverPath,
                            core::AlbumPalette& outPalette) const;

    // Trigger asynchronous DiscID lookup (checks local cache first unless forceOnline == true).
    void lookupDisc(const CdToc& toc, bool forceOnline = false);

    // Multi-source fuzzy album search ("all" | "netease" | "itunes" | "musicbrainz").
    void searchAlbumsFuzzy(const CdToc& toc, const QString& query, const QString& sourceFilter = QStringLiteral("all"));

    // Fetch full multi-disc tracklist + HD cover art for a chosen fuzzy search result.
    void resolveSearchCandidate(const CdToc& toc, const CdReleaseCandidate& candidate);

    // Fetch cover art for a specific MusicBrainz release candidate.
    void fetchCoverForRelease(const QString& discId,
                              const QString& releaseId,
                              const QString& releaseGroupId);

    // Download cover art directly from a remote image URL (NetEase / iTunes 1200px).
    void fetchCoverFromUrl(const QString& discId,
                           const QString& releaseKey,
                           const QString& remoteCoverUrl);

    void cancelPending();
    void cancelSearch();

signals:
    void lookupStarted(const QString& discId);
    void metadataResolved(const cd::CdMetadata& metadata, const QString& statusMessage);
    void coverResolved(const QString& discId,
                       const QString& releaseId,
                       const QString& coverPath,
                       const core::AlbumPalette& palette);
    void lookupFailed(const QString& discId, const QString& reason);

    // Fuzzy search progress & results
    void searchStarted(const QString& query);
    void searchResultsUpdated(const QVector<cd::CdReleaseCandidate>& results,
                              bool finished,
                              const QString& statusMessage);
    void searchDetailResolved(const cd::CdMetadata& resolvedMeta, const QString& statusMessage);
    void searchDetailFailed(const QString& reason);

private:
    QString jsonCachePath(const QString& discId) const;
    QString coverCachePath(const QString& discId, const QString& suffix = {}) const;

    void parseMusicBrainzResponse(std::uint64_t token,
                                  const CdToc& toc,
                                  const QByteArray& jsonBytes);
    void startCoverDownloadChain(std::uint64_t token,
                                 const QString& discId,
                                 const QString& releaseId,
                                 const QString& releaseGroupId,
                                 int tier);
    void startDirectCoverDownload(std::uint64_t token,
                                  const QString& discId,
                                  const QString& releaseKey,
                                  const QString& remoteUrl);

    void dispatchNetEaseSearch(std::uint64_t searchToken, const CdToc& toc, const QString& query);
    void dispatchItunesSearch(std::uint64_t searchToken, const CdToc& toc, const QString& query);
    void dispatchMusicBrainzFuzzySearch(std::uint64_t searchToken, const CdToc& toc, const QString& query);
    void onProviderSearchFinished(std::uint64_t searchToken,
                                  const QString& providerName,
                                  const QVector<CdReleaseCandidate>& providerResults);

    void applyResolvedMultiDisc(std::uint64_t token,
                                const CdToc& toc,
                                const CdReleaseCandidate& baseCand,
                                const QVector<CdDiscTracklist>& discs,
                                const QString& remoteCoverUrl);

    QString m_cacheDir;
    QNetworkAccessManager m_nam;
    QPointer<QNetworkReply> m_activeMetaReply;
    QPointer<QNetworkReply> m_activeCoverReply;
    QPointer<QNetworkReply> m_activeDetailReply;
    QVector<QPointer<QNetworkReply>> m_activeSearchReplies;
    std::uint64_t m_requestToken = 0;
    std::uint64_t m_searchToken = 0;
    int m_pendingSearchProviders = 0;
    QVector<CdReleaseCandidate> m_accumulatedSearchResults;
};

} // namespace cd
