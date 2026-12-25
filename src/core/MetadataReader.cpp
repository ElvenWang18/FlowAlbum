#include "MetadataReader.h"

#include "Types.h"
#include "audio/UniversalTrackSource.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QStringConverter>

#include "miniaudio.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#ifdef FLOWALBUM_HAS_TAGLIB
#include <aifffile.h>
#include <aiffproperties.h>
#include <apefile.h>
#include <apeitem.h>
#include <apeproperties.h>
#include <apetag.h>
#include <asfattribute.h>
#include <asffile.h>
#include <asfproperties.h>
#include <asftag.h>
#include <audioproperties.h>
#include <dsffile.h>
#include <dsfproperties.h>
#include <fileref.h>
#include <flacfile.h>
#include <flacproperties.h>
#include <id3v2tag.h>
#include <mp4file.h>
#include <mp4item.h>
#include <mp4properties.h>
#include <mp4tag.h>
#include <mpegfile.h>
#include <mpegproperties.h>
#include <opusfile.h>
#include <opusproperties.h>
#include <synchronizedlyricsframe.h>
#include <tag.h>
#include <tbytevector.h>
#include <textidentificationframe.h>
#include <tpropertymap.h>
#include <trueaudiofile.h>
#include <trueaudioproperties.h>
#include <tstring.h>
#include <tstringlist.h>
#include <tvariant.h>
#include <unsynchronizedlyricsframe.h>
#include <vorbisfile.h>
#include <vorbisproperties.h>
#include <wavfile.h>
#include <wavpackfile.h>
#include <wavpackproperties.h>
#include <wavproperties.h>
#include <xiphcomment.h>
#endif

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

QString decodeLegacyLatin1OrGbk(const QByteArray& raw) {
    QByteArray payload = raw;
    while (!payload.isEmpty() && payload.endsWith('\0')) {
        payload.chop(1);
    }
    if (payload.isEmpty()) {
        return {};
    }

    bool hasHighByte = false;
    for (const char ch : payload) {
        if (static_cast<unsigned char>(ch) >= 0x80u) {
            hasHighByte = true;
            break;
        }
    }
    if (!hasHighByte) {
        return QString::fromLatin1(payload);
    }

    // First check if a tagger wrote valid UTF-8 while setting ID3 encoding byte = 0
    {
        QStringDecoder utf8Decoder(QStringDecoder::Utf8);
        const QString decoded = utf8Decoder.decode(payload);
        if (!utf8Decoder.hasError() && !decoded.contains(QChar(0xFFFD))) {
            return decoded;
        }
    }

#ifdef _WIN32
    auto tryCodePage = [&payload](UINT cp, DWORD flags, QString& out) -> bool {
        const int needed = MultiByteToWideChar(cp, flags, payload.constData(), static_cast<int>(payload.size()), nullptr, 0);
        if (needed <= 0) return false;
        std::wstring wide(static_cast<size_t>(needed), L'\0');
        if (MultiByteToWideChar(cp, flags, payload.constData(), static_cast<int>(payload.size()), wide.data(), needed) <= 0) {
            return false;
        }
        out = QString::fromStdWString(wide);
        return true;
    };

    QString decoded;
    // Try strict GB18030 (54936) then strict GBK (936); genuine Western Latin1 accented single bytes
    // fail MB_ERR_INVALID_CHARS and safely fall back to ISO-8859-1 below.
    if (tryCodePage(54936, MB_ERR_INVALID_CHARS, decoded) ||
        tryCodePage(936, MB_ERR_INVALID_CHARS, decoded)) {
        return decoded;
    }
    // If local system ANSI code page is non-Latin1 (e.g. Shift-JIS / Big5 / EUC-KR), try strict CP_ACP
    const UINT acp = GetACP();
    if (acp != 1252 && tryCodePage(acp, MB_ERR_INVALID_CHARS, decoded)) {
        return decoded;
    }
#else
    {
        QStringDecoder sysDecoder(QStringDecoder::System);
        const QString decoded = sysDecoder.decode(payload);
        if (!sysDecoder.hasError() && !decoded.contains(QChar(0xFFFD))) {
            return decoded;
        }
    }
#endif

    return QString::fromLatin1(payload);
}

