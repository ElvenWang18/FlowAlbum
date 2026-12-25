#pragma once

#include <QString>
#include <cstdint>

namespace core {

struct AlbumPalette {
    QString accentHex = QStringLiteral("#5A8AC6");
    QString secondaryHex = QStringLiteral("#7064B8");
    QString highlightHex = QStringLiteral("#9DC4F2");
    QString ambientHex = QStringLiteral("#182230");
};

struct AlbumInfo {
    std::int64_t id = 0;
    QString title;
    QString artist;
    int year = 0;
    QString folderPath;
    QString coverPath;
    QString accentColor = QStringLiteral("#5A8AC6");
    QString secondaryColor = QStringLiteral("#7064B8");
    QString highlightColor = QStringLiteral("#9DC4F2");
    QString ambientColor = QStringLiteral("#182230");
    bool isFavorite = false;
    QString sourceType = QStringLiteral("local");
    int trackCount = 0;
    std::int64_t totalDurationMs = 0;
    std::int64_t addedAt = 0;
    bool userEdited = false;
    int coverRev = 0;
};

struct TrackInfo {
    std::int64_t id = 0;
    std::int64_t albumId = 0;
    int discNumber = 1;
    int trackNumber = 0;
    QString title;
    QString artist;
    QString filePath;
    std::int64_t durationMs = 0;
    int sampleRate = 0;
    int bitDepth = 0;
    QString codec;
    bool isLoved = false;
    int lyricOffsetMs = 0;
    std::int64_t cueStartMs = 0;
    std::int64_t cueEndMs = 0;
    QString cueSheetPath;
    std::int64_t fileMtime = 0;
    QString lyricOverridePath;
};

// Strip virtual CUE track suffix ("|cue:NN") to obtain the real underlying audio file path on disk.
inline QString realAudioFilePath(const QString& storedPath) {
    const qsizetype idx = storedPath.indexOf(QStringLiteral("|cue:"));
    return (idx >= 0) ? storedPath.left(idx) : storedPath;
}

inline QString stripCueTrackSuffix(const QString& storedPath) {
    return realAudioFilePath(storedPath);
}

inline QString makeCueTrackFilePath(const QString& audioPath, int trackNumber) {
    return QStringLiteral("%1|cue:%2").arg(audioPath).arg(trackNumber, 2, 10, QLatin1Char('0'));
}

struct BookletImage {
    QString filePath;
    QString fileName;
    qint64 fileSize = 0;
};

struct PlaybackSnapshot {
    std::int64_t albumId = 0;
    std::int64_t trackId = 0;
    std::int64_t positionMs = 0;
    double volume = 0.85;
};

struct UiPreferences {
    bool desktopLyricEnabled = false;
    bool desktopLyricLocked = false;
    int desktopLyricX = -1;
    int desktopLyricY = -1;
    int desktopLyricWidth = 760;
    int desktopLyricFontSize = 26;
    bool showTranslation = true;
    bool showRomaji = true;
    QString albumViewMode = QStringLiteral("shelf");
    QString detailTrackLayout = QStringLiteral("arc");
    QString themeId = QStringLiteral("classic");
    bool lyricBlurEnabled = true;
    bool writeTagsToFiles = true;
    QString lyricChineseMode = QStringLiteral("original");
};

enum class AlbumSortMode {
    FavoriteFirst = 0,
    YearDesc = 1,
    YearAsc = 2,
    ArtistAsc = 3,
    TitleAsc = 4
};

} // namespace core
