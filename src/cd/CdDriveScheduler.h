#pragma once

#include "cd/CdDriveReader.h"
#include "cd/CdTypes.h"

#include <QString>

#include <atomic>
#include <cstdint>
#include <mutex>

namespace cd {

// Real-time sector tap for "Listen-and-Rip": receives raw 2352-byte CDDA sectors
// already read during playback with ZERO extra optical seek overhead.
class ISectorTap {
public:
    virtual ~ISectorTap() = default;
    virtual void onSectorsRead(std::uint32_t startLba,
                               std::uint32_t sectorCount,
                               const std::uint8_t* raw2352Bytes) = 0;
};

// Serializes all Win32 IOCTL access to a single physical optical drive handle.
// Enforces playback-first waterline arbitration (<2000 ms playback buffer yields ripper reads)
// and fans out playback sectors to an optional ISectorTap.
class CdDriveScheduler {
public:
    CdDriveScheduler() = default;
    ~CdDriveScheduler();

    CdDriveScheduler(const CdDriveScheduler&) = delete;
    CdDriveScheduler& operator=(const CdDriveScheduler&) = delete;

    bool openDrive(const QString& driveLetter);
    void closeDrive();
    bool isOpen() const;
    QString driveLetter() const;

    bool checkMediaPresent();
    bool readToc(CdToc& outToc, QString* errorOut = nullptr);
    bool ejectMedia();

    // High-priority read for real-time playback pre-reader; fans out sectors to ISectorTap if registered.
    bool readForPlayback(std::uint32_t startLba,
                         std::uint32_t sectorCount,
                         std::uint8_t* outBuffer,
                         std::uint32_t* winErrorOut = nullptr);

    // Background read for ripping; automatically yields when playback buffer waterline < 2000 ms.
    bool readForRip(std::uint32_t startLba,
                    std::uint32_t sectorCount,
                    std::uint8_t* outBuffer,
                    std::uint32_t* winErrorOut,
                    const std::atomic<bool>& cancelFlag);

    // Playback buffer waterline telemetry updated by CdTrackSource
    void setPlaybackActive(bool active) noexcept { m_playbackActive.store(active, std::memory_order_release); }
    bool isPlaybackActive() const noexcept { return m_playbackActive.load(std::memory_order_acquire); }
    void setPlaybackBufferMs(int ms) noexcept { m_playbackBufferMs.store(ms, std::memory_order_relaxed); }
    int playbackBufferMs() const noexcept { return m_playbackBufferMs.load(std::memory_order_relaxed); }

    void setRipActive(bool active) noexcept { m_ripActive.store(active, std::memory_order_release); }
    bool isRipActive() const noexcept { return m_ripActive.load(std::memory_order_acquire); }

    // Register or clear listen-and-rip sector tap (caller must clear before destroying tap)
    void setSectorTap(ISectorTap* tap);

private:
    mutable std::mutex m_ioMutex;
    CdDriveReader m_reader;

    std::mutex m_tapMutex;
    ISectorTap* m_sectorTap = nullptr;

    std::atomic<bool> m_playbackActive{false};
    std::atomic<bool> m_ripActive{false};
    std::atomic<int> m_playbackBufferMs{5000};
};

} // namespace cd