QString decodeId3Text(const QByteArray& frameData) {
    if (frameData.isEmpty()) {
        return {};
    }
    const uint8_t encoding = static_cast<uint8_t>(frameData[0]);
    QByteArray payload = frameData.mid(1);

    if (encoding == 0) {
        return decodeLegacyLatin1OrGbk(payload).trimmed();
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

// =============================================================================
// UNIVERSAL NATIVE FORMAT PARSERS (MP4/M4A/ALAC/AAC, OGG/Opus, AIFF, APEv2, DSF, ffprobe)
// =============================================================================

uint16_t readBE16(const unsigned char* p) {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | static_cast<uint16_t>(p[1]));
}

uint64_t readBE64(const unsigned char* p) {
    return (static_cast<uint64_t>(readBE32(p)) << 32) | static_cast<uint64_t>(readBE32(p + 4));
}

uint64_t readLE64(const unsigned char* p) {
    return static_cast<uint64_t>(readLE32(p)) | (static_cast<uint64_t>(readLE32(p + 4)) << 32);
}

void parseMp4Ilst(const QByteArray& ilstData, ParsedTrackMetadata& meta, QString* outLyrics = nullptr) {
    qsizetype pos = 0;
    const auto* d = reinterpret_cast<const unsigned char*>(ilstData.constData());
    while (pos + 8 <= ilstData.size()) {
        const uint32_t atomSize = readBE32(d + pos);
        if (atomSize < 8 || pos + static_cast<qsizetype>(atomSize) > ilstData.size()) break;
        const QByteArray atomType = ilstData.mid(pos + 4, 4);

        // Find child 'data' atom inside this metadata entry
        qsizetype cpos = pos + 8;
        const qsizetype cend = pos + static_cast<qsizetype>(atomSize);
        while (cpos + 16 <= cend) {
            const uint32_t cSize = readBE32(d + cpos);
            if (cSize < 16 || cpos + static_cast<qsizetype>(cSize) > cend) break;
            if (ilstData.mid(cpos + 4, 4) == "data") {
                const uint32_t dataType = readBE32(d + cpos + 8);
                const QByteArray val = ilstData.mid(cpos + 16, static_cast<qsizetype>(cSize) - 16);
                const QString strVal = QString::fromUtf8(val).trimmed();

                if (atomType == "\xA9" "nam") meta.title = strVal;
                else if (atomType == "\xA9" "ART") meta.artist = strVal;
                else if (atomType == "aART") meta.albumArtist = strVal;
                else if (atomType == "\xA9" "alb") meta.album = strVal;
                else if (atomType == "\xA9" "day") {
                    const int y = parseYearFromText(strVal);
                    if (y > 0) meta.year = y;
                } else if (atomType == "\xA9" "lyr" && outLyrics) {
                    *outLyrics = QString::fromUtf8(val);
                } else if (atomType == "trkn" && val.size() >= 4) {
                    const int tn = readBE16(reinterpret_cast<const unsigned char*>(val.constData()) + 2);
                    if (tn > 0) meta.trackNumber = tn;
                } else if (atomType == "disk" && val.size() >= 4) {
                    const int dn = readBE16(reinterpret_cast<const unsigned char*>(val.constData()) + 2);
                    if (dn > 0) meta.discNumber = dn;
                } else if (atomType == "covr" && meta.embeddedCoverData.isEmpty() && !val.isEmpty()) {
                    meta.embeddedCoverData = val;
                    meta.embeddedCoverMime = (dataType == 14) ? QStringLiteral("image/png") : QStringLiteral("image/jpeg");
                }
                break;
            }
            cpos += static_cast<qsizetype>(cSize);
        }
        pos += static_cast<qsizetype>(atomSize);
    }
}

void walkMp4Boxes(QFile& file, qint64 startOffset, qint64 endOffset, ParsedTrackMetadata& meta, QString* outLyrics = nullptr, int depth = 0) {
    if (depth > 8) return;
    qint64 pos = startOffset;
    while (pos + 8 <= endOffset) {
        if (!file.seek(pos)) break;
        const QByteArray hdr = file.read(8);
        if (hdr.size() < 8) break;
        const auto* h = reinterpret_cast<const unsigned char*>(hdr.constData());
        uint64_t boxSize = readBE32(h);
        const QByteArray boxType = hdr.mid(4, 4);
        qint64 payloadStart = pos + 8;
        if (boxSize == 1) {
            const QByteArray ext = file.read(8);
            if (ext.size() < 8) break;
            boxSize = readBE64(reinterpret_cast<const unsigned char*>(ext.constData()));
            payloadStart = pos + 16;
        } else if (boxSize == 0) {
            boxSize = static_cast<uint64_t>(endOffset - pos);
        }
        if (boxSize < 8 || pos + static_cast<qint64>(boxSize) > endOffset) break;
        const qint64 boxEnd = pos + static_cast<qint64>(boxSize);
        const qint64 payloadLen = boxEnd - payloadStart;

        if (boxType == "moov" || boxType == "trak" || boxType == "mdia" ||
            boxType == "minf" || boxType == "stbl" || boxType == "udta") {
            walkMp4Boxes(file, payloadStart, boxEnd, meta, outLyrics, depth + 1);
        } else if (boxType == "meta" && payloadLen > 4) {
            walkMp4Boxes(file, payloadStart + 4, boxEnd, meta, outLyrics, depth + 1);
        } else if (boxType == "ilst" && payloadLen > 0 && payloadLen <= 24 * 1024 * 1024) {
            file.seek(payloadStart);
            parseMp4Ilst(file.read(payloadLen), meta, outLyrics);
        } else if (boxType == "mvhd" && payloadLen >= 20 && meta.durationMs <= 0) {
            file.seek(payloadStart);
            const QByteArray data = file.read(std::min<qint64>(payloadLen, 36));
            if (data.size() >= 20) {
                const auto* d = reinterpret_cast<const unsigned char*>(data.constData());
                const uint8_t ver = d[0];
                if (ver == 1 && data.size() >= 32) {
                    const uint32_t timescale = readBE32(d + 20);
                    const uint64_t duration = readBE64(d + 24);
                    if (timescale > 0) meta.durationMs = static_cast<std::int64_t>((duration * 1000ULL) / timescale);
                } else if (ver == 0) {
                    const uint32_t timescale = readBE32(d + 12);
                    const uint32_t duration = readBE32(d + 16);
                    if (timescale > 0) meta.durationMs = static_cast<std::int64_t>((static_cast<uint64_t>(duration) * 1000ULL) / timescale);
                }
            }
        } else if (boxType == "stsd" && payloadLen >= 36) {
            file.seek(payloadStart + 8);
            const QByteArray entry = file.read(std::min<qint64>(payloadLen - 8, 96));
            if (entry.size() >= 36) {
                const auto* e = reinterpret_cast<const unsigned char*>(entry.constData());
                const QByteArray fmt = entry.mid(4, 4);
                if (fmt == "alac") {
                    meta.codec = QStringLiteral("ALAC");
                    meta.bitDepth = 16;
                } else if (fmt == "mp4a") {
                    meta.codec = QStringLiteral("AAC");
                    meta.bitDepth = 16;
                } else if (fmt == "fLaC") {
                    meta.codec = QStringLiteral("FLAC");
                } else if (fmt == "Opus") {
                    meta.codec = QStringLiteral("OPUS");
                }
                if (fmt == "alac" || fmt == "mp4a" || fmt == "fLaC" || fmt == "Opus") {
                    const uint16_t sampleSize = readBE16(e + 26);
                    const uint32_t srFixed = readBE32(e + 32);
                    const int sr = static_cast<int>(srFixed >> 16);
                    if (sr >= 8000 && sr <= 384000) meta.sampleRate = sr;
                    if (sampleSize >= 8 && sampleSize <= 32) meta.bitDepth = sampleSize;
                }
            }
        }
        pos = boxEnd;
    }
}

void parseMp4(QFile& file, ParsedTrackMetadata& meta) {
    walkMp4Boxes(file, 0, file.size(), meta, nullptr, 0);
}

void parseVorbisCommentBlock(const QByteArray& data, ParsedTrackMetadata& meta, QString* outLyrics = nullptr) {
    if (data.size() < 8) return;
    const auto* d = reinterpret_cast<const unsigned char*>(data.constData());
    size_t pos = 0;
    const uint32_t vendorLen = readLE32(d + pos);
    pos += 4;
    if (pos + vendorLen + 4 > static_cast<size_t>(data.size())) return;
    pos += vendorLen;
    const uint32_t count = readLE32(d + pos);
    pos += 4;
    for (uint32_t i = 0; i < count && pos + 4 <= static_cast<size_t>(data.size()); ++i) {
        const uint32_t len = readLE32(d + pos);
        pos += 4;
        if (pos + len > static_cast<size_t>(data.size())) break;
        const QString comment = QString::fromUtf8(data.constData() + pos, static_cast<qsizetype>(len));
        pos += len;
        const qsizetype eq = comment.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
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
        } else if (outLyrics && (key == QStringLiteral("SYNCEDLYRICS") || key == QStringLiteral("LYRICS") || key == QStringLiteral("UNSYNCEDLYRICS"))) {
            if (outLyrics->isEmpty() || key == QStringLiteral("SYNCEDLYRICS")) {
                *outLyrics = comment.mid(eq + 1);
            }
        } else if (key == QStringLiteral("METADATA_BLOCK_PICTURE") && meta.embeddedCoverData.isEmpty()) {
            const QByteArray pic = QByteArray::fromBase64(val.toLatin1());
            if (pic.size() >= 32) {
                const auto* pd = reinterpret_cast<const unsigned char*>(pic.constData());
                size_t p = 4;
                const uint32_t mimeLen = readBE32(pd + p); p += 4;
                if (p + mimeLen + 4 <= static_cast<size_t>(pic.size())) {
                    const QString mime = QString::fromLatin1(pic.constData() + p, static_cast<qsizetype>(mimeLen));
                    p += mimeLen;
                    const uint32_t descLen = readBE32(pd + p); p += 4;
                    if (p + descLen + 20 <= static_cast<size_t>(pic.size())) {
                        p += descLen + 16;
                        const uint32_t picLen = readBE32(pd + p); p += 4;
                        if (picLen > 0 && p + picLen <= static_cast<size_t>(pic.size())) {
                            meta.embeddedCoverMime = mime;
                            meta.embeddedCoverData = pic.mid(static_cast<qsizetype>(p), static_cast<qsizetype>(picLen));
                        }
                    }
                }
            }
        }
    }
}

