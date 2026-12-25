#include "MetadataReader.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringConverter>

#include "miniaudio.h"

#include <algorithm>
#include <cstring>

namespace core {
namespace {

uint32_t readBE32(const unsigned char* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

uint32_t readBE24(const unsigned char* p) {
    return (static_cast<uint32_t>(p[0]) << 16) |
           (static_cast<uint32_t>(p[1]) << 8) |
           static_cast<uint32_t>(p[2]);
}

uint32_t readLE32(const unsigned char* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

uint16_t readLE16(const unsigned char* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t readSyncSafe32(const unsigned char* p) {
    return ((static_cast<uint32_t>(p[0]) & 0x7Fu) << 21) |
           ((static_cast<uint32_t>(p[1]) & 0x7Fu) << 14) |
           ((static_cast<uint32_t>(p[2]) & 0x7Fu) << 7) |
           (static_cast<uint32_t>(p[3]) & 0x7Fu);
}

int parseLeadingInt(const QString& text) {
    static const QRegularExpression re(QStringLiteral(R"(^\s*(\d+))"));
    const auto match = re.match(text);
    return match.hasMatch() ? match.captured(1).toInt() : 0;
}

int parseYearFromText(const QString& text) {
    static const QRegularExpression re(QStringLiteral(R"(\b((?:19|20)\d{2})\b)"));
    const auto match = re.match(text);
    return match.hasMatch() ? match.captured(1).toInt() : 0;
}

void parseFlac(QFile& file, ParsedTrackMetadata& meta) {
    const QByteArray header = file.read(4);
    if (header != "fLaC") {
        return;
    }

    while (!file.atEnd()) {
        const QByteArray blockHeader = file.read(4);
        if (blockHeader.size() < 4) {
            break;
        }
        const auto* bh = reinterpret_cast<const unsigned char*>(blockHeader.constData());
        const bool isLast = (bh[0] & 0x80u) != 0;
        const uint8_t blockType = bh[0] & 0x7Fu;
        const uint32_t blockSize = readBE24(bh + 1);

        if (blockType == 0 && blockSize >= 34) { // STREAMINFO
            const QByteArray data = file.read(blockSize);
            if (data.size() >= 34) {
                const auto* d = reinterpret_cast<const unsigned char*>(data.constData());
                const uint32_t sr = (static_cast<uint32_t>(d[10]) << 12) |
                                    (static_cast<uint32_t>(d[11]) << 4) |
                                    ((static_cast<uint32_t>(d[12]) >> 4) & 0x0Fu);
                const uint32_t bps = (((static_cast<uint32_t>(d[12]) & 0x01u) << 4) |
                                      ((static_cast<uint32_t>(d[13]) >> 4) & 0x0Fu)) + 1;
                const uint64_t totalSamples =
                    (static_cast<uint64_t>(d[13] & 0x0Fu) << 32) |
                    (static_cast<uint64_t>(d[14]) << 24) |
                    (static_cast<uint64_t>(d[15]) << 16) |
                    (static_cast<uint64_t>(d[16]) << 8) |
                    static_cast<uint64_t>(d[17]);
                meta.sampleRate = static_cast<int>(sr);
                meta.bitDepth = static_cast<int>(bps);
                if (sr > 0 && totalSamples > 0) {
                    meta.durationMs = static_cast<std::int64_t>((totalSamples * 1000ULL) / sr);
                }
            }
        } else if (blockType == 4 && blockSize <= 4 * 1024 * 1024) { // VORBIS_COMMENT
            const QByteArray data = file.read(blockSize);
            if (data.size() >= 8) {
                const auto* d = reinterpret_cast<const unsigned char*>(data.constData());
                size_t pos = 0;
                const uint32_t vendorLen = readLE32(d + pos);
                pos += 4;
                if (pos + vendorLen + 4 <= static_cast<size_t>(data.size())) {
                    pos += vendorLen;
                    const uint32_t commentCount = readLE32(d + pos);
                    pos += 4;
                    for (uint32_t i = 0; i < commentCount && pos + 4 <= static_cast<size_t>(data.size()); ++i) {
                        const uint32_t len = readLE32(d + pos);
                        pos += 4;
                        if (pos + len > static_cast<size_t>(data.size())) {
                            break;
                        }
                        const QString comment = QString::fromUtf8(data.constData() + pos, static_cast<qsizetype>(len));
                        pos += len;
                        const qsizetype eq = comment.indexOf(QLatin1Char('='));
                        if (eq <= 0) {
                            continue;
                        }
                        const QString key = comment.left(eq).trimmed().toUpper();
                        const QString val = comment.mid(eq + 1).trimmed();
                        if (key == QStringLiteral("TITLE")) meta.title = val;
                        else if (key == QStringLiteral("ARTIST")) meta.artist = val;
                        else if (key == QStringLiteral("ALBUMARTIST") || key == QStringLiteral("ALBUM ARTIST")) meta.albumArtist = val;
                        else if (key == QStringLiteral("ALBUM")) meta.album = val;
                        else if (key == QStringLiteral("DATE") || key == QStringLiteral("YEAR")) {
                            const int y = parseYearFromText(val);
                            if (y > 0) meta.year = y;
                        } else if (key == QStringLiteral("TRACKNUMBER")) {
                            meta.trackNumber = parseLeadingInt(val);
                        } else if (key == QStringLiteral("DISCNUMBER") || key == QStringLiteral("DISC")) {
                            const int dn = parseLeadingInt(val);
                            if (dn > 0) meta.discNumber = dn;
                        }
                    }
                }
            }
        } else if (blockType == 6 && meta.embeddedCoverData.isEmpty() && blockSize <= 20 * 1024 * 1024) { // PICTURE
            const QByteArray data = file.read(blockSize);
            if (data.size() >= 32) {
                const auto* d = reinterpret_cast<const unsigned char*>(data.constData());
                size_t pos = 4; // skip picture type
                const uint32_t mimeLen = readBE32(d + pos);
                pos += 4;
                if (pos + mimeLen + 4 <= static_cast<size_t>(data.size())) {
                    const QString mime = QString::fromLatin1(data.constData() + pos, static_cast<qsizetype>(mimeLen));
                    pos += mimeLen;
                    const uint32_t descLen = readBE32(d + pos);
                    pos += 4;
                    if (pos + descLen + 20 <= static_cast<size_t>(data.size())) {
                        pos += descLen + 16; // skip width/height/depth/colors
                        const uint32_t picLen = readBE32(d + pos);
                        pos += 4;
                        if (picLen > 0 && pos + picLen <= static_cast<size_t>(data.size())) {
                            meta.embeddedCoverMime = mime;
                            meta.embeddedCoverData = data.mid(static_cast<qsizetype>(pos), static_cast<qsizetype>(picLen));
                        }
                    }
                }
            }
        } else {
            file.seek(file.pos() + blockSize);
        }

        if (isLast) {
            break;
        }
    }
}

void parseWav(QFile& file, ParsedTrackMetadata& meta) {
    const QByteArray riff = file.read(12);
    if (riff.size() < 12 || riff.left(4) != "RIFF" || riff.mid(8, 4) != "WAVE") {
        return;
    }

    uint32_t byteRate = 0;
    uint32_t dataSize = 0;

    while (!file.atEnd()) {
        const QByteArray chunkHeader = file.read(8);
        if (chunkHeader.size() < 8) {
            break;
        }
        const QByteArray chunkId = chunkHeader.left(4);
        const uint32_t chunkSize = readLE32(reinterpret_cast<const unsigned char*>(chunkHeader.constData()) + 4);
        const qint64 nextPos = file.pos() + chunkSize + (chunkSize & 1u);

        if (chunkId == "fmt " && chunkSize >= 16) {
            const QByteArray fmt = file.read(16);
            if (fmt.size() >= 16) {
                const auto* f = reinterpret_cast<const unsigned char*>(fmt.constData());
                meta.sampleRate = static_cast<int>(readLE32(f + 4));
                byteRate = readLE32(f + 8);
                meta.bitDepth = static_cast<int>(readLE16(f + 14));
            }
        } else if (chunkId == "data") {
            dataSize = chunkSize;
        } else if (chunkId == "LIST" && chunkSize >= 4 && chunkSize <= 2 * 1024 * 1024) {
            const QByteArray listData = file.read(chunkSize);
            if (listData.size() >= 4 && listData.left(4) == "INFO") {
                qsizetype pos = 4;
                while (pos + 8 <= listData.size()) {
                    const QByteArray subId = listData.mid(pos, 4);
                    const uint32_t subSize = readLE32(reinterpret_cast<const unsigned char*>(listData.constData()) + pos + 4);
                    pos += 8;
                    if (pos + static_cast<qsizetype>(subSize) > listData.size()) {
                        break;
                    }
                    QByteArray rawVal = listData.mid(pos, static_cast<qsizetype>(subSize));
                    while (!rawVal.isEmpty() && rawVal.endsWith('\0')) {
                        rawVal.chop(1);
                    }
                    const QString val = QString::fromUtf8(rawVal).trimmed();
                    if (subId == "INAM") meta.title = val;
                    else if (subId == "IART") meta.artist = val;
                    else if (subId == "IPRD") meta.album = val;
                    else if (subId == "ICRD") {
                        const int y = parseYearFromText(val);
                        if (y > 0) meta.year = y;
                    } else if (subId == "ITRK") {
                        meta.trackNumber = parseLeadingInt(val);
                    }
                    pos += static_cast<qsizetype>(subSize + (subSize & 1u));
                }
            }
        }

        if (!file.seek(nextPos)) {
            break;
        }
    }

    if (byteRate > 0 && dataSize > 0) {
        meta.durationMs = static_cast<std::int64_t>((static_cast<uint64_t>(dataSize) * 1000ULL) / byteRate);
    }
}

QString decodeId3Text(const QByteArray& frameData) {
    if (frameData.isEmpty()) {
        return {};
    }
    const uint8_t encoding = static_cast<uint8_t>(frameData[0]);
    QByteArray payload = frameData.mid(1);

    if (encoding == 0) {
        while (!payload.isEmpty() && payload.endsWith('\0')) payload.chop(1);
        return QString::fromLatin1(payload).trimmed();
    }
    if (encoding == 3) {
        while (!payload.isEmpty() && payload.endsWith('\0')) payload.chop(1);
        return QString::fromUtf8(payload).trimmed();
    }
    if (encoding == 1 || encoding == 2) {
        bool bigEndian = (encoding == 2);
        qsizetype offset = 0;
        if (encoding == 1 && payload.size() >= 2) {
            const auto b0 = static_cast<uint8_t>(payload[0]);
            const auto b1 = static_cast<uint8_t>(payload[1]);
            if (b0 == 0xFE && b1 == 0xFF) {
                bigEndian = true;
                offset = 2;
            } else if (b0 == 0xFF && b1 == 0xFE) {
                bigEndian = false;
                offset = 2;
            }
        }
        auto decoder = QStringDecoder(bigEndian ? QStringDecoder::Utf16BE : QStringDecoder::Utf16LE);
        QString decoded = decoder.decode(payload.mid(offset));
        while (!decoded.isEmpty() && decoded.endsWith(QChar(0))) {
            decoded.chop(1);
        }
        return decoded.trimmed();
    }
    return QString::fromUtf8(payload).trimmed();
}

void parseId3v2(QFile& file, ParsedTrackMetadata& meta) {
    const QByteArray header = file.read(10);
    if (header.size() < 10 || header.left(3) != "ID3") {
        return;
    }

    const uint8_t majorVersion = static_cast<uint8_t>(header[3]);
    if (majorVersion != 3 && majorVersion != 4) {
        return;
    }

    const uint32_t tagSize = readSyncSafe32(reinterpret_cast<const unsigned char*>(header.constData()) + 6);
    if (tagSize == 0 || tagSize > 25 * 1024 * 1024) {
        return;
    }

    const QByteArray tagData = file.read(tagSize);
    qsizetype pos = 0;
    while (pos + 10 <= tagData.size()) {
        if (tagData[pos] == '\0') {
            break;
        }
        const QByteArray frameId = tagData.mid(pos, 4);
        const auto* sizePtr = reinterpret_cast<const unsigned char*>(tagData.constData()) + pos + 4;
        const uint32_t frameSize = (majorVersion == 4) ? readSyncSafe32(sizePtr) : readBE32(sizePtr);
        pos += 10;
        if (frameSize == 0 || pos + static_cast<qsizetype>(frameSize) > tagData.size()) {
            break;
        }
        const QByteArray payload = tagData.mid(pos, static_cast<qsizetype>(frameSize));
        pos += static_cast<qsizetype>(frameSize);

        if (frameId == "TIT2") meta.title = decodeId3Text(payload);
        else if (frameId == "TPE1") meta.artist = decodeId3Text(payload);
        else if (frameId == "TPE2") meta.albumArtist = decodeId3Text(payload);
        else if (frameId == "TALB") meta.album = decodeId3Text(payload);
        else if (frameId == "TDRC" || frameId == "TYER") {
            const int y = parseYearFromText(decodeId3Text(payload));
            if (y > 0) meta.year = y;
        } else if (frameId == "TRCK") {
            meta.trackNumber = parseLeadingInt(decodeId3Text(payload));
        } else if (frameId == "TPOS") {
            const int dn = parseLeadingInt(decodeId3Text(payload));
            if (dn > 0) meta.discNumber = dn;
        } else if (frameId == "APIC" && meta.embeddedCoverData.isEmpty() && payload.size() > 4) {
            const uint8_t enc = static_cast<uint8_t>(payload[0]);
            qsizetype mimeEnd = payload.indexOf('\0', 1);
            if (mimeEnd > 1 && mimeEnd + 2 < payload.size()) {
                const QString mime = QString::fromLatin1(payload.mid(1, mimeEnd - 1));
                qsizetype descStart = mimeEnd + 2; // skip null + picture type
                qsizetype imgStart = -1;
                if (enc == 0 || enc == 3) {
                    const qsizetype nullIdx = payload.indexOf('\0', descStart);
                    if (nullIdx >= descStart) {
                        imgStart = nullIdx + 1;
                    }
                } else {
                    for (qsizetype i = descStart; i + 1 < payload.size(); i += 2) {
                        if (payload[i] == '\0' && payload[i + 1] == '\0') {
                            imgStart = i + 2;
                            break;
                        }
                    }
                }
                if (imgStart > 0 && imgStart < payload.size()) {
                    meta.embeddedCoverMime = mime;
                    meta.embeddedCoverData = payload.mid(imgStart);
                }
            }
        }
    }
}

void probeWithMiniAudio(const QString& filePath, ParsedTrackMetadata& meta) {
    ma_decoder decoder;
    ma_decoder_config cfg = ma_decoder_config_init_default();
    const std::wstring widePath = filePath.toStdWString();
    if (ma_decoder_init_file_w(widePath.c_str(), &cfg, &decoder) == MA_SUCCESS) {
        if (meta.sampleRate <= 0) {
            meta.sampleRate = static_cast<int>(decoder.outputSampleRate);
        }
        ma_uint64 totalFrames = 0;
        if (meta.durationMs <= 0 &&
            ma_decoder_get_length_in_pcm_frames(&decoder, &totalFrames) == MA_SUCCESS &&
            decoder.outputSampleRate > 0) {
            meta.durationMs = static_cast<std::int64_t>((totalFrames * 1000ULL) / decoder.outputSampleRate);
        }
        ma_decoder_uninit(&decoder);
    }
}

void applyFilenameFallbacks(const QString& filePath, ParsedTrackMetadata& meta) {
    const QFileInfo fi(filePath);
    const QString baseName = fi.completeBaseName();

    if (meta.trackNumber <= 0 || meta.title.isEmpty() || meta.discNumber <= 1) {
        static const QRegularExpression discRe(QStringLiteral(R"(^\s*(\d)-(\d{1,2})\s*[\.\-_ ]\s*(.+)$)"));
        const auto dm = discRe.match(baseName);
        if (dm.hasMatch()) {
            if (meta.discNumber <= 1) meta.discNumber = std::max(1, dm.captured(1).toInt());
            if (meta.trackNumber <= 0) meta.trackNumber = dm.captured(2).toInt();
            if (meta.title.isEmpty()) meta.title = dm.captured(3).trimmed();
        }
    }

    if (meta.trackNumber <= 0 || meta.title.isEmpty()) {
        static const QRegularExpression re(QStringLiteral(R"(^\s*(\d{1,3})\s*[\.\-_ ]\s*(.+)$)"));
        const auto m = re.match(baseName);
        if (m.hasMatch()) {
            if (meta.trackNumber <= 0) meta.trackNumber = m.captured(1).toInt();
            if (meta.title.isEmpty()) meta.title = m.captured(2).trimmed();
        } else if (meta.title.isEmpty()) {
            meta.title = baseName;
        }
    }

    QDir albumDir = fi.dir();
    const QString folderName = albumDir.dirName();
    if (meta.album.isEmpty()) {
        static const QRegularExpression yearPrefix(QStringLiteral(R"(^\s*((?:19|20)\d{2})\s*[-–_ ]\s*(.+)$)"));
        const auto m = yearPrefix.match(folderName);
        if (m.hasMatch()) {
            if (meta.year <= 0) meta.year = m.captured(1).toInt();
            meta.album = m.captured(2).trimmed();
        } else {
            meta.album = folderName.isEmpty() ? QStringLiteral("未命名专辑") : folderName;
        }
    }
    if (meta.year <= 0) {
        meta.year = parseYearFromText(folderName);
    }

    if (meta.artist.isEmpty() && !meta.albumArtist.isEmpty()) {
        meta.artist = meta.albumArtist;
    }
    if (meta.albumArtist.isEmpty() && !meta.artist.isEmpty()) {
        meta.albumArtist = meta.artist;
    }
    if (meta.albumArtist.isEmpty()) {
        QDir parentDir = albumDir;
        if (parentDir.cdUp() && !parentDir.dirName().isEmpty()) {
            meta.albumArtist = parentDir.dirName();
            meta.artist = parentDir.dirName();
        } else {
            meta.albumArtist = QStringLiteral("未知歌手");
            meta.artist = QStringLiteral("未知歌手");
        }
    }
}

} // namespace

bool MetadataReader::isSupportedAudioFile(const QString& filePath) {
    const QString ext = QFileInfo(filePath).suffix().toLower();
    return ext == QStringLiteral("flac") ||
           ext == QStringLiteral("wav") ||
           ext == QStringLiteral("mp3");
}

ParsedTrackMetadata MetadataReader::read(const QString& filePath) {
    ParsedTrackMetadata meta;
    const QString ext = QFileInfo(filePath).suffix().toLower();
    meta.codec = ext.toUpper();

    QFile file(filePath);
    if (file.open(QIODevice::ReadOnly)) {
        if (ext == QStringLiteral("flac")) {
            parseFlac(file, meta);
        } else if (ext == QStringLiteral("wav")) {
            parseWav(file, meta);
        } else if (ext == QStringLiteral("mp3")) {
            parseId3v2(file, meta);
            meta.bitDepth = 16;
        }
        file.close();
    }

    if (meta.durationMs <= 0 || meta.sampleRate <= 0) {
        probeWithMiniAudio(filePath, meta);
    }

    applyFilenameFallbacks(filePath, meta);
    return meta;
}

QString MetadataReader::findFolderCover(const QString& folderPath) {
    const QDir dir(folderPath);
    const QStringList preferredNames = {
        QStringLiteral("cover"),
        QStringLiteral("folder"),
        QStringLiteral("front"),
        QStringLiteral("album"),
        QStringLiteral("artwork")
    };
    const QStringList exts = {
        QStringLiteral("jpg"),
        QStringLiteral("jpeg"),
        QStringLiteral("png")
    };

    for (const QString& name : preferredNames) {
        for (const QString& ext : exts) {
            const QString candidate = dir.filePath(name + QLatin1Char('.') + ext);
            if (QFileInfo::exists(candidate)) {
                return candidate;
            }
        }
    }

    // Fallback: any image in the album folder
    const QFileInfoList images = dir.entryInfoList(
        {QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"), QStringLiteral("*.png")},
        QDir::Files,
        QDir::Name
    );
    if (!images.isEmpty()) {
        return images.first().absoluteFilePath();
    }
    return {};
}

namespace {

QString decodeId3RawString(uint8_t encoding, const QByteArray& raw) {
    QByteArray payload = raw;
    if (encoding == 0) {
        while (!payload.isEmpty() && payload.endsWith('\0')) payload.chop(1);
        return QString::fromLatin1(payload);
    }
    if (encoding == 3) {
        while (!payload.isEmpty() && payload.endsWith('\0')) payload.chop(1);
        return QString::fromUtf8(payload);
    }
    if (encoding == 1 || encoding == 2) {
        bool bigEndian = (encoding == 2);
        qsizetype offset = 0;
        if (encoding == 1 && payload.size() >= 2) {
            const auto b0 = static_cast<uint8_t>(payload[0]);
            const auto b1 = static_cast<uint8_t>(payload[1]);
            if (b0 == 0xFE && b1 == 0xFF) {
                bigEndian = true;
                offset = 2;
            } else if (b0 == 0xFF && b1 == 0xFE) {
                bigEndian = false;
                offset = 2;
            }
        }
        auto decoder = QStringDecoder(bigEndian ? QStringDecoder::Utf16BE : QStringDecoder::Utf16LE);
        QString decoded = decoder.decode(payload.mid(offset));
        while (!decoded.isEmpty() && decoded.endsWith(QChar(0))) {
            decoded.chop(1);
        }
        return decoded;
    }
    return QString::fromUtf8(payload);
}

QString readFlacEmbeddedLyrics(QFile& file) {
    if (file.read(4) != "fLaC") {
        return {};
    }
    QString synced;
    QString generic;
    QString unsynced;

    while (!file.atEnd()) {
        const QByteArray blockHeader = file.read(4);
        if (blockHeader.size() < 4) break;
        const auto* bh = reinterpret_cast<const unsigned char*>(blockHeader.constData());
        const bool isLast = (bh[0] & 0x80u) != 0;
        const uint8_t blockType = bh[0] & 0x7Fu;
        const uint32_t blockSize = readBE24(bh + 1);

        if (blockType == 4 && blockSize <= 4 * 1024 * 1024) { // VORBIS_COMMENT
            const QByteArray data = file.read(blockSize);
            if (data.size() >= 8) {
                const auto* d = reinterpret_cast<const unsigned char*>(data.constData());
                size_t pos = 0;
                const uint32_t vendorLen = readLE32(d + pos);
                pos += 4;
                if (pos + vendorLen + 4 <= static_cast<size_t>(data.size())) {
                    pos += vendorLen;
                    const uint32_t commentCount = readLE32(d + pos);
                    pos += 4;
                    for (uint32_t i = 0; i < commentCount && pos + 4 <= static_cast<size_t>(data.size()); ++i) {
                        const uint32_t len = readLE32(d + pos);
                        pos += 4;
                        if (pos + len > static_cast<size_t>(data.size())) break;
                        const QString comment = QString::fromUtf8(data.constData() + pos, static_cast<qsizetype>(len));
                        pos += len;
                        const qsizetype eq = comment.indexOf(QLatin1Char('='));
                        if (eq <= 0) continue;
                        const QString key = comment.left(eq).trimmed().toUpper();
                        const QString val = comment.mid(eq + 1);
                        if (val.trimmed().isEmpty()) continue;

                        if (key == QStringLiteral("SYNCEDLYRICS")) {
                            synced = val;
                        } else if (key == QStringLiteral("LYRICS") && generic.isEmpty()) {
                            generic = val;
                        } else if (key == QStringLiteral("UNSYNCEDLYRICS") && unsynced.isEmpty()) {
                            unsynced = val;
                        }
                    }
                }
            }
            break;
        } else {
            file.seek(file.pos() + blockSize);
        }

        if (isLast) break;
    }

    if (!synced.isEmpty()) return synced;
    if (!generic.isEmpty()) return generic;
    return unsynced;
}

QString readMp3EmbeddedLyrics(QFile& file) {
    const QByteArray header = file.read(10);
    if (header.size() < 10 || header.left(3) != "ID3") {
        return {};
    }
    const uint8_t majorVersion = static_cast<uint8_t>(header[3]);
    if (majorVersion != 3 && majorVersion != 4) {
        return {};
    }
    const uint32_t tagSize = readSyncSafe32(reinterpret_cast<const unsigned char*>(header.constData()) + 6);
    if (tagSize == 0 || tagSize > 25 * 1024 * 1024) {
        return {};
    }

    const QByteArray tagData = file.read(tagSize);
    QString usltLyrics;
    QString txxxLyrics;
    qsizetype pos = 0;

    while (pos + 10 <= tagData.size()) {
        if (tagData[pos] == '\0') break;
        const QByteArray frameId = tagData.mid(pos, 4);
        const auto* sizePtr = reinterpret_cast<const unsigned char*>(tagData.constData()) + pos + 4;
        const uint32_t frameSize = (majorVersion == 4) ? readSyncSafe32(sizePtr) : readBE32(sizePtr);
        pos += 10;
        if (frameSize == 0 || pos + static_cast<qsizetype>(frameSize) > tagData.size()) break;
        const QByteArray payload = tagData.mid(pos, static_cast<qsizetype>(frameSize));
        pos += static_cast<qsizetype>(frameSize);

        if (frameId == "USLT" && payload.size() > 5) {
            const uint8_t enc = static_cast<uint8_t>(payload[0]);
            // Bytes 1..3 are ISO-639-2 language code, byte 4+ is null-terminated descriptor + lyrics text
            qsizetype lyricsStart = -1;
            if (enc == 0 || enc == 3) {
                const qsizetype nullIdx = payload.indexOf('\0', 4);
                lyricsStart = (nullIdx >= 4) ? (nullIdx + 1) : 4;
            } else {
                for (qsizetype i = 4; i + 1 < payload.size(); i += 2) {
                    if (payload[i] == '\0' && payload[i + 1] == '\0') {
                        lyricsStart = i + 2;
                        break;
                    }
                }
                if (lyricsStart < 0) lyricsStart = 4;
            }
            if (lyricsStart < payload.size()) {
                const QString text = decodeId3RawString(enc, payload.mid(lyricsStart));
                if (!text.trimmed().isEmpty()) {
                    usltLyrics = text;
                    break;
                }
            }
        } else if (frameId == "TXXX" && payload.size() > 2 && txxxLyrics.isEmpty()) {
            const uint8_t enc = static_cast<uint8_t>(payload[0]);
            qsizetype splitIdx = -1;
            qsizetype valStart = -1;
            if (enc == 0 || enc == 3) {
                splitIdx = payload.indexOf('\0', 1);
                if (splitIdx >= 1) valStart = splitIdx + 1;
            } else {
                for (qsizetype i = 1; i + 1 < payload.size(); i += 2) {
                    if (payload[i] == '\0' && payload[i + 1] == '\0') {
                        splitIdx = i;
                        valStart = i + 2;
                        break;
                    }
                }
            }
            if (splitIdx > 1 && valStart > 0 && valStart < payload.size()) {
                const QString desc = decodeId3RawString(enc, payload.mid(1, splitIdx - 1)).trimmed().toUpper();
                if (desc == QStringLiteral("LYRICS") || desc == QStringLiteral("SYNCEDLYRICS") || desc == QStringLiteral("UNSYNCEDLYRICS")) {
                    const QString text = decodeId3RawString(enc, payload.mid(valStart));
                    if (!text.trimmed().isEmpty()) {
                        txxxLyrics = text;
                    }
                }
            }
        }
    }

    return !usltLyrics.isEmpty() ? usltLyrics : txxxLyrics;
}

} // namespace

QString MetadataReader::readEmbeddedLyrics(const QString& filePath) {
    if (filePath.isEmpty()) {
        return {};
    }
    const QString ext = QFileInfo(filePath).suffix().toLower();
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }

    if (ext == QStringLiteral("flac")) {
        return readFlacEmbeddedLyrics(file);
    }
    if (ext == QStringLiteral("mp3")) {
        return readMp3EmbeddedLyrics(file);
    }
    return {};
}

} // namespace core
