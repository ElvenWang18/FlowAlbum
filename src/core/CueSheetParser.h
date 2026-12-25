#pragma once

#include <QDir>
#include <QString>
#include <QStringList>
#include <QVector>
#include <cstdint>

namespace core {

struct CueSheetTrack {
    int trackNumber = 0;
    QString title;
    QString performer;
    QString audioFilePath;      // Resolved absolute audio file path on disk
    std::int64_t startMs = 0;   // INDEX 01 timestamp in milliseconds
    std::int64_t endMs = 0;     // Next track's startMs on same audio file, or 0 for EOF
    std::int64_t pregapMs = 0;  // Optional INDEX 00 timestamp in milliseconds
};

struct CueSheetAlbum {
    QString cueFilePath;
    QString title;
    QString performer;
    int year = 0;
    QString genre;
    QStringList referencedAudioFiles;
    QVector<CueSheetTrack> tracks;
};

class CueSheetParser {
public:
    static bool parseCueFile(const QString& cuePath, CueSheetAlbum& outAlbum);
    static std::int64_t parseCueTimestampMs(const QString& mmssff);
    static QString resolveCueAudioFile(const QDir& cueDir,
                                       const QString& declaredFileName,
                                       const QString& cueBaseName);
};

} // namespace core
