#pragma once

#include "ILyricProvider.h"

#include <QNetworkAccessManager>
#include <QObject>

namespace lyrics {

// Async LRCLIB REST API client:
// 1. Exact lookup via /api/get (4.5s timeout)
// 2. Fallback search via /api/search picking closest duration (preferring syncedLyrics)
class LrcLibClient : public QObject, public ILyricProvider {
    Q_OBJECT

public:
    explicit LrcLibClient(QObject* parent = nullptr);

    void fetchAsync(const LyricQuery& query,
                    std::function<void(const RemoteLyricResult&)> callback) override;

private:
    void fetchSearchFallback(const LyricQuery& query,
                             std::function<void(const RemoteLyricResult&)> callback);

    static constexpr int kTimeoutMs = 4500;
    QNetworkAccessManager m_nam;
};

} // namespace lyrics
