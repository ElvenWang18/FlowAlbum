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
    Yrc,
    Qrc,
    Krc
};

enum class LyricSource {
    None = 0,
    LocalSidecar,
    EmbeddedTag,
    LocalCache,
    RemoteNetEase,
    RemoteQQMusic,
    RemoteKugou,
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
    QString overridePath;
};

struct LyricCandidate {
    QString id;
    QString provider;        // "netease", "kugou", "qqmusic", "lrclib"
    QString title;
    QString artist;
    QString album;
    QString accessKey;       // Kugou download accesskey
    qint64 durationMs = 0;
    qint64 durationDiffMs = 0;
    bool isWordByWord = false;
    bool hasTranslation = false;
    bool hasRomaji = false;
    double score = 0.0;
    QString cachedSyncedText;
    bool isYrc = false;
    bool isQrc = false;
    bool isKrc = false;
};

} // namespace lyrics

Q_DECLARE_METATYPE(lyrics::LyricDocument)
Q_DECLARE_METATYPE(lyrics::LyricCandidate)
Q_DECLARE_METATYPE(QVector<lyrics::LyricCandidate>)