void parseOgg(QFile& file, ParsedTrackMetadata& meta, QString* outLyrics = nullptr) {
    // Read initial header packets (first ~128 KB) for codec info + VorbisComment / OpusTags
    const QByteArray head = file.read(std::min<qint64>(file.size(), 256 * 1024));
    if (head.size() < 32 || head.left(4) != "OggS") return;

    bool isOpus = false;
    QByteArray assembledPackets;
    qsizetype pos = 0;
    int pagesRead = 0;
    while (pos + 27 <= head.size() && pagesRead < 16) {
        if (head.mid(pos, 4) != "OggS") break;
        const uint8_t segCount = static_cast<uint8_t>(head[pos + 26]);
        if (pos + 27 + segCount > head.size()) break;
        int bodySize = 0;
        for (int i = 0; i < segCount; ++i) {
            bodySize += static_cast<uint8_t>(head[pos + 27 + i]);
        }
        const qsizetype bodyStart = pos + 27 + segCount;
        if (bodyStart + bodySize > head.size()) break;
        const QByteArray pagePayload = head.mid(bodyStart, bodySize);

        if (pagesRead == 0) {
            if (pagePayload.size() >= 19 && pagePayload.left(8) == "OpusHead") {
                isOpus = true;
                meta.codec = QStringLiteral("OPUS");
                meta.sampleRate = 48000;
                meta.bitDepth = 16;
            } else if (pagePayload.size() >= 16 && pagePayload.left(7) == "\x01vorbis") {
                meta.codec = QStringLiteral("OGG");
                meta.sampleRate = static_cast<int>(readLE32(reinterpret_cast<const unsigned char*>(pagePayload.constData()) + 12));
                meta.bitDepth = 16;
            }
        } else {
            assembledPackets.append(pagePayload);
        }
        pos = bodyStart + bodySize;
        ++pagesRead;
    }

    const qsizetype opusTagIdx = assembledPackets.indexOf("OpusTags");
    if (opusTagIdx >= 0) {
        parseVorbisCommentBlock(assembledPackets.mid(opusTagIdx + 8), meta, outLyrics);
    } else {
        const qsizetype vorbisTagIdx = assembledPackets.indexOf("\x03vorbis");
        if (vorbisTagIdx >= 0) {
            parseVorbisCommentBlock(assembledPackets.mid(vorbisTagIdx + 7), meta, outLyrics);
        }
    }

    // Read last 64 KB to find the final OggS granule position for exact duration
    const qint64 tailSize = std::min<qint64>(file.size(), 65536);
    if (file.seek(file.size() - tailSize)) {
        const QByteArray tail = file.read(tailSize);
        const qsizetype lastOgg = tail.lastIndexOf("OggS");
        if (lastOgg >= 0 && lastOgg + 14 <= tail.size()) {
            const uint64_t granule = readLE64(reinterpret_cast<const unsigned char*>(tail.constData()) + lastOgg + 6);
            const int sr = isOpus ? 48000 : meta.sampleRate;
            if (sr > 0 && granule > 0 && granule < (1ULL << 60)) {
                meta.durationMs = static_cast<std::int64_t>((granule * 1000ULL) / static_cast<uint64_t>(sr));
            }
        }
    }
}

double readIeeeExtended80(const unsigned char b[10]) {
    const int sign = (b[0] & 0x80) ? -1 : 1;
    const int expon = ((b[0] & 0x7F) << 8) | b[1];
    const uint64_t hi = readBE32(b + 2);
    const uint64_t lo = readBE32(b + 6);
    if (expon == 0 && hi == 0 && lo == 0) return 0.0;
    const double mant = static_cast<double>(hi) * 4294967296.0 + static_cast<double>(lo);
    return sign * std::ldexp(mant, expon - 16383 - 63);
}

void parseAiff(QFile& file, ParsedTrackMetadata& meta) {
    const QByteArray hdr = file.read(12);
    if (hdr.size() < 12 || hdr.left(4) != "FORM" || (hdr.mid(8, 4) != "AIFF" && hdr.mid(8, 4) != "AIFC")) {
        return;
    }
    meta.codec = QStringLiteral("AIFF");
    while (!file.atEnd()) {
        const QByteArray ch = file.read(8);
        if (ch.size() < 8) break;
        const QByteArray id = ch.left(4);
        const uint32_t sz = readBE32(reinterpret_cast<const unsigned char*>(ch.constData()) + 4);
        const qint64 nextPos = file.pos() + sz + (sz & 1u);
        if (id == "COMM" && sz >= 18) {
            const QByteArray d = file.read(18);
            if (d.size() >= 18) {
                const auto* p = reinterpret_cast<const unsigned char*>(d.constData());
                const uint32_t frames = readBE32(p + 2);
                const uint16_t bps = readBE16(p + 6);
                const double sr = readIeeeExtended80(p + 8);
                meta.bitDepth = bps;
                if (sr >= 8000.0 && sr <= 384000.0) {
                    meta.sampleRate = static_cast<int>(std::llround(sr));
                    meta.durationMs = static_cast<std::int64_t>((static_cast<double>(frames) * 1000.0) / sr);
                }
            }
        } else if (id == "ID3 " && sz > 10 && sz <= 20 * 1024 * 1024) {
            parseId3v2(file, meta);
        }
        if (!file.seek(nextPos)) break;
    }
}

