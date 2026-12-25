#pragma once

#include "ILyricProvider.h"

#include <QNetworkAccessManager>
#include <QObject>

namespace lyrics {

// Multi-provider async online lyric client:
//   1. NetEase Cloud Music YRC (true millisecond word-by-word karaoke + translation + romaji!)
//   2. LRCLIB exact /api/get -> /api/search fallback (Western & indie tracks)
class LrcLibClient : public QObject, public ILyricProvider {
    Q_OBJECT

public:
    explicit LrcLibClient(QObject* parent = nullptr);

    void fetchAsync(const LyricQuery& query,
                    std::function<void(const RemoteLyricResult&)> callback) override;

private:
    void fetchNetEaseFirst(const LyricQuery& query,
                           std::function<void(const RemoteLyricResult&)> callback);
    void fetchNetEaseLyricById(qint64 songId,
                               const LyricQuery& query,
                               std::function<void(const RemoteLyricResult&)> callback);
    void fetchLrcLibExact(const LyricQuery& query,
                          std::function<void(const RemoteLyricResult&)> callback);
    void fetchSearchFallback(const LyricQuery& query,
                             std::function<void(const RemoteLyricResult&)> callback);

    static constexpr int kTimeoutMs = 5500;
    QNetworkAccessManager m_nam;
};

} // namespace lyrics
