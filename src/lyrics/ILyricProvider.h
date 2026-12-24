#pragma once

#include "LyricTypes.h"

#include <QString>
#include <functional>

namespace lyrics {

struct RemoteLyricResult {
    bool success = false;
    bool notFound = false;
    bool instrumental = false;
    QString syncedLyrics;
    QString plainLyrics;
    QString errorString;
};

class ILyricProvider {
public:
    virtual ~ILyricProvider() = default;
    virtual void fetchAsync(const LyricQuery& query,
                            std::function<void(const RemoteLyricResult&)> callback) = 0;
};

} // namespace lyrics
