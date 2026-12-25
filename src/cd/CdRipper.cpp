#include "CdRipper.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QProcess>
#include <QStandardPaths>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <thread>

namespace cd {

namespace {

void appendLe16(QByteArray& out, std::uint16_t v) {
    const char b[2] = {
        static_cast<char>(v & 0xFFu),
        static_cast<char>((v >> 8) & 0xFFu)
    };
    out.append(b, 2);
}

void appendLe32(QByteArray& out, std::uint32_t v) {
    const char b[4] = {
        static_cast<char>(v & 0xFFu),
        static_cast<char>((v >> 8) & 0xFFu),
        static_cast<char>((v >> 16) & 0xFFu),
        static_cast<char>((v >> 24) & 0xFFu)
    };
    out.append(b, 4);
}

void appendInfoSubchunk(QByteArray& listPayload, const char fourcc[4], const QString& value) {
    if (value.trimmed().isEmpty()) {
        return;
    }
    QByteArray utf8 = value.trimmed().toUtf8();
    utf8.append('\0'); // null-terminated string
    listPayload.append(fourcc, 4);
    appendLe32(listPayload, static_cast<std::uint32_t>(utf8.size()));
    listPayload.append(utf8);
    if (utf8.size() & 1) {
        listPayload.append('\0'); // RIFF word alignment
    }
}

QByteArray buildWavHeaderAndInfo(std::uint32_t dataBytes, const WavTrackMeta& meta, QByteArray& outTrailingListChunk) {
    outTrailingListChunk.clear();
    QByteArray infoPayload;
    infoPayload.append("INFO", 4);
    appendInfoSubchunk(infoPayload, "INAM", meta.title);
    appendInfoSubchunk(infoPayload, "IART", meta.artist);
    appendInfoSubchunk(infoPayload, "IPRD", meta.album);
    if (meta.year > 0) {
        appendInfoSubchunk(infoPayload, "ICRD", QString::number(meta.year));
    }
    if (meta.trackNumber > 0) {
        appendInfoSubchunk(infoPayload, "ITRK", QString::number(meta.trackNumber));
    }

    if (infoPayload.size() > 4) {
        outTrailingListChunk.append("LIST", 4);
        appendLe32(outTrailingListChunk, static_cast<std::uint32_t>(infoPayload.size()));
        outTrailingListChunk.append(infoPayload);
    }

    const std::uint32_t paddedDataBytes = dataBytes + (dataBytes & 1u);
    const std::uint32_t riffSize = 4u + (8u + 16u) + (8u + paddedDataBytes)
                                   + static_cast<std::uint32_t>(outTrailingListChunk.size());

    QByteArray hdr;
    hdr.reserve(44);
    hdr.append("RIFF", 4);
    appendLe32(hdr, riffSize);
    hdr.append("WAVE", 4);
    hdr.append("fmt ", 4);
    appendLe32(hdr, 16u);
    appendLe16(hdr, 1u);     // PCM
    appendLe16(hdr, 2u);     // stereo
    appendLe32(hdr, 44100u); // sample rate
    appendLe32(hdr, 44100u * 4u); // byte rate
    appendLe16(hdr, 4u);     // block align
    appendLe16(hdr, 16u);    // bits per sample
    hdr.append("data", 4);
    appendLe32(hdr, dataBytes);
    return hdr;
}

QString formatExtension(RipFormat fmt) {
    switch (fmt) {
    case RipFormat::Flac: return QStringLiteral("flac");
    case RipFormat::Alac: return QStringLiteral("m4a");
    case RipFormat::Wav: return QStringLiteral("wav");
    }
    return QStringLiteral("flac");
}

} // namespace

CdRipper::CdRipper(std::shared_ptr<CdDriveScheduler> scheduler, QString tempDir, QObject* parent)
    : QObject(parent)
    , m_scheduler(std::move(scheduler))
    , m_tempDir(std::move(tempDir)) {
    QDir().mkpath(m_tempDir);
}

CdRipper::~CdRipper() {
    cancelRip();
    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }
    clearTapBuffer();
}

QString CdRipper::findFfmpegExecutable() {
    // 1. Bundled alongside FlowAlbum.exe
    const QString appDir = QCoreApplication::applicationDirPath();
    const QString localFfmpeg = QDir(appDir).filePath(QStringLiteral("ffmpeg.exe"));
    if (QFileInfo::exists(localFfmpeg)) {
        return localFfmpeg;
    }
    // 2. System PATH
    return QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
}