void parseDsf(QFile& file, ParsedTrackMetadata& meta) {
    const QByteArray dsdHdr = file.read(28);
    if (dsdHdr.size() < 28 || dsdHdr.left(4) != "DSD ") return;
    const auto* dh = reinterpret_cast<const unsigned char*>(dsdHdr.constData());
    const uint64_t metaOffset = readLE64(dh + 20);

    const QByteArray fmtHdr = file.read(52);
    if (fmtHdr.size() >= 52 && fmtHdr.left(4) == "fmt ") {
        const auto* fh = reinterpret_cast<const unsigned char*>(fmtHdr.constData());
        const uint32_t sr = readLE32(fh + 28);
        const uint32_t bps = readLE32(fh + 32);
        const uint64_t sampleCount = readLE64(fh + 36);
        meta.codec = QStringLiteral("DSD");
        meta.sampleRate = static_cast<int>(sr);
        meta.bitDepth = static_cast<int>(bps > 0 ? bps : 1);
        if (sr > 0 && sampleCount > 0) {
            meta.durationMs = static_cast<std::int64_t>((sampleCount * 1000ULL) / sr);
        }
    }

    if (metaOffset > 0 && static_cast<qint64>(metaOffset) < file.size()) {
        if (file.seek(static_cast<qint64>(metaOffset))) {
            parseId3v2(file, meta);
        }
    }
}

void parseApeV2Footer(QFile& file, ParsedTrackMetadata& meta) {
    // APEv2 footer is 32 bytes at EOF (or 128 bytes before EOF if ID3v1 is also present)
    if (file.size() < 64) return;
    qint64 footerPos = file.size() - 32;
    file.seek(footerPos);
    QByteArray footer = file.read(32);
    if (footer.size() < 32 || footer.left(8) != "APETAGEX") {
        if (file.size() >= 160) {
            footerPos = file.size() - 160;
            file.seek(footerPos);
            footer = file.read(32);
        }
    }
    if (footer.size() < 32 || footer.left(8) != "APETAGEX") return;

    const auto* f = reinterpret_cast<const unsigned char*>(footer.constData());
    const uint32_t tagSize = readLE32(f + 12); // includes 32-byte footer, excludes optional header
    const uint32_t itemCount = readLE32(f + 16);
    if (tagSize <= 32 || tagSize > 20 * 1024 * 1024 || itemCount == 0 || itemCount > 256) return;

    const qint64 itemsStart = footerPos + 32 - static_cast<qint64>(tagSize);
    if (itemsStart < 0 || !file.seek(itemsStart)) return;
    const QByteArray payload = file.read(static_cast<qint64>(tagSize) - 32);
    const auto* d = reinterpret_cast<const unsigned char*>(payload.constData());

    qsizetype pos = 0;
    for (uint32_t i = 0; i < itemCount && pos + 9 <= payload.size(); ++i) {
        const uint32_t valLen = readLE32(d + pos);
        const uint32_t flags = readLE32(d + pos + 4);
        pos += 8;
        const qsizetype nullIdx = payload.indexOf('\0', pos);
        if (nullIdx < 0) break;
        const QString key = QString::fromLatin1(payload.mid(pos, nullIdx - pos)).trimmed().toUpper();
        pos = nullIdx + 1;
        if (pos + static_cast<qsizetype>(valLen) > payload.size()) break;
        const QByteArray rawVal = payload.mid(pos, static_cast<qsizetype>(valLen));
        pos += static_cast<qsizetype>(valLen);

        const uint32_t itemType = (flags >> 1) & 0x3u;
        if (itemType == 0) { // UTF-8 text
            const QString val = QString::fromUtf8(rawVal).trimmed();
            if (key == QStringLiteral("TITLE")) meta.title = val;
            else if (key == QStringLiteral("ARTIST")) meta.artist = val;
            else if (key == QStringLiteral("ALBUM ARTIST") || key == QStringLiteral("ALBUMARTIST")) meta.albumArtist = val;
            else if (key == QStringLiteral("ALBUM")) meta.album = val;
            else if (key == QStringLiteral("YEAR") || key == QStringLiteral("DATE")) {
                const int y = parseYearFromText(val);
                if (y > 0) meta.year = y;
            } else if (key == QStringLiteral("TRACK")) {
                meta.trackNumber = parseLeadingInt(val);
            } else if (key == QStringLiteral("DISC") || key == QStringLiteral("DISCNUMBER")) {
                const int dn = parseLeadingInt(val);
                if (dn > 0) meta.discNumber = dn;
            }
        } else if (itemType == 1 && key.startsWith(QStringLiteral("COVER ART")) && meta.embeddedCoverData.isEmpty()) {
            // Binary APE cover: null-terminated filename followed by raw image bytes
            const qsizetype sep = rawVal.indexOf('\0');
            if (sep >= 0 && sep + 1 < rawVal.size()) {
                const QString fname = QString::fromUtf8(rawVal.left(sep)).toLower();
                meta.embeddedCoverMime = fname.endsWith(QStringLiteral(".png"))
                                             ? QStringLiteral("image/png")
                                             : QStringLiteral("image/jpeg");
                meta.embeddedCoverData = rawVal.mid(sep + 1);
            }
        }
    }
}

