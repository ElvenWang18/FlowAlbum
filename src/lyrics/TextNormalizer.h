#pragma once

#include <QString>
#include <QStringList>

namespace lyrics {

class TextNormalizer {
public:
    // Converts Traditional Chinese characters to Simplified Chinese (Windows LCMapStringEx on _WIN32).
    static QString toSimplified(const QString& text);

    // Converts Simplified Chinese characters to Traditional Chinese (Windows LCMapStringEx on _WIN32).
    static QString toTraditional(const QString& text);

    // Strips leading track numbers ("01 - "), edition/feat suffixes ("(Remastered)", "(苏打绿版)", "(feat. ...)"),
    // and converts Traditional -> Simplified for high-recall CJK search.
    static QString cleanQueryTitle(const QString& rawTitle);

    // Filters placeholder artists ("未知歌手", "未知艺术家", "Unknown Artist", "Various Artists", etc.),
    // normalizes separators, and converts Traditional -> Simplified.
    static QString cleanQueryArtist(const QString& rawArtist);

    // Splits multi-artist credits ("周杰伦 / 费玉清", "A & B", "A, B") into clean individual artist names.
    static QStringList splitArtists(const QString& rawArtist);

    // Canonical comparison key: Traditional->Simplified + NFKC + lowercase + strip punctuation & whitespace.
    static QString normalizeForCompare(const QString& text);

    // Detects version tags: "live", "acoustic", "remix", "dj", "instrumental", "cover", or empty for studio.
    static QString detectVersionTag(const QString& title);
};

} // namespace lyrics
