#include "LyricService.h"

#include "LrcLibClient.h"
#include "LyricParser.h"
#include "core/MetadataReader.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QSaveFile>
#include <QtConcurrent/QtConcurrent>

#include <cmath>

namespace lyrics {
namespace {

constexpr qint64 kNegativeCacheTtlSec = 24 * 60 * 60; // 24 hours

QByteArray readFileBytes(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }
    return f.readAll();
}

} // namespace

LyricService::LyricService(QString cacheDir,
                           std::unique_ptr<ILyricProvider> provider,
                           QObject* parent)
    : QObject(parent)
    , m_cacheDir(std::move(cacheDir))
    , m_provider(std::move(provider)) {
    qRegisterMetaType<lyrics::LyricDocument>("lyrics::LyricDocument");
    QDir().mkpath(m_cacheDir);
    if (!m_provider) {
        m_provider = std::make_unique<LrcLibClient>(this);
    }
}

QString LyricService::makeCacheKey(const LyricQuery& query) {
    const qint64 durSec = query.durationMs > 0 ? std::llround(query.durationMs / 1000.0) : 0;
    const QString sig = QStringLiteral("%1|%2|%3|%4")
                            .arg(query.artist.trimmed().toLower(),
                                 query.album.trimmed().toLower(),
                                 query.title.trimmed().toLower())
                            .arg(durSec);
    return QString::fromLatin1(
        QCryptographicHash::hash(sig.toUtf8(), QCryptographicHash::Sha1).toHex()
    );
}

bool LyricService::writeAtomicFile(const QString& path, const QByteArray& data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)) {
        return false;
    }
    if (out.write(data) != data.size()) {
        out.cancelWriting();
        return false;
    }
    return out.commit();
}

void LyricService::cancelActiveRequest() {
    m_activeReqId.fetch_add(1, std::memory_order_acq_rel);
}

void LyricService::requestLyrics(const LyricQuery& query, bool forceRefresh) {
    const std::uint64_t reqId = m_activeReqId.fetch_add(1, std::memory_order_acq_rel) + 1;
    emit lyricsLoading(static_cast<qint64>(query.trackId));

    const QString cacheDir = m_cacheDir;
    const QString cacheKey = makeCacheKey(query);

    // Offload Tier 1 (Sidecar), Tier 2 (Embedded Tag), and Tier 3 (Local Cache) to worker thread.
    (void)QtConcurrent::run([this, reqId, query, forceRefresh, cacheDir, cacheKey]() {
        if (m_activeReqId.load(std::memory_order_acquire) != reqId) {
            return;
        }

        // Helper to deliver resolved document back on main thread
        auto deliver = [this, reqId, trackId = query.trackId](LyricDocument doc) {
            QMetaObject::invokeMethod(this, [this, reqId, trackId, doc = std::move(doc)]() {
                if (m_activeReqId.load(std::memory_order_acquire) != reqId) {
                    return;
                }
                emit lyricsReady(static_cast<qint64>(trackId), doc);
            }, Qt::QueuedConnection);
        };

        // Tier 1: Local Sidecar next to the audio file (.ttml -> .elrc -> .lrc -> .txt)
        if (!forceRefresh && !query.filePath.isEmpty()) {
            const QFileInfo audioFi(query.filePath);
            const QDir dir = audioFi.dir();
            const QString base = audioFi.completeBaseName();
            const QStringList sidecarExts = {
                QStringLiteral(".ttml"),
                QStringLiteral(".yrc"),
                QStringLiteral(".elrc"),
                QStringLiteral(".lrc"),
                QStringLiteral(".txt")
            };
            for (const QString& ext : sidecarExts) {
                const QString candidate = dir.filePath(base + ext);
                if (QFileInfo::exists(candidate)) {
                    const QByteArray bytes = readFileBytes(candidate);
                    if (!bytes.isEmpty()) {
                        LyricDocument doc = LyricParser::parse(bytes, candidate);
                        if (!doc.isEmpty()) {
                            doc.source = LyricSource::LocalSidecar;
                            doc.sourcePath = candidate;
                            deliver(std::move(doc));
                            return;
                        }
                    }
                }
            }
        }

        // Tier 2: Embedded Lyrics Tag (FLAC VORBIS_COMMENT / MP3 USLT)
        if (!forceRefresh && !query.filePath.isEmpty()) {
            const QString embedded = core::MetadataReader::readEmbeddedLyrics(query.filePath);
            if (!embedded.trimmed().isEmpty()) {
                LyricDocument doc = LyricParser::parseText(embedded);
                if (!doc.isEmpty()) {
                    doc.source = LyricSource::EmbeddedTag;
                    doc.sourcePath = query.filePath;
                    deliver(std::move(doc));
                    return;
                }
            }
        }

        // Tier 3: Local Cache (positive cache + 24h .miss negative cache)
        const QDir cDir(cacheDir);
        if (!forceRefresh) {
            const QStringList cacheExts = {
                QStringLiteral(".ttml"),
                QStringLiteral(".yrc"),
                QStringLiteral(".elrc"),
                QStringLiteral(".lrc"),
                QStringLiteral(".txt")
            };
            for (const QString& ext : cacheExts) {
                const QString cachedPath = cDir.filePath(cacheKey + ext);
                if (QFileInfo::exists(cachedPath)) {
                    const QByteArray bytes = readFileBytes(cachedPath);
                    if (!bytes.isEmpty()) {
                        LyricDocument doc = LyricParser::parse(bytes, cachedPath);
                        if (!doc.isEmpty()) {
                            doc.source = LyricSource::LocalCache;
                            doc.sourcePath = cachedPath;
                            deliver(std::move(doc));
                            return;
                        }
                    }
                }
            }

            // Check instrumental cache marker
            const QString instPath = cDir.filePath(cacheKey + QStringLiteral(".inst"));
            if (QFileInfo::exists(instPath)) {
                LyricDocument doc;
                doc.source = LyricSource::LocalCache;
                doc.isInstrumental = true;
                deliver(std::move(doc));
                return;
            }

            // Check 24-hour negative cache (.miss)
            const QString missPath = cDir.filePath(cacheKey + QStringLiteral(".miss"));
            const QFileInfo missFi(missPath);
            if (missFi.exists()) {
                const qint64 ageSec = missFi.lastModified().secsTo(QDateTime::currentDateTime());
                if (ageSec >= 0 && ageSec < kNegativeCacheTtlSec) {
                    LyricDocument emptyDoc;
                    emptyDoc.source = LyricSource::LocalCache;
                    deliver(std::move(emptyDoc));
                    return;
                }
            }
        }

        // Tier 4: Remote LRCLIB async query on main thread (Qt QNetworkAccessManager)
        QMetaObject::invokeMethod(this, [this, reqId, query, cacheDir, cacheKey]() {
            if (m_activeReqId.load(std::memory_order_acquire) != reqId) {
                return;
            }
            if (!m_provider) {
                emit lyricsReady(static_cast<qint64>(query.trackId), LyricDocument{});
                return;
            }

            m_provider->fetchAsync(query, [this, reqId, query, cacheDir, cacheKey](const RemoteLyricResult& res) {
                if (m_activeReqId.load(std::memory_order_acquire) != reqId) {
                    return;
                }

                const QDir cDir(cacheDir);
                const QString missPath = cDir.filePath(cacheKey + QStringLiteral(".miss"));

                if (res.success) {
                    QFile::remove(missPath);
                    const LyricSource remoteSrc = (res.providerName == QStringLiteral("netease"))
                                                      ? LyricSource::RemoteNetEase
                                                      : LyricSource::RemoteLrcLib;
                    if (!res.syncedLyrics.isEmpty()) {
                        const QString ext = res.isYrc ? QStringLiteral(".yrc") : QStringLiteral(".lrc");
                        if (res.isYrc) {
                            QFile::remove(cDir.filePath(cacheKey + QStringLiteral(".lrc")));
                        }
                        const QString savePath = cDir.filePath(cacheKey + ext);
                        writeAtomicFile(savePath, res.syncedLyrics.toUtf8());
                        LyricDocument doc = LyricParser::parseText(res.syncedLyrics, savePath);
                        doc.source = remoteSrc;
                        doc.sourcePath = savePath;
                        emit lyricsReady(static_cast<qint64>(query.trackId), doc);
                        return;
                    }
                    if (!res.plainLyrics.isEmpty()) {
                        const QString savePath = cDir.filePath(cacheKey + QStringLiteral(".txt"));
                        writeAtomicFile(savePath, res.plainLyrics.toUtf8());
                        LyricDocument doc = LyricParser::parseText(res.plainLyrics, savePath);
                        doc.source = remoteSrc;
                        doc.sourcePath = savePath;
                        emit lyricsReady(static_cast<qint64>(query.trackId), doc);
                        return;
                    }
                    if (res.instrumental) {
                        const QString instPath = cDir.filePath(cacheKey + QStringLiteral(".inst"));
                        writeAtomicFile(instPath, QByteArrayLiteral("instrumental"));
                        LyricDocument doc;
                        doc.source = remoteSrc;
                        doc.isInstrumental = true;
                        emit lyricsReady(static_cast<qint64>(query.trackId), doc);
                        return;
                    }
                }

                if (res.notFound) {
                    writeAtomicFile(missPath, QByteArray::number(QDateTime::currentSecsSinceEpoch()));
                }
                emit lyricsReady(static_cast<qint64>(query.trackId), LyricDocument{});
            });
        }, Qt::QueuedConnection);
    });
}

