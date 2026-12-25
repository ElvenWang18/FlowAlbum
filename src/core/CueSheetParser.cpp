#include "CueSheetParser.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace core {
namespace {

QString decodeCueBytes(const QByteArray& raw) {
    if (raw.isEmpty()) {
        return {};
    }

    // 1. BOM detection (UTF-8 / UTF-16 LE / UTF-16 BE)
    if (raw.size() >= 3 &&
        static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB &&
        static_cast<unsigned char>(raw[2]) == 0xBF) {
        QStringDecoder dec(QStringDecoder::Utf8);
        return dec.decode(raw.mid(3));
    }
    if (raw.size() >= 2 &&
        static_cast<unsigned char>(raw[0]) == 0xFF &&
        static_cast<unsigned char>(raw[1]) == 0xFE) {
        QStringDecoder dec(QStringDecoder::Utf16LE);
        return dec.decode(raw.mid(2));
    }
    if (raw.size() >= 2 &&
        static_cast<unsigned char>(raw[0]) == 0xFE &&
        static_cast<unsigned char>(raw[1]) == 0xFF) {
        QStringDecoder dec(QStringDecoder::Utf16BE);
        return dec.decode(raw.mid(2));
    }

    // 2. Strict UTF-8 validation (no BOM)
    {
        QStringDecoder utf8(QStringDecoder::Utf8);
        const QString decoded = utf8.decode(raw);
        if (!utf8.hasError()) {
            return decoded;
        }
    }

    // 3. Explicit GB18030 / GBK (extremely common in Chinese lossless CUE releases)
    {
        QStringDecoder gbk("GB18030");
        if (gbk.isValid()) {
            const QString decoded = gbk.decode(raw);
            if (!gbk.hasError()) {
                return decoded;
            }
        }
    }

#ifdef _WIN32
    // Direct Win32 CP936 (GBK) decode so GBK CUE files decode accurately even on non-Chinese Windows locales
    auto tryCodePage = [&raw](UINT cp) -> QString {
        const int needed = MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS,
                                               raw.constData(), static_cast<int>(raw.size()),
                                               nullptr, 0);
        if (needed <= 0) {
            return {};
        }
        QString out(needed, Qt::Uninitialized);
        const int written = MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS,
                                                raw.constData(), static_cast<int>(raw.size()),
                                                reinterpret_cast<LPWSTR>(out.data()), needed);
        return (written > 0) ? out : QString{};
    };

    if (const QString gbkText = tryCodePage(936); !gbkText.isEmpty()) {
        return gbkText;
    }
    if (const QString sjisText = tryCodePage(932); !sjisText.isEmpty()) {
        return sjisText;
    }
#endif

    // 4. System locale fallback
    QStringDecoder sys(QStringDecoder::System);
    return sys.decode(raw);
}

QString extractCueValue(const QString& rest) {
    const QString trimmed = rest.trimmed();
    if (trimmed.size() >= 2 && trimmed.startsWith(QLatin1Char('"')) && trimmed.endsWith(QLatin1Char('"'))) {
        return trimmed.mid(1, trimmed.size() - 2).trimmed();
    }
    if (trimmed.startsWith(QLatin1Char('"'))) {
        const qsizetype endQuote = trimmed.indexOf(QLatin1Char('"'), 1);
        if (endQuote > 1) {
            return trimmed.mid(1, endQuote - 1).trimmed();
        }
    }
    return trimmed;
}

QString extractFileDirectivePath(const QString& rest) {
    const QString trimmed = rest.trimmed();
    if (trimmed.startsWith(QLatin1Char('"'))) {
        const qsizetype endQuote = trimmed.lastIndexOf(QLatin1Char('"'));
        if (endQuote > 0) {
            return trimmed.mid(1, endQuote - 1).trimmed();
        }
    }
    // Unquoted: FILE Album.flac WAVE -> drop trailing type token
    const qsizetype lastSpace = trimmed.lastIndexOf(QLatin1Char(' '));
    if (lastSpace > 0) {
        return trimmed.left(lastSpace).trimmed();
    }
    return trimmed;
}

int extractYear(const QString& text) {
    static const QRegularExpression re(QStringLiteral(R"(\b((?:19|20)\d{2})\b)"));
    const auto m = re.match(text);
    return m.hasMatch() ? m.captured(1).toInt() : 0;
}

bool pathsEqual(const QString& a, const QString& b) {
#ifdef _WIN32
    return a.compare(b, Qt::CaseInsensitive) == 0;
#else
    return a == b;
#endif
}

} // namespace