bool CdRipper::isFfmpegAvailable() {
    return !findFfmpegExecutable().isEmpty();
}

bool CdRipper::writeWavFile(const QString& outputPath,
                            const std::uint8_t* rawPcmBytes,
                            std::size_t rawPcmSize,
                            const WavTrackMeta& meta) {
    if (!rawPcmBytes || rawPcmSize == 0) {
        return false;
    }
    QDir().mkpath(QFileInfo(outputPath).absolutePath());
    QFile f(outputPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    QByteArray trailingList;
    const QByteArray hdr = buildWavHeaderAndInfo(static_cast<std::uint32_t>(rawPcmSize), meta, trailingList);
    if (f.write(hdr) != hdr.size()) return false;
    if (f.write(reinterpret_cast<const char*>(rawPcmBytes), static_cast<qint64>(rawPcmSize)) !=
        static_cast<qint64>(rawPcmSize)) {
        return false;
    }
    if ((rawPcmSize & 1u) != 0) {
        const char zero = 0;
        if (f.write(&zero, 1) != 1) return false;
    }
    if (!trailingList.isEmpty()) {
        if (f.write(trailingList) != trailingList.size()) return false;
    }
    f.flush();
    return true;
}

QString CdRipper::buildAlbumArchiveFolder(const QString& outputRootDir, const CdMetadata& metadata) {
    const QString artistDir = sanitizeWindowsPathSegment(metadata.artist, QStringLiteral("Unknown Artist"));
    const QString cleanAlbum = sanitizeWindowsPathSegment(metadata.title, QStringLiteral("Audio CD"));
    const QString albumDir = (metadata.year > 0)
                                 ? QStringLiteral("%1 - %2").arg(metadata.year).arg(cleanAlbum)
                                 : cleanAlbum;
    return QDir::cleanPath(QDir(QDir(outputRootDir).filePath(artistDir)).filePath(albumDir));
}

void CdRipper::configureListenAndRip(bool enabled, const CdToc& toc) {
    if (!enabled || !toc.isValid()) {
        clearTapBuffer();
        return;
    }

    std::lock_guard<std::mutex> lock(m_tapMutex);
    if (m_tapEnabled && m_tapDiscId == toc.discId && m_tapFile.isOpen()) {
        return;
    }

    if (m_scheduler) {
        m_scheduler->setSectorTap(nullptr);
    }
    if (m_tapFile.isOpen()) {
        m_tapFile.close();
    }
    if (!m_tapFilePath.isEmpty()) {
        QFile::remove(m_tapFilePath);
        m_tapFilePath.clear();
    }

    const std::uint32_t baseLba = toc.tracks.first().startLba;
    const std::uint32_t lastEndLba = toc.tracks.last().endLba;
    if (lastEndLba <= baseLba) {
        return;
    }

    QDir().mkpath(m_tempDir);
    m_tapDiscId = toc.discId;
    m_tapBaseLba = baseLba;
    m_tapTotalSectors = lastEndLba - baseLba;
    m_capturedBitmap.assign(m_tapTotalSectors, 0u);
    m_capturedCount = 0;

    m_tapFilePath = QDir(m_tempDir).filePath(
        QStringLiteral("cd_tap_%1.pcm").arg(sanitizeWindowsPathSegment(toc.discId, QStringLiteral("disc")))
    );
    m_tapFile.setFileName(m_tapFilePath);
    if (!m_tapFile.open(QIODevice::ReadWrite | QIODevice::Truncate)) {
        m_tapEnabled = false;
        return;
    }

    m_tapEnabled = true;
    if (m_scheduler) {
        m_scheduler->setSectorTap(this);
    }
}

void CdRipper::clearTapBuffer() {
    if (m_scheduler) {
        m_scheduler->setSectorTap(nullptr);
    }
    std::lock_guard<std::mutex> lock(m_tapMutex);
    m_tapEnabled = false;
    m_tapDiscId.clear();
    m_tapBaseLba = 0;
    m_tapTotalSectors = 0;
    m_capturedBitmap.clear();
    m_capturedCount = 0;
    if (m_tapFile.isOpen()) {
        m_tapFile.close();
    }
    if (!m_tapFilePath.isEmpty()) {
        QFile::remove(m_tapFilePath);
        m_tapFilePath.clear();
    }
}

int CdRipper::capturedSectorPercent() const {
    std::lock_guard<std::mutex> lock(m_tapMutex);
    if (!m_tapEnabled || m_tapTotalSectors == 0) {
        return 0;
    }
    return static_cast<int>((static_cast<std::uint64_t>(m_capturedCount) * 100ULL) / m_tapTotalSectors);
}

void CdRipper::onSectorsRead(std::uint32_t startLba,
                             std::uint32_t sectorCount,
                             const std::uint8_t* raw2352Bytes) {
    if (!raw2352Bytes || sectorCount == 0) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_tapMutex);
    if (!m_tapEnabled || !m_tapFile.isOpen()) {
        return;
    }
    if (startLba < m_tapBaseLba) {
        return;
    }
    const std::uint32_t relStart = startLba - m_tapBaseLba;
    if (relStart >= m_tapTotalSectors) {
        return;
    }
    const std::uint32_t writable = std::min(sectorCount, m_tapTotalSectors - relStart);
    const qint64 byteOffset = static_cast<qint64>(relStart) * kCdSectorBytes;
    const qint64 byteLen = static_cast<qint64>(writable) * kCdSectorBytes;
    if (m_tapFile.seek(byteOffset) &&
        m_tapFile.write(reinterpret_cast<const char*>(raw2352Bytes), byteLen) == byteLen) {
        for (std::uint32_t i = 0; i < writable; ++i) {
            if (m_capturedBitmap[relStart + i] == 0u) {
                m_capturedBitmap[relStart + i] = 1u;
                ++m_capturedCount;
            }
        }
    }
}

