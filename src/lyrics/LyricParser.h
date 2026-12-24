#pragma once

#include "LyricTypes.h"

#include <QByteArray>
#include <QString>

namespace lyrics {

class LyricParser {
public:
    // Decode raw file bytes (UTF-8 / UTF-16 BOM / local encoding fallback) and parse lyrics.
    static LyricDocument parse(const QByteArray& rawData, const QString& fileHint = {});

    // Parse already-decoded lyric text (TTML, Enhanced LRC, standard LRC, or plain text).
    static LyricDocument parseText(const QString& text, const QString& fileHint = {});

    static QString decodeBytesToString(const QByteArray& rawData);
};

} // namespace lyrics