void probeWithFfprobe(const QString& filePath, ParsedTrackMetadata& meta) {
    QString ffprobeExe = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("ffprobe.exe"));
    if (!QFileInfo::exists(ffprobeExe)) {
        ffprobeExe = QStandardPaths::findExecutable(QStringLiteral("ffprobe"));
    }
    if (ffprobeExe.isEmpty()) return;

    QProcess proc;
    proc.start(ffprobeExe, {
        QStringLiteral("-v"), QStringLiteral("quiet"),
        QStringLiteral("-print_format"), QStringLiteral("json"),
        QStringLiteral("-show_format"),
        QStringLiteral("-show_streams"),
        filePath
    });
    if (!proc.waitForFinished(4000) || proc.exitCode() != 0) return;

    const QJsonDocument doc = QJsonDocument::fromJson(proc.readAllStandardOutput());
    if (!doc.isObject()) return;
    const QJsonObject root = doc.object();
    const QJsonObject fmt = root.value(QStringLiteral("format")).toObject();

    if (meta.durationMs <= 0) {
        const double durSec = fmt.value(QStringLiteral("duration")).toString().toDouble();
        if (durSec > 0.0) meta.durationMs = static_cast<std::int64_t>(std::llround(durSec * 1000.0));
    }

    for (const auto& sv : root.value(QStringLiteral("streams")).toArray()) {
        const QJsonObject st = sv.toObject();
        if (st.value(QStringLiteral("codec_type")).toString() != QStringLiteral("audio")) continue;
        if (meta.sampleRate <= 0) meta.sampleRate = st.value(QStringLiteral("sample_rate")).toString().toInt();
        if (meta.bitDepth <= 0) {
            const int bps = st.value(QStringLiteral("bits_per_raw_sample")).toString().toInt();
            const int b2 = st.value(QStringLiteral("bits_per_sample")).toInt();
            meta.bitDepth = bps > 0 ? bps : (b2 > 0 ? b2 : 16);
        }
        const QString cname = st.value(QStringLiteral("codec_name")).toString().toUpper();
        if (!cname.isEmpty() && (meta.codec == QStringLiteral("M4A") || meta.codec == QStringLiteral("MP4") || meta.codec == QStringLiteral("MKA"))) {
            meta.codec = cname;
        }
        break;
    }

    const QJsonObject tags = fmt.value(QStringLiteral("tags")).toObject();
    for (auto it = tags.constBegin(); it != tags.constEnd(); ++it) {
        const QString k = it.key().trimmed().toUpper();
        const QString v = it.value().toString().trimmed();
        if (v.isEmpty()) continue;
        if (k == QStringLiteral("TITLE") && meta.title.isEmpty()) meta.title = v;
        else if (k == QStringLiteral("ARTIST") && meta.artist.isEmpty()) meta.artist = v;
        else if ((k == QStringLiteral("ALBUM_ARTIST") || k == QStringLiteral("ALBUMARTIST")) && meta.albumArtist.isEmpty()) meta.albumArtist = v;
        else if (k == QStringLiteral("ALBUM") && meta.album.isEmpty()) meta.album = v;
        else if ((k == QStringLiteral("DATE") || k == QStringLiteral("YEAR")) && meta.year <= 0) {
            const int y = parseYearFromText(v);
            if (y > 0) meta.year = y;
        } else if (k == QStringLiteral("TRACK") && meta.trackNumber <= 0) {
            meta.trackNumber = parseLeadingInt(v);
        } else if ((k == QStringLiteral("DISC") || k == QStringLiteral("DISCNUMBER")) && meta.discNumber <= 1) {
            const int dn = parseLeadingInt(v);
            if (dn > 0) meta.discNumber = dn;
        }
    }
}

#ifdef FLOWALBUM_HAS_TAGLIB

TagLib::FileName toTagLibFileName(const QString& path) {
#ifdef _WIN32
    return TagLib::FileName(QDir::toNativeSeparators(path).toStdWString().c_str());
#else
    return QFile::encodeName(path).constData();
#endif
}

QString fromTagLibString(const TagLib::String& s, bool allowLegacyGbkHeuristic) {
    if (s.isEmpty()) {
        return {};
    }
    if (allowLegacyGbkHeuristic && s.isLatin1()) {
        const std::string raw = s.to8Bit(false);
        return decodeLegacyLatin1OrGbk(QByteArray(raw.data(), static_cast<qsizetype>(raw.size())));
    }
    const std::string utf8 = s.to8Bit(true);
    return QString::fromUtf8(utf8.data(), static_cast<qsizetype>(utf8.size()));
}

QString firstPropertyValue(const TagLib::PropertyMap& props, const char* key, bool allowGbk) {
    const auto it = props.find(TagLib::String(key));
    if (it != props.end() && !it->second.isEmpty()) {
        return fromTagLibString(it->second.front(), allowGbk).trimmed();
    }
    return {};
}

