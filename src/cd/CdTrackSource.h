#pragma once

#include "audio/IAudioTrackSource.h"
#include "audio/PcmResampler44to48.h"
#include "audio/SpscRingBuffer.h"
#include "cd/CdDriveScheduler.h"
#include "cd/CdTypes.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>

namespace cd {

// Real-time Audio CD track source implementing IAudioTrackSource:
//  - Background reader thread pulls 16-sector CDDA bursts via CdDriveScheduler
//  - Resamples 44.1 kHz s16le -> 48 kHz f32le via PcmResampler44to48
//  - Buffers into lock-free SpscStereoRingBuffer<262144> (~5.46 s @ 48 kHz)
//  - Lazy Pre-roll via armPreload() enables 0 ms gapless track transitions without fighting current pickup
class CdTrackSource final : public audio::IAudioTrackSource {
public:
    CdTrackSource(std::shared_ptr<CdDriveScheduler> scheduler,
                  const CdTrackToc& trackToc,
                  bool startImmediately = true);
    ~CdTrackSource() override;

    std::uint64_t totalFrames() const noexcept override { return m_totalFrames48k; }
    std::uint64_t framesPlayed() const noexcept override {
        return m_framesPlayed48k.load(std::memory_order_acquire);
    }

    std::uint32_t readFrames(float* outInterleaved,
                             std::uint32_t frameCount,
                             bool& isEof,
                             bool& isUnderrun) noexcept override;

    bool seekToFrame(std::uint64_t frameIndex) override;
    void armPreload() override;
    bool hasHardwareError() const noexcept override {
        return m_hardwareError.load(std::memory_order_acquire);
    }

private:
    void startReaderIfNeeded();
    void stopReader();
    void readerLoop();

    static constexpr std::uint32_t kRingCapacityFrames = 262144; // ~5.46 s @ 48 kHz
    static constexpr std::uint32_t kBatchSectors = 16;           // 16 * 2352 = 37632 bytes (~213 ms)
    static constexpr std::uint32_t kHighWaterFrames = 216000;    // ~4.5 s pause-read threshold

    std::shared_ptr<CdDriveScheduler> m_scheduler;
    CdTrackToc m_track;
    std::uint64_t m_totalFrames44k = 0;
    std::uint64_t m_totalFrames48k = 0;

    std::unique_ptr<audio::SpscStereoRingBuffer<kRingCapacityFrames>> m_ring;
    audio::PcmResampler44to48 m_resampler;

    std::mutex m_ctrlMutex;
    std::condition_variable m_ctrlCv;
    std::thread m_readerThread;
    bool m_readerStarted = false;

    std::atomic<bool> m_stopRequested{false};
    std::atomic<bool> m_seekPending{false};
    std::atomic<std::uint64_t> m_seekTargetFrame48k{0};
    std::atomic<bool> m_readerEof{false};
    std::atomic<bool> m_hardwareError{false};
    std::atomic<std::uint64_t> m_framesPlayed48k{0};
    std::atomic<bool> m_isPrimaryActive{false};
};

} // namespace cd