bool CdRipper::readCapturedSectorLocked(std::uint32_t lba, std::uint8_t* out2352) {
    if (!m_tapEnabled || !m_tapFile.isOpen() || lba < m_tapBaseLba) {
        return false;
    }
    const std::uint32_t rel = lba - m_tapBaseLba;
    if (rel >= m_tapTotalSectors || m_capturedBitmap[rel] == 0u) {
        return false;
    }
    const qint64 byteOffset = static_cast<qint64>(rel) * kCdSectorBytes;
    if (!m_tapFile.seek(byteOffset)) {
        return false;
    }
    return m_tapFile.read(reinterpret_cast<char*>(out2352), kCdSectorBytes) == kCdSectorBytes;
}

bool CdRipper::readTrackSectorsWithRetry(const CdTrackToc&,
                                         std::uint32_t lba,
                                         std::uint32_t count,
                                         std::uint8_t* outBuf,
                                         int& errorSectorsOut) {
    // 1. Fast path: if all sectors in this batch were already captured by Listen-and-Rip, read with 0 optical seeks!
    {
        std::lock_guard<std::mutex> lock(m_tapMutex);
        if (m_tapEnabled && m_tapFile.isOpen() && lba >= m_tapBaseLba) {
            const std::uint32_t rel = lba - m_tapBaseLba;
            if (rel + count <= m_tapTotalSectors) {
                bool allCaptured = true;
                for (std::uint32_t i = 0; i < count; ++i) {
                    if (m_capturedBitmap[rel + i] == 0u) {
                        allCaptured = false;
                        break;
                    }
                }
                if (allCaptured) {
                    const qint64 byteOffset = static_cast<qint64>(rel) * kCdSectorBytes;
                    const qint64 byteLen = static_cast<qint64>(count) * kCdSectorBytes;
                    if (m_tapFile.seek(byteOffset) &&
                        m_tapFile.read(reinterpret_cast<char*>(outBuf), byteLen) == byteLen) {
                        return true;
                    }
                }
            }
        }
    }

    // 2. Burst 16-sector optical read via scheduler (respecting playback waterline)
    std::uint32_t winErr = 0;
    if (m_scheduler->readForRip(lba, count, outBuf, &winErr, m_cancelRequested)) {
        return true;
    }
    if (m_cancelRequested.load(std::memory_order_acquire)) {
        return false;
    }

    // 3. Automatic fallback: single-sector read with up to 5 retries per sector
    for (std::uint32_t i = 0; i < count; ++i) {
        if (m_cancelRequested.load(std::memory_order_acquire)) {
            return false;
        }
        std::uint8_t* dst = outBuf + static_cast<std::size_t>(i) * kCdSectorBytes;

        // Check tap cache for individual sector first
        {
            std::lock_guard<std::mutex> lock(m_tapMutex);
            if (readCapturedSectorLocked(lba + i, dst)) {
                continue;
            }
        }

        bool ok = false;
        for (int attempt = 0; attempt < 5; ++attempt) {
            if (m_cancelRequested.load(std::memory_order_acquire)) {
                return false;
            }
            if (m_scheduler->readForRip(lba + i, 1, dst, &winErr, m_cancelRequested)) {
                ok = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
        }

        if (!ok) {
            if (!m_scheduler->checkMediaPresent()) {
                return false;
            }
            // Permanently scratched sector: fill silence so rip finishes cleanly
            std::memset(dst, 0, kCdSectorBytes);
            ++errorSectorsOut;
        }
    }
    return true;
}

bool CdRipper::startFullRip(const CdToc& toc,
                            const CdMetadata& metadata,
                            const QString& outputRootDir,
                            RipFormat format) {
    if (m_ripping.exchange(true, std::memory_order_acq_rel)) {
        return false;
    }
    if (!toc.isValid() || outputRootDir.isEmpty() || !m_scheduler) {
        m_ripping.store(false, std::memory_order_release);
        return false;
    }
    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }

    m_cancelRequested.store(false, std::memory_order_release);
    m_scheduler->setRipActive(true);
    emit ripStarted();

    m_workerThread = std::thread(&CdRipper::ripWorker, this, toc, metadata, outputRootDir, format);
    return true;
}

