#pragma once

#include "cd/CdDriveScheduler.h"
#include "cd/CdTypes.h"

#include <QFile>
#include <QObject>
#include <QString>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace cd {

struct WavTrackMeta {
    QString title;
    QString artist;
    QString album;
    int year = 0;
    int trackNumber = 0;
};

// Lossless CD ripper supporting:
//  - One-click full disc rip (FLAC / ALAC .m4a via ffmpeg stdin pipe, or native pure-C++ WAV with LIST/INFO)
//  - Listen-and-Rip ISectorTap tee bitmap (reuses already-played sectors with 0 extra seeks)
//  - 16-sector burst reads with automatic fallback to 1-sector x 5 retries on scratched discs
//  - Safe Windows path sanitization & automatic album folder layout
class CdRipper : public QObject, public ISectorTap {
    Q_OBJECT

public:
    CdRipper(std::shared_ptr<CdDriveScheduler> scheduler, QString tempDir, QObject* parent = nullptr);
    ~CdRipper() override;

    // Locate ffmpeg executable in PATH or application directory.
    static QString findFfmpegExecutable();
    static bool isFfmpegAvailable();

    // Pure C++ lossless RIFF WAVE writer with standard LIST/INFO metadata chunk (44.1 kHz, 16-bit stereo).
    static bool writeWavFile(const QString& outputPath,
                             const std::uint8_t* rawPcmBytes,
                             std::size_t rawPcmSize,
                             const WavTrackMeta& meta);

    // Prepare or tear down Listen-and-Rip tee buffer for the active disc.
    void configureListenAndRip(bool enabled, const CdToc& toc);
    void clearTapBuffer();
    int capturedSectorPercent() const;

    // ISectorTap implementation (called from CdTrackSource reader thread via CdDriveScheduler).
    void onSectorsRead(std::uint32_t startLba,
                       std::uint32_t sectorCount,
                       const std::uint8_t* raw2352Bytes) override;

    bool isRipping() const noexcept { return m_ripping.load(std::memory_order_acquire); }

    bool startFullRip(const CdToc& toc,
                      const CdMetadata& metadata,
                      const QString& outputRootDir,
                      RipFormat format);
    void cancelRip();

    // Build target archive folder path: <outputRoot>/<Artist>/<Year - Album> (or <Album>).
    static QString buildAlbumArchiveFolder(const QString& outputRootDir, const CdMetadata& metadata);

signals:
    void ripStarted();
    void ripProgressChanged(double overallProgress, int trackIndex, double trackProgress, const QString& statusText);
    void ripFinished(bool success, const QString& albumFolder, const QString& summaryMessage);

private:
    bool readCapturedSectorLocked(std::uint32_t lba, std::uint8_t* out2352);
    bool readTrackSectorsWithRetry(const CdTrackToc& track,
                                   std::uint32_t lba,
                                   std::uint32_t count,
                                   std::uint8_t* outBuf,
                                   int& errorSectorsOut);
    void ripWorker(CdToc toc, CdMetadata metadata, QString outputRootDir, RipFormat format);

    std::shared_ptr<CdDriveScheduler> m_scheduler;
    QString m_tempDir;

    mutable std::mutex m_tapMutex;
    bool m_tapEnabled = false;
    QString m_tapDiscId;
    std::uint32_t m_tapBaseLba = 0;
    std::uint32_t m_tapTotalSectors = 0;
    std::vector<std::uint8_t> m_capturedBitmap;
    std::uint32_t m_capturedCount = 0;
    QString m_tapFilePath;
    QFile m_tapFile;

    std::atomic<bool> m_ripping{false};
    std::atomic<bool> m_cancelRequested{false};
    std::thread m_workerThread;
};

} // namespace cd
