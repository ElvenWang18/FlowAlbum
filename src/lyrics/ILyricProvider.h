#pragma once

#include "LyricTypes.h"

#include <QString>
#include <QVector>
#include <functional>

namespace lyrics {

struct RemoteLyricResult {
    bool success = false;
    bool notFound = false;
    bool instrumental = false;
    bool isYrc = false;
    bool isQrc = false;
    bool isKrc = false;
    QString providerName; // "netease", "kugou", "qqmusic", "lrclib"
    QString syncedLyrics;
    QString plainLyrics;
    QString errorString;
};

class ILyricProvider {
public:
    virtual ~ILyricProvider() = default;

    // Automatic best-match online lookup across supported providers.
    virtual void fetchAsync(const LyricQuery& query,
                            std::function<void(const RemoteLyricResult&)> callback) = 0;

    // Manual multi-provider candidate search (returns unified ranked candidates).
    virtual void searchCandidatesAsync(
        const LyricQuery& query,
        const QString& customSearchText,
        std::function<void(const QVector<LyricCandidate>&, const QString& status)> callback) {
        Q_UNUSED(query);
        Q_UNUSED(customSearchText);
        if (callback) {
            callback({}, QStringLiteral("当前歌词源不支持手动搜索"));
        }
    }

    // Fetch full lyrics payload for a user-selected LyricCandidate.
    virtual void fetchCandidateAsync(
        const LyricCandidate& candidate,
        std::function<void(const RemoteLyricResult&)> callback) {
        Q_UNUSED(candidate);
        if (callback) {
            RemoteLyricResult res;
            res.errorString = QStringLiteral("当前歌词源不支持候选拉取");
            callback(res);
        }
    }
};

} // namespace lyrics