bool LyricService::importLocalLyrics(const LyricQuery& query, const QString& lyricFilePath) {
    if (lyricFilePath.isEmpty() || !QFileInfo::exists(lyricFilePath)) {
        return false;
    }

    const QByteArray bytes = readFileBytes(lyricFilePath);
    if (bytes.isEmpty()) {
        return false;
    }

    LyricDocument doc = LyricParser::parse(bytes, lyricFilePath);
    if (doc.isEmpty()) {
        return false;
    }

    const QString cacheKey = makeCacheKey(query);
    const QDir cDir(m_cacheDir);
    // Clear previous cached variants for this track
    for (const QString& ext : {QStringLiteral(".ttml"), QStringLiteral(".yrc"), QStringLiteral(".elrc"), QStringLiteral(".lrc"),
                               QStringLiteral(".txt"), QStringLiteral(".miss"), QStringLiteral(".inst")}) {
        QFile::remove(cDir.filePath(cacheKey + ext));
    }

    QString saveExt = QStringLiteral(".lrc");
    if (doc.format == LyricFormat::Ttml) saveExt = QStringLiteral(".ttml");
    else if (doc.format == LyricFormat::Yrc) saveExt = QStringLiteral(".yrc");
    else if (doc.format == LyricFormat::EnhancedLrc) saveExt = QStringLiteral(".elrc");
    else if (doc.format == LyricFormat::Plain) saveExt = QStringLiteral(".txt");

    const QString destPath = cDir.filePath(cacheKey + saveExt);
    writeAtomicFile(destPath, LyricParser::decodeBytesToString(bytes).toUtf8());

    m_activeReqId.fetch_add(1, std::memory_order_acq_rel);
    doc.source = LyricSource::UserImported;
    doc.sourcePath = destPath;
    emit lyricsReady(static_cast<qint64>(query.trackId), doc);
    return true;
}

} // namespace lyrics