bool readWithTagLib(const QString& actualPath, ParsedTrackMetadata& meta) {
    TagLib::FileRef ref(toTagLibFileName(actualPath), true, TagLib::AudioProperties::Average);
    if (ref.isNull() || !ref.file() || !ref.file()->isValid()) {
        return false;
    }

    TagLib::File* file = ref.file();
    const bool isId3Container =
        (dynamic_cast<TagLib::MPEG::File*>(file) != nullptr) ||
        (dynamic_cast<TagLib::RIFF::AIFF::File*>(file) != nullptr) ||
        (dynamic_cast<TagLib::RIFF::WAV::File*>(file) != nullptr) ||
        (dynamic_cast<TagLib::DSF::File*>(file) != nullptr);

    if (const TagLib::Tag* tag = ref.tag()) {
        meta.title = fromTagLibString(tag->title(), isId3Container).trimmed();
        meta.artist = fromTagLibString(tag->artist(), isId3Container).trimmed();
        meta.album = fromTagLibString(tag->album(), isId3Container).trimmed();
        if (tag->year() > 0) {
            meta.year = static_cast<int>(tag->year());
        }
        if (tag->track() > 0) {
            meta.trackNumber = static_cast<int>(tag->track());
        }
    }

    const TagLib::PropertyMap props = file->properties();
    if (meta.title.isEmpty()) meta.title = firstPropertyValue(props, "TITLE", isId3Container);
    if (meta.artist.isEmpty()) meta.artist = firstPropertyValue(props, "ARTIST", isId3Container);
    if (meta.album.isEmpty()) meta.album = firstPropertyValue(props, "ALBUM", isId3Container);

    meta.albumArtist = firstPropertyValue(props, "ALBUMARTIST", isId3Container);
    if (meta.albumArtist.isEmpty()) {
        meta.albumArtist = firstPropertyValue(props, "ALBUM ARTIST", isId3Container);
    }

    if (meta.year <= 0) {
        int y = parseYearFromText(firstPropertyValue(props, "DATE", isId3Container));
        if (y <= 0) y = parseYearFromText(firstPropertyValue(props, "ORIGINALDATE", isId3Container));
        if (y <= 0) y = parseYearFromText(firstPropertyValue(props, "YEAR", isId3Container));
        if (y > 0) meta.year = y;
    }
    if (meta.trackNumber <= 0) {
        const int tn = parseLeadingInt(firstPropertyValue(props, "TRACKNUMBER", isId3Container));
        if (tn > 0) meta.trackNumber = tn;
    }
    {
        int dn = parseLeadingInt(firstPropertyValue(props, "DISCNUMBER", isId3Container));
        if (dn <= 0) dn = parseLeadingInt(firstPropertyValue(props, "DISC", isId3Container));
        if (dn > 0) meta.discNumber = dn;
    }

    if (const TagLib::AudioProperties* ap = ref.audioProperties()) {
        if (ap->lengthInMilliseconds() > 0) {
            meta.durationMs = static_cast<std::int64_t>(ap->lengthInMilliseconds());
        }
        if (ap->sampleRate() > 0) {
            meta.sampleRate = ap->sampleRate();
        }

        if (const auto* flacProps = dynamic_cast<const TagLib::FLAC::Properties*>(ap)) {
            meta.codec = QStringLiteral("FLAC");
            if (flacProps->bitsPerSample() > 0) meta.bitDepth = flacProps->bitsPerSample();
        } else if (const auto* mp4Props = dynamic_cast<const TagLib::MP4::Properties*>(ap)) {
            if (mp4Props->codec() == TagLib::MP4::Properties::ALAC) {
                meta.codec = QStringLiteral("ALAC");
            } else if (mp4Props->codec() == TagLib::MP4::Properties::AAC) {
                meta.codec = QStringLiteral("AAC");
            }
            if (mp4Props->bitsPerSample() > 0) meta.bitDepth = mp4Props->bitsPerSample();
        } else if (const auto* wavProps = dynamic_cast<const TagLib::RIFF::WAV::Properties*>(ap)) {
            meta.codec = QStringLiteral("WAV");
            if (wavProps->bitsPerSample() > 0) meta.bitDepth = wavProps->bitsPerSample();
        } else if (const auto* aiffProps = dynamic_cast<const TagLib::RIFF::AIFF::Properties*>(ap)) {
            meta.codec = QStringLiteral("AIFF");
            if (aiffProps->bitsPerSample() > 0) meta.bitDepth = aiffProps->bitsPerSample();
        } else if (const auto* apeProps = dynamic_cast<const TagLib::APE::Properties*>(ap)) {
            meta.codec = QStringLiteral("APE");
            if (apeProps->bitsPerSample() > 0) meta.bitDepth = apeProps->bitsPerSample();
        } else if (const auto* wvProps = dynamic_cast<const TagLib::WavPack::Properties*>(ap)) {
            meta.codec = QStringLiteral("WV");
            if (wvProps->bitsPerSample() > 0) meta.bitDepth = wvProps->bitsPerSample();
        } else if (const auto* dsfProps = dynamic_cast<const TagLib::DSF::Properties*>(ap)) {
            meta.codec = QStringLiteral("DSD");
            meta.bitDepth = dsfProps->bitsPerSample() > 0 ? dsfProps->bitsPerSample() : 1;
        } else if (const auto* asfProps = dynamic_cast<const TagLib::ASF::Properties*>(ap)) {
            meta.codec = QStringLiteral("WMA");
            if (asfProps->bitsPerSample() > 0) meta.bitDepth = asfProps->bitsPerSample();
        } else if (const auto* ttaProps = dynamic_cast<const TagLib::TrueAudio::Properties*>(ap)) {
            meta.codec = QStringLiteral("TTA");
            if (ttaProps->bitsPerSample() > 0) meta.bitDepth = ttaProps->bitsPerSample();
        } else if (dynamic_cast<const TagLib::Ogg::Opus::Properties*>(ap) != nullptr) {
            meta.codec = QStringLiteral("OPUS");
            meta.bitDepth = 16;
        } else if (dynamic_cast<const TagLib::Vorbis::Properties*>(ap) != nullptr) {
            meta.codec = QStringLiteral("OGG");
            meta.bitDepth = 16;
        } else if (dynamic_cast<const TagLib::MPEG::Properties*>(ap) != nullptr) {
            meta.codec = QStringLiteral("MP3");
            meta.bitDepth = 16;
        }
    }

    // Embedded cover art via TagLib 2.0 unified complexProperties("PICTURE")
    const TagLib::List<TagLib::VariantMap> pictures = file->complexProperties("PICTURE");
    if (!pictures.isEmpty()) {
        const TagLib::VariantMap* chosen = nullptr;
        for (const auto& pic : pictures) {
            const auto dataVar = pic.value("data");
            const auto bytes = dataVar.value<TagLib::ByteVector>();
            if (bytes.isEmpty()) continue;
            if (!chosen) chosen = &pic;
            const QString pType = fromTagLibString(pic.value("pictureType").value<TagLib::String>(), false);
            if (pType.compare(QStringLiteral("Front Cover"), Qt::CaseInsensitive) == 0) {
                chosen = &pic;
                break;
            }
        }
        if (chosen) {
            const TagLib::ByteVector bv = chosen->value("data").value<TagLib::ByteVector>();
            if (!bv.isEmpty()) {
                meta.embeddedCoverData = QByteArray(bv.data(), static_cast<qsizetype>(bv.size()));
                meta.embeddedCoverMime = fromTagLibString(chosen->value("mimeType").value<TagLib::String>(), false).trimmed();
                if (meta.embeddedCoverMime.isEmpty()) {
                    meta.embeddedCoverMime = QStringLiteral("image/jpeg");
                }
            }
        }
    }

    return true;
}

QString formatSyltFrameAsLrc(const TagLib::ID3v2::SynchronizedLyricsFrame* sylt) {
    if (!sylt) return {};
    if (sylt->timestampFormat() != TagLib::ID3v2::SynchronizedLyricsFrame::AbsoluteMilliseconds) {
        return {};
    }
    const auto entries = sylt->synchedText();
    if (entries.isEmpty()) return {};

    QStringList lines;
    lines.reserve(static_cast<int>(entries.size()));
    for (const auto& item : entries) {
        const unsigned int ms = item.time;
        const unsigned int mins = ms / 60000u;
        const unsigned int secs = (ms % 60000u) / 1000u;
        const unsigned int cs = (ms % 1000u) / 10u;
        const QString txt = fromTagLibString(item.text, true).trimmed();
        lines.append(QStringLiteral("[%1:%2.%3]%4")
                         .arg(mins, 2, 10, QLatin1Char('0'))
                         .arg(secs, 2, 10, QLatin1Char('0'))
                         .arg(cs, 2, 10, QLatin1Char('0'))
                         .arg(txt));
    }
    return lines.join(QLatin1Char('\n'));
}

