#pragma once

#include "core/Types.h"

#include <QMetaType>
#include <QString>
#include <QVector>

#include <cstdint>

namespace cd {

inline constexpr std::uint32_t kCdSectorBytes = 2352;
inline constexpr std::uint32_t kCdAudioSampleRate = 44100;
inline constexpr std::uint32_t kCdFramesPerSector = 588; // 2352 / (2ch * 2 bytes)
inline constexpr std::uint32_t kCdSectorsPerSecond = 75;
inline constexpr std::uint32_t kCdPreGapSectors = 150;
inline constexpr std::uint32_t kEnhancedCdLeadoutGapSectors = 11400; // 2m32s = 152 * 75 sectors

enum class RipFormat {
    Flac = 0,
    Alac = 1,
    Wav = 2
};

struct CdDriveInfo {
    QString driveLetter;  // e.g. "G:"
    QString devicePath;   // e.g. "\\\\.\\G:"
    QString modelName;    // e.g. "HL-DT-ST DVDRAM GP75N"
    bool hasDisc = false;
};

struct CdTrackToc {
    int trackNumber = 0;            // 1-based audio track number
    std::uint32_t startLba = 0;     // 0-based LBA (offsetFrames - 150)
    std::uint32_t lengthSectors = 0;
    std::uint32_t endLba = 0;       // startLba + lengthSectors
    std::int64_t durationMs = 0;
    bool isAudio = true;
};

struct CdToc {
    QString driveLetter;
    QString modelName;
    int firstTrack = 1;
    int lastTrack = 0;
    std::uint32_t leadOutLba = 0;   // LBA (for MusicBrainz offset, add kCdPreGapSectors = 150)
    bool isEnhancedCd = false;
    QVector<CdTrackToc> tracks;
    QString discId;

    bool isValid() const { return !tracks.isEmpty() && !discId.isEmpty(); }
    std::int64_t totalDurationMs() const {
        std::int64_t sum = 0;
        for (const auto& t : tracks) {
            sum += t.durationMs;
        }
        return sum;
    }
};

struct CdReleaseTrack {
    int trackNumber = 0;
    QString title;
    QString artist;
    std::int64_t durationMs = 0;
};

struct CdDiscTracklist {
    int discNumber = 1;
    QString title;
    QVector<CdReleaseTrack> tracks;
};

struct CdReleaseCandidate {
    QString sourceName;       // "MusicBrainz" | "网易云" | "Apple Music"
    QString sourceId;         // Provider-specific album/release ID
    QString releaseId;
    QString releaseGroupId;
    QString title;
    QString artist;
    int year = 0;
    QString country;
    QString label;
    QString mediumFormat;
    int mediumPosition = 1;
    int discTotal = 1;
    int totalTrackCount = 0;
    QString remoteCoverUrl;
    QString coverPath;
    QVector<CdReleaseTrack> tracks;
    QVector<CdDiscTracklist> discs;
    bool tracksLoaded = true;
    int matchScore = 0;
};

struct CdMetadata {
    QString discId;
    QString releaseId;
    QString releaseGroupId;
    QString title;
    QString artist;
    int year = 0;
    int discNumber = 1;
    int discTotal = 1;
    QString coverPath;
    core::AlbumPalette palette;
    QVector<CdReleaseTrack> tracks;
    QVector<CdDiscTracklist> availableDiscs;
    QVector<CdReleaseCandidate> candidates;
    int selectedCandidateIndex = -1;
    bool userEdited = false;
};

// Build/parse synthetic cdda:// URI for GaplessAudioEngine custom source routing.
// Format: cdda://G/<discId>/<trackNumber>
inline QString makeCddaUri(const QString& driveLetter, const QString& discId, int trackNumber) {
    QString letter = driveLetter.trimmed().toUpper();
    if (letter.endsWith(QLatin1Char(':'))) {
        letter.chop(1);
    }
    return QStringLiteral("cdda://%1/%2/%3").arg(letter, discId).arg(trackNumber);
}

inline bool parseCddaUri(const QString& uri, QString& outDriveLetter, QString& outDiscId, int& outTrackNumber) {
    if (!uri.startsWith(QStringLiteral("cdda://"), Qt::CaseInsensitive)) {
        return false;
    }
    const QString rest = uri.mid(7);
    const QStringList parts = rest.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.size() < 3) {
        return false;
    }
    bool ok = false;
    const int trackNum = parts[2].toInt(&ok);
    if (!ok || trackNum <= 0) {
        return false;
    }
    outDriveLetter = parts[0].toUpper() + QLatin1Char(':');
    outDiscId = parts[1];
    outTrackNumber = trackNum;
    return true;
}

// Sanitize a path component safely for Windows NTFS/FAT32 filesystems.
QString sanitizeWindowsPathSegment(const QString& raw, const QString& fallback = QStringLiteral("Unknown"));

} // namespace cd

Q_DECLARE_METATYPE(cd::CdDriveInfo)
Q_DECLARE_METATYPE(cd::CdToc)
Q_DECLARE_METATYPE(cd::CdMetadata)
