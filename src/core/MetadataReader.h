#pragma once

#include <QByteArray>
#include <QString>
#include <cstdint>

namespace core {

struct ParsedTrackMetadata {
    QString title;
    QString artist;
    QString albumArtist;
    QString album;
    int year = 0;
    int discNumber = 1;
    int trackNumber = 0;
    std::int64_t durationMs = 0;
    int sampleRate = 0;
    int bitDepth = 0;
    QString codec;
    QByteArray embeddedCoverData;
    QString embeddedCoverMime;
};

class MetadataReader {
public:
    static bool isSupportedAudioFile(const QString& filePath);
    static ParsedTrackMetadata read(const QString& filePath);
    static QString findFolderCover(const QString& folderPath);
    static QString readEmbeddedLyrics(const QString& filePath);
};

} // namespace core
