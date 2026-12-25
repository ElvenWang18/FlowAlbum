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
#include <QMutexLocker>
#include <QSaveFile>
#include <QtConcurrent/QtConcurrent>

#include <cmath>

namespace lyrics {
namespace {

constexpr qint64 kMemoryNegativeCacheTtlSec = 5 * 60; // 5 minutes, in-memory only

const QStringList& lyricExtensionsPriority() {
    static const QStringList kExts = {
        QStringLiteral(".ttml"),
        QStringLiteral(".yrc"),
        QStringLiteral(".qrc"),
        QStringLiteral(".krc"),
        QStringLiteral(".elrc"),
        QStringLiteral(".lrc"),
        QStringLiteral(".txt")
    };
    return kExts;
}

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
    qRegisterMetaType<lyrics::LyricCandidate>("lyrics::LyricCandidate");
    qRegisterMetaType<QVector<lyrics::LyricCandidate>>("QVector<lyrics::LyricCandidate>");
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

void LyricService::clearCachedVariants(const QString& cacheDir, const QString& cacheKey) {
    const QDir cDir(cacheDir);
    for (const QString& ext : lyricExtensionsPriority()) {
        QFile::remove(cDir.filePath(cacheKey + ext));
    }
    QFile::remove(cDir.filePath(cacheKey + QStringLiteral(".inst")));
    QFile::remove(cDir.filePath(cacheKey + QStringLiteral(".miss")));
}

LyricSource LyricService::sourceForProviderName(const QString& providerName) {
    if (providerName == QStringLiteral("netease")) return LyricSource::RemoteNetEase;
    if (providerName == QStringLiteral("kugou")) return LyricSource::RemoteKugou;
    if (providerName == QStringLiteral("qqmusic")) return LyricSource::RemoteQQMusic;
    if (providerName == QStringLiteral("lrclib")) return LyricSource::RemoteLrcLib;
    return LyricSource::RemoteLrcLib;
}

QString LyricService::extensionForFormat(LyricFormat format, const RemoteLyricResult& res) {
    if (format == LyricFormat::Ttml) return QStringLiteral(".ttml");
    if (res.isYrc || format == LyricFormat::Yrc) return QStringLiteral(".yrc");
    if (res.isQrc || format == LyricFormat::Qrc) return QStringLiteral(".qrc");
    if (res.isKrc || format == LyricFormat::Krc) return QStringLiteral(".krc");
    if (format == LyricFormat::EnhancedLrc) return QStringLiteral(".elrc");
    if (format == LyricFormat::Plain) return QStringLiteral(".txt");
    return QStringLiteral(".lrc");
}

bool LyricService::isInMemoryMiss(const QString& cacheKey) const {
    QMutexLocker locker(&m_missMutex);
    const auto it = m_memoryMissCache.constFind(cacheKey);
    if (it == m_memoryMissCache.constEnd()) {
        return false;
    }
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const qint64 age = now - it.value();
    return age >= 0 && age < kMemoryNegativeCacheTtlSec;
}

void LyricService::recordMemoryMiss(const QString& cacheKey) {
    QMutexLocker locker(&m_missMutex);
    m_memoryMissCache.insert(cacheKey, QDateTime::currentSecsSinceEpoch());
}

void LyricService::clearMemoryMiss(const QString& cacheKey) {
    QMutexLocker locker(&m_missMutex);
    m_memoryMissCache.remove(cacheKey);
}

void LyricService::cancelActiveRequest() {
    m_activeReqId.fetch_add(1, std::memory_order_acq_rel);
}

void LyricService::handleRemoteResult(std::uint64_t reqId,
                                      const LyricQuery& query,
                                      const QString& cacheKey,
                                      const RemoteLyricResult& res,
                                      bool allowNegativeCache) {
    if (m_activeReqId.load(std::memory_order_acquire) != reqId) {
        return;
    }

    const QDir cDir(m_cacheDir);
    // Always purge any legacy .miss file if present
    QFile::remove(cDir.filePath(cacheKey + QStringLiteral(".miss")));

    if (res.success) {
        clearMemoryMiss(cacheKey);
        const LyricSource remoteSrc = sourceForProviderName(res.providerName);

        if (!res.syncedLyrics.isEmpty()) {
            const QString hintExt = res.isYrc ? QStringLiteral(".yrc")
                                    : (res.isKrc ? QStringLiteral(".krc")
                                                 : (res.isQrc ? QStringLiteral(".qrc") : QStringLiteral(".lrc")));
            LyricDocument doc = LyricParser::parseText(res.syncedLyrics, cacheKey + hintExt);
            if (!doc.isEmpty()) {
                clearCachedVariants(m_cacheDir, cacheKey);
                const QString saveExt = extensionForFormat(doc.format, res);
                const QString savePath = cDir.filePath(cacheKey + saveExt);
                writeAtomicFile(savePath, res.syncedLyrics.toUtf8());
                doc.source = remoteSrc;
                doc.sourcePath = savePath;
                emit lyricsReady(static_cast<qint64>(query.trackId), doc);
                return;
            }
        }

        if (!res.plainLyrics.isEmpty()) {
            LyricDocument doc = LyricParser::parseText(res.plainLyrics, cacheKey + QStringLiteral(".txt"));
            if (!doc.isEmpty()) {
                clearCachedVariants(m_cacheDir, cacheKey);
                const QString savePath = cDir.filePath(cacheKey + QStringLiteral(".txt"));
                writeAtomicFile(savePath, res.plainLyrics.toUtf8());
                doc.source = remoteSrc;
                doc.sourcePath = savePath;
                emit lyricsReady(static_cast<qint64>(query.trackId), doc);
                return;
            }
        }

        if (res.instrumental) {
            clearCachedVariants(m_cacheDir, cacheKey);
            const QString instPath = cDir.filePath(cacheKey + QStringLiteral(".inst"));
            writeAtomicFile(instPath, QByteArrayLiteral("instrumental"));
            LyricDocument doc;
            doc.source = remoteSrc;
            doc.isInstrumental = true;
            emit lyricsReady(static_cast<qint64>(query.trackId), doc);
            return;
        }
    }

    // Only cache genuine confirmed misses in memory (5-min TTL) — NEVER network errors or rate-limits!
    if (allowNegativeCache && res.notFound && res.errorString.isEmpty()) {
        recordMemoryMiss(cacheKey);
    }
    emit lyricsReady(static_cast<qint64>(query.trackId), LyricDocument{});
}

void LyricService::requestLyrics(const LyricQuery& query, bool forceRefresh) {
    const std::uint64_t reqId = m_activeReqId.fetch_add(1, std::memory_order_acq_rel) + 1;
    emit lyricsLoading(static_cast<qint64>(query.trackId));

    const QString cacheDir = m_cacheDir;
    const QString cacheKey = makeCacheKey(query);
    if (forceRefresh) {
        clearMemoryMiss(cacheKey);
    }

    // Offload Tier 1 (Sidecar), Tier 2 (Embedded Tag), and Tier 3 (Local Cache) to worker thread.
    (void)QtConcurrent::run([this, reqId, query, forceRefresh, cacheDir, cacheKey]() {
        if (m_activeReqId.load(std::memory_order_acquire) != reqId) {
            return;
        }

        auto deliver = [this, reqId, trackId = query.trackId](LyricDocument doc) {
            QMetaObject::invokeMethod(this, [this, reqId, trackId, doc = std::move(doc)]() {
                if (m_activeReqId.load(std::memory_order_acquire) != reqId) {
                    return;
                }
                emit lyricsReady(static_cast<qint64>(trackId), doc);
            }, Qt::QueuedConnection);
        };

        // Tier 0: Explicit manual override persisted for this track
        if (!forceRefresh && !query.overridePath.isEmpty() && QFileInfo::exists(query.overridePath)) {
            const QByteArray bytes = readFileBytes(query.overridePath);
            if (!bytes.isEmpty()) {
                LyricDocument doc = LyricParser::parse(bytes, query.overridePath);
                if (!doc.isEmpty()) {
                    doc.source = LyricSource::LocalCache;
                    doc.sourcePath = query.overridePath;
                    deliver(std::move(doc));
                    return;
                }
            }
        }

        // Tier 1: Local Sidecar next to the audio file (.ttml -> .yrc -> .qrc -> .krc -> .elrc -> .lrc -> .txt)
        if (!forceRefresh && !query.filePath.isEmpty()) {
            const QFileInfo audioFi(query.filePath);
            const QDir dir = audioFi.dir();
            const QString base = audioFi.completeBaseName();
            for (const QString& ext : lyricExtensionsPriority()) {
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

        // Tier 3: Local Cache (positive disk cache + 5-min in-memory negative cache)
        const QDir cDir(cacheDir);

        // Clean up any stale legacy disk .miss file encountered
        const QString legacyMissPath = cDir.filePath(cacheKey + QStringLiteral(".miss"));
        if (QFileInfo::exists(legacyMissPath)) {
            QFile::remove(legacyMissPath);
        }

        if (!forceRefresh) {
            for (const QString& ext : lyricExtensionsPriority()) {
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

            // Check 5-minute in-memory negative cache (never persisted to disk)
            if (isInMemoryMiss(cacheKey)) {
                LyricDocument emptyDoc;
                emptyDoc.source = LyricSource::None;
                deliver(std::move(emptyDoc));
                return;
            }
        }

        // Tier 4: Remote 4-source async query on main thread (QNetworkAccessManager)
        QMetaObject::invokeMethod(this, [this, reqId, query, cacheKey]() {
            if (m_activeReqId.load(std::memory_order_acquire) != reqId) {
                return;
            }
            if (!m_provider) {
                emit lyricsReady(static_cast<qint64>(query.trackId), LyricDocument{});
                return;
            }

            m_provider->fetchAsync(query, [this, reqId, query, cacheKey](const RemoteLyricResult& res) {
                handleRemoteResult(reqId, query, cacheKey, res, true);
            });
        }, Qt::QueuedConnection);
    });
}

void LyricService::searchCandidates(const LyricQuery& query, const QString& customSearchText) {
    const std::uint64_t candReqId = m_candidateReqId.fetch_add(1, std::memory_order_acq_rel) + 1;
    if (!m_provider) {
        emit candidatesReady({}, QStringLiteral("在线歌词服务未就绪"));
        return;
    }

    m_provider->searchCandidatesAsync(
        query,
        customSearchText,
        [this, candReqId](const QVector<LyricCandidate>& candidates, const QString& status) {
            if (m_candidateReqId.load(std::memory_order_acquire) != candReqId) {
                return;
            }
            emit candidatesReady(candidates, status);
        }
    );
}

void LyricService::selectManualCandidate(const LyricQuery& query, const LyricCandidate& candidate) {
    const std::uint64_t reqId = m_activeReqId.fetch_add(1, std::memory_order_acq_rel) + 1;
    emit lyricsLoading(static_cast<qint64>(query.trackId));

    const QString cacheKey = makeCacheKey(query);
    clearMemoryMiss(cacheKey);

    if (!m_provider) {
        emit lyricsReady(static_cast<qint64>(query.trackId), LyricDocument{});
        return;
    }

    m_provider->fetchCandidateAsync(
        candidate,
        [this, reqId, query, cacheKey](const RemoteLyricResult& res) {
            handleRemoteResult(reqId, query, cacheKey, res, false);
        }
    );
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
    clearMemoryMiss(cacheKey);
    clearCachedVariants(m_cacheDir, cacheKey);

    const QDir cDir(m_cacheDir);
    QString saveExt = QStringLiteral(".lrc");
    if (doc.format == LyricFormat::Ttml) saveExt = QStringLiteral(".ttml");
    else if (doc.format == LyricFormat::Yrc) saveExt = QStringLiteral(".yrc");
    else if (doc.format == LyricFormat::Qrc) saveExt = QStringLiteral(".qrc");
    else if (doc.format == LyricFormat::Krc) saveExt = QStringLiteral(".krc");
    else if (doc.format == LyricFormat::EnhancedLrc) saveExt = QStringLiteral(".elrc");
    else if (doc.format == LyricFormat::Plain) saveExt = QStringLiteral(".txt");

    QByteArray utf8Payload;
    if (bytes.size() > 4 && bytes.startsWith("krc1")) {
        utf8Payload = LyricParser::decodeKrcBinary(bytes).toUtf8();
    } else {
        utf8Payload = LyricParser::decodeBytesToString(bytes).toUtf8();
    }

    const QString destPath = cDir.filePath(cacheKey + saveExt);
    writeAtomicFile(destPath, utf8Payload);

    m_activeReqId.fetch_add(1, std::memory_order_acq_rel);
    doc.source = LyricSource::UserImported;
    doc.sourcePath = destPath;
    emit lyricsReady(static_cast<qint64>(query.trackId), doc);
    return true;
}

bool LyricService::exportSidecarLyrics(const LyricQuery& query,
                                       const QString& currentSourcePath,
                                       QString* outPath) {
    if (query.filePath.isEmpty()) {
        return false;
    }
    const QFileInfo audioFi(query.filePath);
    if (!audioFi.dir().exists()) {
        return false;
    }

    QString sourceFile = currentSourcePath;
    if (sourceFile.isEmpty() || !QFileInfo::exists(sourceFile) ||
        QFileInfo(sourceFile).canonicalFilePath() == audioFi.canonicalFilePath()) {
        // Locate cached lyric file for this track
        sourceFile.clear();
        const QString cacheKey = makeCacheKey(query);
        const QDir cDir(m_cacheDir);
        for (const QString& ext : lyricExtensionsPriority()) {
            const QString cand = cDir.filePath(cacheKey + ext);
            if (QFileInfo::exists(cand)) {
                sourceFile = cand;
                break;
            }
        }
    }

    if (sourceFile.isEmpty() || !QFileInfo::exists(sourceFile)) {
        return false;
    }

    const QByteArray bytes = readFileBytes(sourceFile);
    if (bytes.isEmpty()) {
        return false;
    }

    const QFileInfo srcFi(sourceFile);
    const QString ext = srcFi.suffix().isEmpty()
                            ? QStringLiteral(".lrc")
                            : (QLatin1Char('.') + srcFi.suffix().toLower());
    const QString destPath = audioFi.dir().filePath(audioFi.completeBaseName() + ext);

    if (!writeAtomicFile(destPath, bytes)) {
        return false;
    }
    if (outPath) {
        *outPath = destPath;
    }
    return true;
}

} // namespace lyrics