std::int64_t CueSheetParser::parseCueTimestampMs(const QString& mmssff) {
    static const QRegularExpression re(QStringLiteral(R"(^\s*(\d+):(\d{1,2}):(\d{1,2})\s*$)"));
    const auto m = re.match(mmssff);
    if (!m.hasMatch()) {
        return 0;
    }
    const std::int64_t minutes = m.captured(1).toLongLong();
    const std::int64_t seconds = m.captured(2).toLongLong();
    const std::int64_t frames = m.captured(3).toLongLong(); // 1/75 second CD frames
    return (minutes * 60LL + seconds) * 1000LL + (frames * 1000LL + 37LL) / 75LL;
}

QString CueSheetParser::resolveCueAudioFile(const QDir& cueDir,
                                            const QString& declaredFileName,
                                            const QString& cueBaseName) {
    static const QStringList kPreferredExts = {
        QStringLiteral("flac"), QStringLiteral("ape"),  QStringLiteral("wav"),
        QStringLiteral("wv"),   QStringLiteral("tta"),  QStringLiteral("m4a"),
        QStringLiteral("alac"), QStringLiteral("tak"),  QStringLiteral("aiff"),
        QStringLiteral("aif"),  QStringLiteral("mp3"),  QStringLiteral("ogg"),
        QStringLiteral("opus"), QStringLiteral("wma"),  QStringLiteral("dsf"),
        QStringLiteral("dff"),  QStringLiteral("mka")
    };

    QString normalizedDeclared = declaredFileName;
    normalizedDeclared.replace(QLatin1Char('\\'), QLatin1Char('/'));

    // 1. Exact relative path inside cueDir
    if (!normalizedDeclared.isEmpty()) {
        const QFileInfo direct(cueDir.filePath(normalizedDeclared));
        if (direct.exists() && direct.isFile()) {
            return QDir::cleanPath(direct.absoluteFilePath());
        }

        // 2. Just the filename in cueDir (handles CUE files containing full paths from another machine)
        const QString justName = QFileInfo(normalizedDeclared).fileName();
        if (!justName.isEmpty()) {
            const QFileInfo local(cueDir.filePath(justName));
            if (local.exists() && local.isFile()) {
                return QDir::cleanPath(local.absoluteFilePath());
            }
        }
    }

    // 3. Fallback: match by basename across common lossless/audio extensions
    //    (e.g., CUE declares "Album.wav" while disk has "Album.flac" or "Album.ape")
    QStringList candidateBases;
    if (!normalizedDeclared.isEmpty()) {
        const QFileInfo declInfo(normalizedDeclared);
        const QString compBase = declInfo.completeBaseName();
        const QString simpleBase = declInfo.baseName();
        if (!compBase.isEmpty()) candidateBases.push_back(compBase);
        if (!simpleBase.isEmpty() && simpleBase != compBase) candidateBases.push_back(simpleBase);
    }
    if (!cueBaseName.isEmpty() && !candidateBases.contains(cueBaseName, Qt::CaseInsensitive)) {
        candidateBases.push_back(cueBaseName);
    }

    const QFileInfoList dirFiles = cueDir.entryInfoList(QDir::Files | QDir::Readable, QDir::Name);
    for (const QString& base : candidateBases) {
        for (const QString& ext : kPreferredExts) {
            const QString targetName = base + QLatin1Char('.') + ext;
            for (const QFileInfo& fi : dirFiles) {
                if (fi.fileName().compare(targetName, Qt::CaseInsensitive) == 0) {
                    return QDir::cleanPath(fi.absoluteFilePath());
                }
            }
        }
    }

    // 4. Final fallback: if the folder contains exactly ONE lossless/audio file, use it
    QStringList audioCandidates;
    for (const QFileInfo& fi : dirFiles) {
        if (kPreferredExts.contains(fi.suffix().toLower())) {
            audioCandidates.push_back(QDir::cleanPath(fi.absoluteFilePath()));
        }
    }
    if (audioCandidates.size() == 1) {
        return audioCandidates.first();
    }

    return {};
}

