#pragma once

#include "ILyricProvider.h"
#include "LyricTypes.h"

#include <QHash>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QVector>

#include <atomic>
#include <cstdint>
#include <memory>

namespace lyrics {

// Four-tier asynchronous lyrics resolver:
//   1. Local sidecar (.ttml -> .yrc -> .qrc -> .krc -> .elrc -> .lrc -> .txt next to audio file)
//   2. Embedded audio tag (FLAC VORBIS_COMMENT / MP3 USLT)
//   3. Local disk positive cache + 5-minute in-memory negative cache (zero persistent .miss traps!)
//   4. Remote 4-source parallel engine (NetEase YRC / Kugou KRC / QQ Music / LRCLIB)
// Also supports manual multi-source candidate search, 1-click candidate override, and sidecar export.
class LyricService : public QObject {
    Q_OBJECT

public:
    explicit LyricService(QString cacheDir,
                          std::unique_ptr<ILyricProvider> provider = nullptr,
                          QObject* parent = nullptr);

    void requestLyrics(const LyricQuery& query, bool forceRefresh = false);
    bool importLocalLyrics(const LyricQuery& query, const QString& lyricFilePath);
    void cancelActiveRequest();

    // Manual multi-source candidate search & 1-click manual override
    void searchCandidates(const LyricQuery& query, const QString& customSearchText = {});
    void selectManualCandidate(const LyricQuery& query, const LyricCandidate& candidate);

    // Export current cached/resolved lyrics as a sidecar file next to query.filePath
    bool exportSidecarLyrics(const LyricQuery& query,
                             const QString& currentSourcePath = {},
                             QString* outPath = nullptr);

signals:
    void lyricsLoading(qint64 trackId);
    void lyricsReady(qint64 trackId, const lyrics::LyricDocument& document);
    void candidatesReady(const QVector<lyrics::LyricCandidate>& candidates, const QString& status);

private:
    static QString makeCacheKey(const LyricQuery& query);
    static bool writeAtomicFile(const QString& path, const QByteArray& data);
    static void clearCachedVariants(const QString& cacheDir, const QString& cacheKey);
    static LyricSource sourceForProviderName(const QString& providerName);
    static QString extensionForFormat(LyricFormat format, const RemoteLyricResult& res);

    bool isInMemoryMiss(const QString& cacheKey) const;
    void recordMemoryMiss(const QString& cacheKey);
    void clearMemoryMiss(const QString& cacheKey);
    void handleRemoteResult(std::uint64_t reqId,
                            const LyricQuery& query,
                            const QString& cacheKey,
                            const RemoteLyricResult& res,
                            bool allowNegativeCache);

    QString m_cacheDir;
    std::unique_ptr<ILyricProvider> m_provider;
    std::atomic<std::uint64_t> m_activeReqId{0};
    std::atomic<std::uint64_t> m_candidateReqId{0};

    mutable QMutex m_missMutex;
    QHash<QString, qint64> m_memoryMissCache; // cacheKey -> epoch sec (5-min TTL, in-memory only)
};

} // namespace lyrics
