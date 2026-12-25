#pragma once

#include <QMetaType>
#include <QString>
#include <QVector>
#include <cstdint>

namespace lyrics {

struct LyricWord {
    std::int64_t startMs = 0;
    std::int64_t endMs = 0;
    QString text;
};

struct LyricLine {
    std::int64_t startMs = 0;
    std::int64_t endMs = 0;
    QString text;
    QString translation;
    QString romaji;
    QVector<LyricWord> words;
    bool isInterlude = false;
};

enum class LyricFormat {
    None = 0,
    Plain,
    Lrc,
    EnhancedLrc,
    Ttml,
    Yrc
};

enum class LyricSource {
    None = 0,
    LocalSidecar,
    EmbeddedTag,
    LocalCache,
    RemoteNetEase,
    RemoteLrcLib,
    UserImported
};

struct LyricDocument {
    LyricFormat format = LyricFormat::None;
    LyricSource source = LyricSource::None;
    QString sourcePath;
    int offsetMs = 0;
    bool isSynced = false;
    bool isWordByWord = false;
    bool hasTranslation = false;
    bool hasRomaji = false;
    bool isInstrumental = false;
    QVector<LyricLine> lines;

    bool isEmpty() const { return lines.isEmpty(); }
};

struct LyricQuery {
    std::int64_t trackId = 0;
    QString title;
    QString artist;
    QString album;
    std::int64_t durationMs = 0;
    QString filePath;
};

} // namespace lyrics

Q_DECLARE_METATYPE(lyrics::LyricDocument)