QString readId3v2LyricsTagLib(TagLib::ID3v2::Tag* id3) {
    if (!id3) return {};

    // 1. Prefer SYLT (synchronized lyrics)
    const auto& syltFrames = id3->frameList("SYLT");
    for (TagLib::ID3v2::Frame* f : syltFrames) {
        if (const auto* sylt = dynamic_cast<const TagLib::ID3v2::SynchronizedLyricsFrame*>(f)) {
            const QString lrc = formatSyltFrameAsLrc(sylt);
            if (!lrc.trimmed().isEmpty()) {
                return lrc;
            }
        }
    }

    // 2. USLT (unsynchronized lyrics, often holds LRC text too)
    const auto& usltFrames = id3->frameList("USLT");
    for (TagLib::ID3v2::Frame* f : usltFrames) {
        if (const auto* uslt = dynamic_cast<const TagLib::ID3v2::UnsynchronizedLyricsFrame*>(f)) {
            const QString text = fromTagLibString(uslt->text(), true);
            if (!text.trimmed().isEmpty()) {
                return text;
            }
        }
    }

    // 3. TXXX custom lyrics frames
    const auto& txxxFrames = id3->frameList("TXXX");
    for (TagLib::ID3v2::Frame* f : txxxFrames) {
        if (const auto* txxx = dynamic_cast<const TagLib::ID3v2::UserTextIdentificationFrame*>(f)) {
            const QString desc = fromTagLibString(txxx->description(), true).trimmed().toUpper();
            if (desc == QStringLiteral("SYNCEDLYRICS") ||
                desc == QStringLiteral("LYRICS") ||
                desc == QStringLiteral("UNSYNCEDLYRICS")) {
                const auto fields = txxx->fieldList();
                if (fields.size() >= 2) {
                    const QString val = fromTagLibString(fields[1], true);
                    if (!val.trimmed().isEmpty()) {
                        return val;
                    }
                }
            }
        }
    }
    return {};
}

QString readXiphLyricsTagLib(TagLib::Ogg::XiphComment* xiph) {
    if (!xiph) return {};
    const auto& map = xiph->fieldListMap();
    const char* keys[] = {"SYNCEDLYRICS", "LYRICS", "UNSYNCEDLYRICS"};
    for (const char* key : keys) {
        const auto it = map.find(TagLib::String(key));
        if (it != map.end() && !it->second.isEmpty()) {
            const QString val = fromTagLibString(it->second.front(), false);
            if (!val.trimmed().isEmpty()) {
                return val;
            }
        }
    }
    return {};
}

QString readApeLyricsTagLib(TagLib::APE::Tag* ape) {
    if (!ape) return {};
    const auto& map = ape->itemListMap();
    const char* keys[] = {"SYNCEDLYRICS", "LYRICS", "UNSYNCEDLYRICS"};
    for (const char* key : keys) {
        const auto it = map.find(TagLib::String(key));
        if (it != map.end() && !it->second.isEmpty()) {
            const QString val = fromTagLibString(it->second.toString(), false);
            if (!val.trimmed().isEmpty()) {
                return val;
            }
        }
    }
    return {};
}

QString readEmbeddedLyricsWithTagLib(const QString& actualPath) {
    TagLib::FileRef ref(toTagLibFileName(actualPath), false);
    if (ref.isNull() || !ref.file() || !ref.file()->isValid()) {
        return {};
    }
    TagLib::File* file = ref.file();

    if (auto* flac = dynamic_cast<TagLib::FLAC::File*>(file)) {
        if (QString s = readXiphLyricsTagLib(flac->xiphComment(false)); !s.isEmpty()) return s;
        if (QString s = readId3v2LyricsTagLib(flac->ID3v2Tag(false)); !s.isEmpty()) return s;
    } else if (auto* mpeg = dynamic_cast<TagLib::MPEG::File*>(file)) {
        if (QString s = readId3v2LyricsTagLib(mpeg->ID3v2Tag(false)); !s.isEmpty()) return s;
        if (QString s = readApeLyricsTagLib(mpeg->APETag(false)); !s.isEmpty()) return s;
    } else if (auto* mp4 = dynamic_cast<TagLib::MP4::File*>(file)) {
        if (TagLib::MP4::Tag* tag = mp4->tag(); tag && tag->contains("\251lyr")) {
            const auto sl = tag->item("\251lyr").toStringList();
            if (!sl.isEmpty()) {
                const QString val = fromTagLibString(sl.front(), false);
                if (!val.trimmed().isEmpty()) return val;
            }
        }
    } else if (auto* vorbis = dynamic_cast<TagLib::Ogg::Vorbis::File*>(file)) {
        if (QString s = readXiphLyricsTagLib(vorbis->tag()); !s.isEmpty()) return s;
    } else if (auto* opus = dynamic_cast<TagLib::Ogg::Opus::File*>(file)) {
        if (QString s = readXiphLyricsTagLib(opus->tag()); !s.isEmpty()) return s;
    } else if (auto* ape = dynamic_cast<TagLib::APE::File*>(file)) {
        if (QString s = readApeLyricsTagLib(ape->APETag(false)); !s.isEmpty()) return s;
    } else if (auto* wv = dynamic_cast<TagLib::WavPack::File*>(file)) {
        if (QString s = readApeLyricsTagLib(wv->APETag(false)); !s.isEmpty()) return s;
    } else if (auto* aiff = dynamic_cast<TagLib::RIFF::AIFF::File*>(file)) {
        if (QString s = readId3v2LyricsTagLib(aiff->tag()); !s.isEmpty()) return s;
    } else if (auto* wav = dynamic_cast<TagLib::RIFF::WAV::File*>(file)) {
        if (QString s = readId3v2LyricsTagLib(wav->ID3v2Tag()); !s.isEmpty()) return s;
    } else if (auto* dsf = dynamic_cast<TagLib::DSF::File*>(file)) {
        if (QString s = readId3v2LyricsTagLib(dsf->tag()); !s.isEmpty()) return s;
    } else if (auto* asf = dynamic_cast<TagLib::ASF::File*>(file)) {
        if (TagLib::ASF::Tag* asfTag = asf->tag()) {
            const auto attrs = asfTag->attribute("WM/Lyrics");
            if (!attrs.isEmpty()) {
                const QString val = fromTagLibString(attrs.front().toString(), false);
                if (!val.trimmed().isEmpty()) return val;
            }
        }
    }

    // Generic PropertyMap fallback across all TagLib formats
    const TagLib::PropertyMap props = file->properties();
    const char* keys[] = {"SYNCEDLYRICS", "LYRICS", "UNSYNCEDLYRICS"};
    for (const char* key : keys) {
        const QString val = firstPropertyValue(props, key, false);
        if (!val.trimmed().isEmpty()) {
            return val;
        }
    }
    return {};
}

