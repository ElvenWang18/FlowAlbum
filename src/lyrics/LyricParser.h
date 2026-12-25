#pragma once

#include "LyricTypes.h"

#include <QByteArray>
#include <QString>

namespace lyrics {

class LyricParser {
public:
    // Decode raw file bytes (binary KRC / UTF-8 / UTF-16 BOM / local encoding fallback) and parse lyrics.
    static LyricDocument parse(const QByteArray& rawData, const QString& fileHint = {});

    // Parse already-decoded lyric text (TTML, YRC, QRC, KRC, Enhanced LRC, standard LRC, or plain text).
    static LyricDocument parseText(const QString& text, const QString& fileHint = {});

    // Explicit format parsers (also invoked automatically by parseText).
    static LyricDocument parseYrc(const QString& rawText);
    static LyricDocument parseQrc(const QString& rawText);
    static LyricDocument parseKrc(const QString& rawText);

    // Decrypts Kugou binary KRC payload ("krc1" header + 16-byte XOR + zlib inflate) to UTF-8 text.
    static QString decodeKrcBinary(const QByteArray& rawKrcBytes);

    static QString decodeBytesToString(const QByteArray& rawData);
};

} // namespace lyrics