void CdRipper::cancelRip() {
    m_cancelRequested.store(true, std::memory_order_release);
}

void CdRipper::ripWorker(CdToc toc, CdMetadata metadata, QString outputRootDir, RipFormat format) {
    auto finish = [this](bool ok, const QString& folder, const QString& msg) {
        if (m_scheduler) {
            m_scheduler->setRipActive(false);
        }
        m_ripping.store(false, std::memory_order_release);
        QMetaObject::invokeMethod(this, [this, ok, folder, msg]() {
            emit ripFinished(ok, folder, msg);
        }, Qt::QueuedConnection);
    };

    const QString ffmpegExe = (format == RipFormat::Wav) ? QString() : findFfmpegExecutable();
    if (format != RipFormat::Wav && ffmpegExe.isEmpty()) {
        finish(false, {}, QStringLiteral("未检测到本机 ffmpeg，请先切换为 WAV 无损直写或安装 ffmpeg"));
        return;
    }

    const QString albumFolder = buildAlbumArchiveFolder(outputRootDir, metadata);
    if (!QDir().mkpath(albumFolder)) {
        finish(false, {}, QStringLiteral("无法创建目标归档目录：%1").arg(albumFolder));
        return;
    }

    // Copy cover art into album folder as cover.jpg
    QString savedCoverPath;
    if (!metadata.coverPath.isEmpty() && QFileInfo::exists(metadata.coverPath)) {
        const QString dstCover = QDir(albumFolder).filePath(QStringLiteral("cover.jpg"));
        QFile::remove(dstCover);
        if (QFile::copy(metadata.coverPath, dstCover)) {
            savedCoverPath = dstCover;
        } else {
            savedCoverPath = metadata.coverPath;
        }
    }

    std::uint64_t totalDiscSectors = 0;
    for (const auto& t : toc.tracks) {
        totalDiscSectors += t.lengthSectors;
    }
    if (totalDiscSectors == 0) {
        finish(false, {}, QStringLiteral("光盘无有效音轨扇区"));
        return;
    }

    constexpr std::uint32_t kBatchSectors = 16;
    std::vector<std::uint8_t> batchBuf(kBatchSectors * kCdSectorBytes);
    std::uint64_t sectorsDoneGlobal = 0;
    int totalErrorSectors = 0;
    const QString ext = formatExtension(format);
    const int totalTracks = static_cast<int>(toc.tracks.size());

    for (int i = 0; i < totalTracks; ++i) {
        if (m_cancelRequested.load(std::memory_order_acquire)) {
            finish(false, albumFolder, QStringLiteral("已取消抓轨"));
            return;
        }

        const auto& trk = toc.tracks[i];
        QString trackTitle = QStringLiteral("曲目 %1").arg(trk.trackNumber, 2, 10, QLatin1Char('0'));
        QString trackArtist = metadata.artist;
        if (i < metadata.tracks.size()) {
            if (!metadata.tracks[i].title.trimmed().isEmpty()) {
                trackTitle = metadata.tracks[i].title.trimmed();
            }
            if (!metadata.tracks[i].artist.trimmed().isEmpty()) {
                trackArtist = metadata.tracks[i].artist.trimmed();
            }
        }

        const QString safeTitle = sanitizeWindowsPathSegment(trackTitle, QStringLiteral("Track_%1").arg(trk.trackNumber));
        const bool isMultiDisc = (metadata.discTotal > 1 || metadata.discNumber > 1);
        const QString fileName = isMultiDisc
                                     ? QStringLiteral("%1-%2 - %3.%4")
                                           .arg(std::max(1, metadata.discNumber))
                                           .arg(trk.trackNumber, 2, 10, QLatin1Char('0'))
                                           .arg(safeTitle, ext)
                                     : QStringLiteral("%1 - %2.%3")
                                           .arg(trk.trackNumber, 2, 10, QLatin1Char('0'))
                                           .arg(safeTitle, ext);
        const QString outFilePath = QDir(albumFolder).filePath(fileName);

        const auto emitProgress = [&](double trackProg) {
            const double overall = std::clamp(
                static_cast<double>(sectorsDoneGlobal) / static_cast<double>(totalDiscSectors),
                0.0, 1.0);
            const QString msg = QStringLiteral("正在抓取 %1/%2 · %3%")
                                    .arg(i + 1, 2, 10, QLatin1Char('0'))
                                    .arg(totalTracks, 2, 10, QLatin1Char('0'))
                                    .arg(static_cast<int>(overall * 100.0));
            QMetaObject::invokeMethod(this, [this, overall, i, trackProg, msg]() {
                emit ripProgressChanged(overall, i, trackProg, msg);
            }, Qt::QueuedConnection);
        };

        emitProgress(0.0);

        if (format == RipFormat::Wav) {
            // Stream directly to RIFF WAVE file with LIST/INFO trailer
            QFile outFile(outFilePath);
            if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                finish(false, albumFolder, QStringLiteral("无法写入文件：%1").arg(fileName));
                return;
            }
            const std::uint32_t dataBytes = trk.lengthSectors * kCdSectorBytes;
            WavTrackMeta wm;
            wm.title = trackTitle;
            wm.artist = trackArtist;
            wm.album = metadata.title;
            wm.year = metadata.year;
            wm.trackNumber = trk.trackNumber;

            QByteArray trailingList;
            const QByteArray hdr = buildWavHeaderAndInfo(dataBytes, wm, trailingList);
            outFile.write(hdr);

            std::uint32_t curLba = trk.startLba;
            std::uint32_t trackDone = 0;
            int notifyCounter = 0;
            while (curLba < trk.endLba) {
                if (m_cancelRequested.load(std::memory_order_acquire)) {
                    outFile.close();
                    QFile::remove(outFilePath);
                    finish(false, albumFolder, QStringLiteral("已取消抓轨"));
                    return;
                }
                const std::uint32_t chunk = std::min(kBatchSectors, trk.endLba - curLba);
                if (!readTrackSectorsWithRetry(trk, curLba, chunk, batchBuf.data(), totalErrorSectors)) {
                    outFile.close();
                    QFile::remove(outFilePath);
                    finish(false, albumFolder, QStringLiteral("光驱读取中断，请检查光盘是否在位"));
                    return;
                }
                outFile.write(reinterpret_cast<const char*>(batchBuf.data()),
                              static_cast<qint64>(chunk) * kCdSectorBytes);
                curLba += chunk;
                trackDone += chunk;
                sectorsDoneGlobal += chunk;
                if (++notifyCounter >= 12 || curLba >= trk.endLba) {
                    notifyCounter = 0;
                    emitProgress(static_cast<double>(trackDone) / std::max<std::uint32_t>(1, trk.lengthSectors));
                }
            }
            if ((dataBytes & 1u) != 0) {
                const char zero = 0;
                outFile.write(&zero, 1);
            }
            if (!trailingList.isEmpty()) {
                outFile.write(trailingList);
            }
            outFile.flush();
            outFile.close();
        } else {
            // Stream raw s16le 44.1kHz stereo PCM into ffmpeg stdin pipe -> FLAC / ALAC (.m4a)
            QStringList args;
            args << QStringLiteral("-hide_banner")
                 << QStringLiteral("-loglevel") << QStringLiteral("error")
                 << QStringLiteral("-y")
                 << QStringLiteral("-f") << QStringLiteral("s16le")
                 << QStringLiteral("-ar") << QStringLiteral("44100")
                 << QStringLiteral("-ac") << QStringLiteral("2")
                 << QStringLiteral("-i") << QStringLiteral("pipe:0");

            const bool embedCover = !savedCoverPath.isEmpty() && QFileInfo::exists(savedCoverPath);
            if (embedCover) {
                args << QStringLiteral("-i") << savedCoverPath
                     << QStringLiteral("-map") << QStringLiteral("0:a")
                     << QStringLiteral("-map") << QStringLiteral("1:v")
                     << QStringLiteral("-c:v") << QStringLiteral("mjpeg")
                     << QStringLiteral("-disposition:v") << QStringLiteral("attached_pic");
            }

            if (format == RipFormat::Flac) {
                args << QStringLiteral("-c:a") << QStringLiteral("flac")
                     << QStringLiteral("-compression_level") << QStringLiteral("8");
            } else {
                args << QStringLiteral("-c:a") << QStringLiteral("alac");
            }

            args << QStringLiteral("-metadata") << QStringLiteral("title=%1").arg(trackTitle)
                 << QStringLiteral("-metadata") << QStringLiteral("artist=%1").arg(trackArtist)
                 << QStringLiteral("-metadata") << QStringLiteral("album=%1").arg(metadata.title)
                 << QStringLiteral("-metadata") << QStringLiteral("album_artist=%1").arg(metadata.artist)
                 << QStringLiteral("-metadata") << QStringLiteral("track=%1/%2").arg(trk.trackNumber).arg(totalTracks);
            if (metadata.discTotal > 1 || metadata.discNumber > 1) {
                const int dn = std::max(1, metadata.discNumber);
                const int dt = std::max(dn, metadata.discTotal);
                args << QStringLiteral("-metadata") << QStringLiteral("disc=%1/%2").arg(dn).arg(dt)
                     << QStringLiteral("-metadata") << QStringLiteral("discnumber=%1").arg(dn)
                     << QStringLiteral("-metadata") << QStringLiteral("disctotal=%1").arg(dt);
            }
            if (metadata.year > 0) {
                args << QStringLiteral("-metadata") << QStringLiteral("date=%1").arg(metadata.year);
            }
            args << outFilePath;

            QProcess proc;
            proc.start(ffmpegExe, args);
            if (!proc.waitForStarted(5000)) {
                finish(false, albumFolder, QStringLiteral("启动 ffmpeg 编码进程失败"));
                return;
            }

            std::uint32_t curLba = trk.startLba;
            std::uint32_t trackDone = 0;
            int notifyCounter = 0;
            while (curLba < trk.endLba) {
                if (m_cancelRequested.load(std::memory_order_acquire)) {
                    proc.kill();
                    proc.waitForFinished(2000);
                    QFile::remove(outFilePath);
                    finish(false, albumFolder, QStringLiteral("已取消抓轨"));
                    return;
                }
                const std::uint32_t chunk = std::min(kBatchSectors, trk.endLba - curLba);
                if (!readTrackSectorsWithRetry(trk, curLba, chunk, batchBuf.data(), totalErrorSectors)) {
                    proc.kill();
                    proc.waitForFinished(2000);
                    QFile::remove(outFilePath);
                    finish(false, albumFolder, QStringLiteral("光驱读取中断，请检查光盘是否在位"));
                    return;
                }
                const qint64 bytes = static_cast<qint64>(chunk) * kCdSectorBytes;
                if (proc.write(reinterpret_cast<const char*>(batchBuf.data()), bytes) != bytes) {
                    proc.kill();
                    proc.waitForFinished(2000);
                    QFile::remove(outFilePath);
                    finish(false, albumFolder, QStringLiteral("编码管道写入失败：%1").arg(fileName));
                    return;
                }
                if (proc.bytesToWrite() > 512 * 1024) {
                    proc.waitForBytesWritten(5000);
                }

                curLba += chunk;
                trackDone += chunk;
                sectorsDoneGlobal += chunk;
                if (++notifyCounter >= 12 || curLba >= trk.endLba) {
                    notifyCounter = 0;
                    emitProgress(static_cast<double>(trackDone) / std::max<std::uint32_t>(1, trk.lengthSectors));
                }
            }

            proc.closeWriteChannel();
            if (!proc.waitForFinished(30000) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
                QFile::remove(outFilePath);
                finish(false, albumFolder, QStringLiteral("ffmpeg 编码失败：%1").arg(fileName));
                return;
            }
        }

        emitProgress(1.0);
    }

    const QString summary = (totalErrorSectors > 0)
                                ? QStringLiteral("抓轨完成（%1 首无损已入库，%2 个划伤扇区已静音修正）")
                                      .arg(totalTracks)
                                      .arg(totalErrorSectors)
                                : QStringLiteral("无损抓轨完成 · %1 首已自动归档入库").arg(totalTracks);
    finish(true, albumFolder, summary);
}

} // namespace cd