#endif // FLOWALBUM_HAS_TAGLIB

} // namespace

bool MetadataReader::isSupportedAudioFile(const QString& filePath) {
    static const QSet<QString> kSupportedExts = {
        QStringLiteral("flac"), QStringLiteral("wav"),  QStringLiteral("mp3"),
        QStringLiteral("m4a"),  QStringLiteral("aac"),  QStringLiteral("alac"),
        QStringLiteral("ogg"),  QStringLiteral("oga"),  QStringLiteral("opus"),
        QStringLiteral("aiff"), QStringLiteral("aif"),  QStringLiteral("aifc"),
        QStringLiteral("ape"),  QStringLiteral("wv"),   QStringLiteral("wma"),
        QStringLiteral("dsf"),  QStringLiteral("dff"),  QStringLiteral("mka"),
        QStringLiteral("webm"), QStringLiteral("mp4"),  QStringLiteral("m4b"),
        QStringLiteral("m4r"),  QStringLiteral("mpc"),  QStringLiteral("tta"),
        QStringLiteral("tak"),  QStringLiteral("ac3"),  QStringLiteral("dts"),
        QStringLiteral("caf"),  QStringLiteral("amr"),  QStringLiteral("w64"),
        QStringLiteral("spx"),  QStringLiteral("ofr")
    };
    const QString actualPath = core::realAudioFilePath(filePath);
    const QString ext = QFileInfo(actualPath).suffix().toLower();
    return kSupportedExts.contains(ext);
}

ParsedTrackMetadata MetadataReader::read(const QString& filePath) {
    ParsedTrackMetadata meta;
    const QString actualPath = core::realAudioFilePath(filePath);
    const QString ext = QFileInfo(actualPath).suffix().toLower();
    meta.codec = ext.toUpper();

    bool tagLibParsed = false;
#ifdef FLOWALBUM_HAS_TAGLIB
    tagLibParsed = readWithTagLib(actualPath, meta);
#endif

    // Native parsers serve as fallback when TagLib is disabled or cannot parse exotic containers
    if (!tagLibParsed || (meta.durationMs <= 0 && meta.sampleRate <= 0)) {
        QFile file(actualPath);
        if (file.open(QIODevice::ReadOnly)) {
            if (ext == QStringLiteral("flac")) {
                parseFlac(file, meta);
            } else if (ext == QStringLiteral("wav") || ext == QStringLiteral("w64")) {
                parseWav(file, meta);
            } else if (ext == QStringLiteral("mp3")) {
                parseId3v2(file, meta);
                if (meta.bitDepth <= 0) meta.bitDepth = 16;
            } else if (ext == QStringLiteral("m4a") || ext == QStringLiteral("mp4") ||
                       ext == QStringLiteral("m4b") || ext == QStringLiteral("m4r") ||
                       ext == QStringLiteral("alac")) {
                parseMp4(file, meta);
            } else if (ext == QStringLiteral("ogg") || ext == QStringLiteral("oga") ||
                       ext == QStringLiteral("opus") || ext == QStringLiteral("spx")) {
                parseOgg(file, meta);
            } else if (ext == QStringLiteral("aiff") || ext == QStringLiteral("aif") || ext == QStringLiteral("aifc")) {
                parseAiff(file, meta);
            } else if (ext == QStringLiteral("dsf")) {
                parseDsf(file, meta);
            } else if (ext == QStringLiteral("ape") || ext == QStringLiteral("wv") ||
                       ext == QStringLiteral("mpc") || ext == QStringLiteral("tta") ||
                       ext == QStringLiteral("tak") || ext == QStringLiteral("ofr")) {
                parseApeV2Footer(file, meta);
                if (meta.title.isEmpty()) {
                    file.seek(0);
                    parseId3v2(file, meta);
                }
            } else if (ext == QStringLiteral("aac")) {
                parseId3v2(file, meta);
                if (meta.bitDepth <= 0) meta.bitDepth = 16;
            }
            file.close();
        }
    }

    if (meta.durationMs <= 0 || meta.sampleRate <= 0) {
        if (ext == QStringLiteral("flac") || ext == QStringLiteral("wav") || ext == QStringLiteral("mp3")) {
            probeWithMiniAudio(actualPath, meta);
        }
    }

    // Native Windows Media Foundation probe (zero external tools — handles WMA, M4A, AAC, MP4, OGG...)
    if (meta.durationMs <= 0 || meta.sampleRate <= 0) {
        audio::probeAudioPropertiesMediaFoundation(actualPath, meta.durationMs, meta.sampleRate, meta.bitDepth);
    }

    // Universal ffprobe fallback for exotic audiophile containers (APE, WavPack, DSD, MKA, AC3, DTS...)
    if (meta.durationMs <= 0 || meta.sampleRate <= 0 || meta.title.isEmpty()) {
        if (ext != QStringLiteral("flac") && ext != QStringLiteral("wav") && ext != QStringLiteral("mp3")) {
            probeWithFfprobe(actualPath, meta);
        }
    }

    applyFilenameFallbacks(actualPath, meta);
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
        QStringLiteral("png"),
        QStringLiteral("webp")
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
        {QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"), QStringLiteral("*.png"), QStringLiteral("*.webp")},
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
        return decodeLegacyLatin1OrGbk(payload);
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
    const QString actualPath = core::realAudioFilePath(filePath);
    if (actualPath.isEmpty()) {
        return {};
    }

#ifdef FLOWALBUM_HAS_TAGLIB
    if (QString tagLyrics = readEmbeddedLyricsWithTagLib(actualPath); !tagLyrics.trimmed().isEmpty()) {
        return tagLyrics;
    }
#endif

    const QString ext = QFileInfo(actualPath).suffix().toLower();
    QFile file(actualPath);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }

    if (ext == QStringLiteral("flac")) {
        return readFlacEmbeddedLyrics(file);
    }
    if (ext == QStringLiteral("mp3")) {
        return readMp3EmbeddedLyrics(file);
    }
    if (ext == QStringLiteral("m4a") || ext == QStringLiteral("mp4") || ext == QStringLiteral("alac")) {
        ParsedTrackMetadata dummy;
        QString lyr;
        walkMp4Boxes(file, 0, file.size(), dummy, &lyr, 0);
        return lyr;
    }
    if (ext == QStringLiteral("ogg") || ext == QStringLiteral("oga") || ext == QStringLiteral("opus")) {
        ParsedTrackMetadata dummy;
        QString lyr;
        parseOgg(file, dummy, &lyr);
        return lyr;
    }
    return {};
}

} // namespace core
