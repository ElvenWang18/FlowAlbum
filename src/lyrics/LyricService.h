#pragma once

#include "ILyricProvider.h"
#include "LyricTypes.h"

#include <QObject>
#include <QString>

#include <atomic>
#include <cstdint>
#include <memory>

namespace lyrics {

// Four-tier asynchronous lyrics resolver:
//   1. Local sidecar (.ttml -> .elrc -> .lrc -> .txt next to audio file)
//   2. Embedded audio tag (FLAC VORBIS_COMMENT / MP3 USLT)
//   3. Local disk cache (including 24h .miss negative cache, atomic QSaveFile writes)
//   4. Remote LRCLIB async lookup
// Uses a monotonically increasing request ID to prevent track-skip race conditions.
class LyricService : public QObject {
    Q_OBJECT

public:
    explicit LyricService(QString cacheDir,
                          std::unique_ptr<ILyricProvider> provider = nullptr,
                          QObject* parent = nullptr);

    void requestLyrics(const LyricQuery& query, bool forceRefresh = false);
    bool importLocalLyrics(const LyricQuery& query, const QString& lyricFilePath);
    void cancelActiveRequest();

signals:
    void lyricsLoading(qint64 trackId);
    void lyricsReady(qint64 trackId, const lyrics::LyricDocument& document);

private:
    static QString makeCacheKey(const LyricQuery& query);
    static bool writeAtomicFile(const QString& path, const QByteArray& data);

    QString m_cacheDir;
    std::unique_ptr<ILyricProvider> m_provider;
    std::atomic<std::uint64_t> m_activeReqId{0};
};

} // namespace lyrics