bool CueSheetParser::parseCueFile(const QString& cuePath, CueSheetAlbum& outAlbum) {
    outAlbum = CueSheetAlbum{};

    QFile file(cuePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray raw = file.read(4 * 1024 * 1024); // Guard against huge bogus files
    file.close();
    if (raw.isEmpty()) {
        return false;
    }

    const QFileInfo cueInfo(cuePath);
    const QDir cueDir = cueInfo.absoluteDir();
    const QString cueBaseName = cueInfo.completeBaseName();
    outAlbum.cueFilePath = QDir::cleanPath(cueInfo.absoluteFilePath());

    const QString text = decodeCueBytes(raw);
    const QStringList lines = text.split(QRegularExpression(QStringLiteral(R"(\r\n|\n|\r)")));

    QString currentAudioFile;
    bool inTrack = false;
    bool currentTrackIsAudio = false;
    bool currentTrackHasIndex01 = false;
    CueSheetTrack currentTrack;

    auto flushCurrentTrack = [&]() {
        if (inTrack && currentTrackIsAudio && currentTrack.trackNumber > 0 && !currentTrack.audioFilePath.isEmpty()) {
            if (!currentTrackHasIndex01 && currentTrack.pregapMs > 0) {
                currentTrack.startMs = currentTrack.pregapMs;
            }
            outAlbum.tracks.push_back(currentTrack);
        }
        inTrack = false;
        currentTrackIsAudio = false;
        currentTrackHasIndex01 = false;
        currentTrack = CueSheetTrack{};
    };

    static const QRegularExpression kTrackRe(QStringLiteral(R"(^TRACK\s+(\d+)\s+(\S+))"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kIndexRe(QStringLiteral(R"(^INDEX\s+(\d+)\s+(\d+:\d{1,2}:\d{1,2}))"), QRegularExpression::CaseInsensitiveOption);

    for (const QString& rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty()) {
            continue;
        }

        if (line.startsWith(QStringLiteral("REM "), Qt::CaseInsensitive)) {
            const QString remRest = line.mid(4).trimmed();
            if (remRest.startsWith(QStringLiteral("DATE "), Qt::CaseInsensitive)) {
                const int y = extractYear(remRest.mid(5));
                if (y > 0 && outAlbum.year <= 0) {
                    outAlbum.year = y;
                }
            } else if (remRest.startsWith(QStringLiteral("GENRE "), Qt::CaseInsensitive)) {
                if (outAlbum.genre.isEmpty()) {
                    outAlbum.genre = extractCueValue(remRest.mid(6));
                }
            }
            continue;
        }

        if (line.startsWith(QStringLiteral("FILE "), Qt::CaseInsensitive)) {
            const QString declared = extractFileDirectivePath(line.mid(5));
            const QString resolved = resolveCueAudioFile(cueDir, declared, cueBaseName);
            currentAudioFile = resolved;
            if (!resolved.isEmpty()) {
                bool alreadyListed = false;
                for (const QString& existing : outAlbum.referencedAudioFiles) {
                    if (pathsEqual(existing, resolved)) {
                        alreadyListed = true;
                        break;
                    }
                }
                if (!alreadyListed) {
                    outAlbum.referencedAudioFiles.push_back(resolved);
                }
            }
            continue;
        }

        if (const auto mTrack = kTrackRe.match(line); mTrack.hasMatch()) {
            flushCurrentTrack();
            inTrack = true;
            currentTrack = CueSheetTrack{};
            currentTrack.trackNumber = mTrack.captured(1).toInt();
            currentTrackIsAudio = (mTrack.captured(2).compare(QStringLiteral("AUDIO"), Qt::CaseInsensitive) == 0);
            currentTrack.audioFilePath = currentAudioFile;
            continue;
        }

        if (line.startsWith(QStringLiteral("TITLE "), Qt::CaseInsensitive)) {
            const QString val = extractCueValue(line.mid(6));
            if (inTrack) {
                currentTrack.title = val;
            } else if (outAlbum.title.isEmpty()) {
                outAlbum.title = val;
            }
            continue;
        }

        if (line.startsWith(QStringLiteral("PERFORMER "), Qt::CaseInsensitive)) {
            const QString val = extractCueValue(line.mid(10));
            if (inTrack) {
                currentTrack.performer = val;
            } else if (outAlbum.performer.isEmpty()) {
                outAlbum.performer = val;
            }
            continue;
        }

        if (inTrack) {
            if (const auto mIndex = kIndexRe.match(line); mIndex.hasMatch()) {
                const int idxNum = mIndex.captured(1).toInt();
                const std::int64_t tsMs = parseCueTimestampMs(mIndex.captured(2));
                if (idxNum == 0) {
                    currentTrack.pregapMs = tsMs;
                } else if (idxNum == 1) {
                    currentTrack.startMs = tsMs;
                    currentTrackHasIndex01 = true;
                }
            }
        }
    }

    flushCurrentTrack();

    if (outAlbum.tracks.isEmpty()) {
        return false;
    }

    // Fill fallback performer and compute cueEndMs from the next track sharing the same audio file
    for (int i = 0; i < outAlbum.tracks.size(); ++i) {
        CueSheetTrack& tr = outAlbum.tracks[i];
        if (tr.performer.isEmpty()) {
            tr.performer = outAlbum.performer;
        }
        if (i + 1 < outAlbum.tracks.size() &&
            pathsEqual(outAlbum.tracks[i + 1].audioFilePath, tr.audioFilePath) &&
            outAlbum.tracks[i + 1].startMs > tr.startMs) {
            tr.endMs = outAlbum.tracks[i + 1].startMs;
        } else {
            tr.endMs = 0; // Play cleanly to the underlying audio file's EOF
        }
    }

    return true;
}

} // namespace core
