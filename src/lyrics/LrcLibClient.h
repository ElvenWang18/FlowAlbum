#pragma once

#include "ILyricProvider.h"

#include <QNetworkAccessManager>
#include <QObject>
#include <QVector>

namespace lyrics {

// Flagship 4-source async online lyric engine:
//   1. NetEase Cloud Music (YRC millisecond word-by-word + tlyric + romalrc)
//   2. Kugou Music (KRC millisecond word-by-word + embedded [language:] translation/romaji)
//   3. QQ Music (synced LRC/QRC + translation)
//   4. LRCLIB (/api/get -> /api/search fallback with strict normalized verification)
// Automatic mode races NetEase + Kugou + QQ Music in parallel (preferring true word-by-word),
// falling back to LRCLIB. Manual mode searches all 4 providers in parallel for 1-click switching.
class LrcLibClient : public QObject, public ILyricProvider {
    Q_OBJECT

public:
    explicit LrcLibClient(QObject* parent = nullptr);

    void fetchAsync(const LyricQuery& query,
                    std::function<void(const RemoteLyricResult&)> callback) override;

    void searchCandidatesAsync(
        const LyricQuery& query,
        const QString& customSearchText,
        std::function<void(const QVector<LyricCandidate>&, const QString& status)> callback) override;

    void fetchCandidateAsync(
        const LyricCandidate& candidate,
        std::function<void(const RemoteLyricResult&)> callback) override;

private:
    struct ProviderFetchOutcome {
        RemoteLyricResult result;
        double matchScore = -1e9;
        bool transientError = false;
    };

    // Individual provider search (returns scored candidates + transientError flag)
    void searchNetEase(const LyricQuery& query,
                       const QString& searchTerm,
                       bool isCustomSearch,
                       std::function<void(QVector<LyricCandidate>, bool transientError)> callback);
    void searchKugou(const LyricQuery& query,
                     const QString& searchTerm,
                     bool isCustomSearch,
                     std::function<void(QVector<LyricCandidate>, bool transientError)> callback);
    void searchQQMusic(const LyricQuery& query,
                       const QString& searchTerm,
                       bool isCustomSearch,
                       std::function<void(QVector<LyricCandidate>, bool transientError)> callback);
    void searchLrcLib(const LyricQuery& query,
                      const QString& customSearchText,
                      bool isCustomSearch,
                      std::function<void(QVector<LyricCandidate>, bool transientError)> callback);

    // Individual provider lyric payload download
    void fetchNetEaseLyricById(const QString& songId,
                               std::function<void(const RemoteLyricResult&, bool transientError)> callback);
    void fetchKugouLyric(const QString& id,
                         const QString& accessKey,
                         std::function<void(const RemoteLyricResult&, bool transientError)> callback);
    void fetchQQMusicLyric(const QString& songMid,
                           std::function<void(const RemoteLyricResult&, bool transientError)> callback);
    void fetchLrcLibFallback(const LyricQuery& query,
                             std::function<void(const RemoteLyricResult&, bool transientError)> callback);

    static constexpr int kTimeoutMs = 5500;
    QNetworkAccessManager m_nam;
};

} // namespace lyrics
