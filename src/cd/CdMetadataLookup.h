#pragma once

#include "cd/CdTypes.h"

#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QString>

#include <cstdint>

class QNetworkReply;

namespace cd {

// Queries MusicBrainz DiscID web service, scores Chinese/East-Asian releases first,
// fetches album artwork via 3-tier Cover Art Archive fallback (following 307 redirects),
// extracts 4-color palette, and caches metadata & user edits per DiscID on disk.
class CdMetadataLookup : public QObject {
    Q_OBJECT

public:
    explicit CdMetadataLookup(QString cacheDir, QObject* parent = nullptr);
    ~CdMetadataLookup() override;

    // Build sensible offline fallback metadata purely from TOC (e.g. "Audio CD" / "曲目 01").
    static CdMetadata buildFallbackMetadata(const CdToc& toc);

    // Load/Save per-DiscID JSON cache in <cacheDir>/<discId>.json.
    bool loadCachedMetadata(const QString& discId, CdMetadata& outMeta) const;
    bool saveCachedMetadata(const CdMetadata& meta) const;

    // Copy a user-chosen local cover image into cache and extract 4-color palette.
    bool installCustomCover(const QString& discId,
                            const QString& sourceImagePath,
                            QString& outCachedCoverPath,
                            core::AlbumPalette& outPalette) const;

    // Trigger asynchronous lookup (checks local cache first unless forceOnline == true).
    void lookupDisc(const CdToc& toc, bool forceOnline = false);

    // Fetch cover art for a specific release candidate (e.g. when user switches release edition).
    void fetchCoverForRelease(const QString& discId,
                              const QString& releaseId,
                              const QString& releaseGroupId);

    void cancelPending();

signals:
    void lookupStarted(const QString& discId);
    void metadataResolved(const cd::CdMetadata& metadata, const QString& statusMessage);
    void coverResolved(const QString& discId,
                       const QString& releaseId,
                       const QString& coverPath,
                       const core::AlbumPalette& palette);
    void lookupFailed(const QString& discId, const QString& reason);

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

    QString m_cacheDir;
    QNetworkAccessManager m_nam;
    QPointer<QNetworkReply> m_activeMetaReply;
    QPointer<QNetworkReply> m_activeCoverReply;
    std::uint64_t m_requestToken = 0;
};

} // namespace cd
