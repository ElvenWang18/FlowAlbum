#include "CdTrackSource.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <vector>

namespace cd {

namespace {

constexpr std::uint64_t kOutRate = 48000ULL;
constexpr std::uint64_t kInRate = 44100ULL;

std::uint64_t frames44To48(std::uint64_t f44) noexcept {
    return (f44 * kOutRate + (kInRate / 2)) / kInRate;
}

std::uint64_t frames48To44(std::uint64_t f48) noexcept {
    return (f48 * kInRate + (kOutRate / 2)) / kOutRate;
}

} // namespace

CdTrackSource::CdTrackSource(std::shared_ptr<CdDriveScheduler> scheduler,
                             const CdTrackToc& trackToc,
                             bool startImmediately)
    : m_scheduler(std::move(scheduler))
    , m_track(trackToc)
    , m_totalFrames44k(static_cast<std::uint64_t>(trackToc.lengthSectors) * kCdFramesPerSector)
    , m_totalFrames48k(frames44To48(m_totalFrames44k))
    , m_ring(std::make_unique<audio::SpscStereoRingBuffer<kRingCapacityFrames>>()) {
    m_resampler.initialize();
    if (startImmediately) {
        m_isPrimaryActive.store(true, std::memory_order_release);
        startReaderIfNeeded();
    }
}

CdTrackSource::~CdTrackSource() {
    stopReader();
    if (m_isPrimaryActive.load(std::memory_order_acquire) && m_scheduler) {
        m_scheduler->setPlaybackActive(false);
        m_scheduler->setPlaybackBufferMs(5000);
    }
}

void CdTrackSource::armPreload() {
    startReaderIfNeeded();
}

void CdTrackSource::startReaderIfNeeded() {
    std::lock_guard<std::mutex> lock(m_ctrlMutex);
    if (m_readerStarted || m_stopRequested.load(std::memory_order_acquire)) {
        return;
    }
    if (!m_scheduler || m_track.lengthSectors == 0) {
        m_readerEof.store(true, std::memory_order_release);
        return;
    }
    m_readerStarted = true;
    m_readerThread = std::thread(&CdTrackSource::readerLoop, this);
}

void CdTrackSource::stopReader() {
    m_stopRequested.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(m_ctrlMutex);
        m_ctrlCv.notify_all();
    }
    if (m_readerThread.joinable()) {
        m_readerThread.join();
    }
}

bool CdTrackSource::seekToFrame(std::uint64_t frameIndex) {
    const std::uint64_t clamped = m_totalFrames48k > 0 ? std::min(frameIndex, m_totalFrames48k) : frameIndex;
    m_seekTargetFrame48k.store(clamped, std::memory_order_release);
    m_framesPlayed48k.store(clamped, std::memory_order_release);
    m_readerEof.store(false, std::memory_order_release);
    m_seekPending.store(true, std::memory_order_release);
    m_isPrimaryActive.store(true, std::memory_order_release);
    startReaderIfNeeded();
    {
        std::lock_guard<std::mutex> lock(m_ctrlMutex);
        m_ctrlCv.notify_all();
    }
    return true;
}

std::uint32_t CdTrackSource::readFrames(float* outInterleaved,
                                        std::uint32_t frameCount,
                                        bool& isEof,
                                        bool& isUnderrun) noexcept {
    isEof = false;
    isUnderrun = false;

    if (!m_isPrimaryActive.exchange(true, std::memory_order_acq_rel) && m_scheduler) {
        m_scheduler->setPlaybackActive(true);
    }

    if (m_hardwareError.load(std::memory_order_acquire)) {
        isUnderrun = true;
        return 0;
    }

    // While a seek is being applied by the reader thread, treat as transient underrun (silence)
    if (m_seekPending.load(std::memory_order_acquire)) {
        isUnderrun = true;
        return 0;
    }

    const std::uint32_t got = m_ring->readFrames(outInterleaved, frameCount);
    if (got > 0) {
        m_framesPlayed48k.fetch_add(got, std::memory_order_release);
    }

    const std::uint32_t remainAvail = m_ring->availableToRead();
    if (m_scheduler) {
        m_scheduler->setPlaybackBufferMs(static_cast<int>((remainAvail * 1000ULL) / kOutRate));
    }

    if (got < frameCount) {
        if (m_readerEof.load(std::memory_order_acquire) && remainAvail == 0) {
            isEof = true;
        } else {
            isUnderrun = true;
        }
    }
    return got;
}

void CdTrackSource::readerLoop() {
    if (m_scheduler && m_isPrimaryActive.load(std::memory_order_acquire)) {
        m_scheduler->setPlaybackActive(true);
    }

    std::vector<std::uint8_t> rawBuf(kBatchSectors * kCdSectorBytes);
    std::vector<float> resampledBuf(static_cast<std::size_t>(kBatchSectors * kCdFramesPerSector * 2) * 2);

    std::uint32_t currentLba = m_track.startLba;
    const std::uint32_t endLba = m_track.endLba;
    std::uint32_t skipInitial44kFrames = 0;
    int consecutiveFailures = 0;

    while (!m_stopRequested.load(std::memory_order_acquire)) {
        // Apply pending seek atomically on the producer side (SPSC-safe reset)
        if (m_seekPending.load(std::memory_order_acquire)) {
            const std::uint64_t target48 = m_seekTargetFrame48k.load(std::memory_order_acquire);
            const std::uint64_t target44 = std::min(frames48To44(target48), m_totalFrames44k);
            const std::uint32_t sectorOffset = static_cast<std::uint32_t>(target44 / kCdFramesPerSector);
            skipInitial44kFrames = static_cast<std::uint32_t>(target44 % kCdFramesPerSector);
            currentLba = std::min(m_track.startLba + sectorOffset, endLba);

            m_ring->reset();
            m_resampler.reset();
            m_readerEof.store(false, std::memory_order_release);
            consecutiveFailures = 0;
            m_seekPending.store(false, std::memory_order_release);
        }

        // Track finished reading all sectors; idle cleanly in case user seeks backwards
        if (currentLba >= endLba) {
            m_readerEof.store(true, std::memory_order_release);
            std::unique_lock<std::mutex> lock(m_ctrlMutex);
            m_ctrlCv.wait_for(lock, std::chrono::milliseconds(40), [this]() {
                return m_stopRequested.load(std::memory_order_acquire) ||
                       m_seekPending.load(std::memory_order_acquire);
            });
            continue;
        }

        // Throttle when buffer is comfortably full (~4.5 s ahead)
        const std::uint32_t buffered = m_ring->availableToRead();
        if (m_scheduler && m_isPrimaryActive.load(std::memory_order_acquire)) {
            m_scheduler->setPlaybackBufferMs(static_cast<int>((buffered * 1000ULL) / kOutRate));
        }
        if (buffered >= kHighWaterFrames) {
            std::unique_lock<std::mutex> lock(m_ctrlMutex);
            m_ctrlCv.wait_for(lock, std::chrono::milliseconds(25), [this]() {
                return m_stopRequested.load(std::memory_order_acquire) ||
                       m_seekPending.load(std::memory_order_acquire);
            });
            continue;
        }

        const std::uint32_t toRead = std::min(kBatchSectors, endLba - currentLba);
        std::uint32_t winErr = 0;
        bool readOk = m_scheduler->readForPlayback(currentLba, toRead, rawBuf.data(), &winErr);

        // If burst read failed, degrade to single-sector read with up to 3 retries
        if (!readOk && !m_stopRequested.load(std::memory_order_acquire)) {
            readOk = true;
            for (std::uint32_t s = 0; s < toRead; ++s) {
                if (m_stopRequested.load(std::memory_order_acquire) || m_seekPending.load(std::memory_order_acquire)) {
                    readOk = false;
                    break;
                }
                bool secOk = false;
                for (int attempt = 0; attempt < 3; ++attempt) {
                    if (m_scheduler->readForPlayback(currentLba + s,
                                                     1,
                                                     rawBuf.data() + static_cast<std::size_t>(s) * kCdSectorBytes,
                                                     &winErr)) {
                        secOk = true;
                        break;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                }
                if (!secOk) {
                    if (!m_scheduler->checkMediaPresent()) {
                        readOk = false;
                        break;
                    }
                    // Scratch on single sector: pad silence for this 13.3 ms sector instead of halting
                    std::memset(rawBuf.data() + static_cast<std::size_t>(s) * kCdSectorBytes, 0, kCdSectorBytes);
                }
            }
        }

        if (!readOk) {
            if (m_stopRequested.load(std::memory_order_acquire) || m_seekPending.load(std::memory_order_acquire)) {
                continue;
            }
            ++consecutiveFailures;
            if (consecutiveFailures >= 3 || !m_scheduler->checkMediaPresent()) {
                m_hardwareError.store(true, std::memory_order_release);
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(40));
            continue;
        }

        consecutiveFailures = 0;
        currentLba += toRead;

        const std::int16_t* pcmIn = reinterpret_cast<const std::int16_t*>(rawBuf.data());
        std::uint64_t totalInFrames = static_cast<std::uint64_t>(toRead) * kCdFramesPerSector;
        if (skipInitial44kFrames > 0) {
            const std::uint64_t skip = std::min<std::uint64_t>(skipInitial44kFrames, totalInFrames);
            pcmIn += skip * 2;
            totalInFrames -= skip;
            skipInitial44kFrames = 0;
        }

        std::uint64_t inOffset = 0;
        while (inOffset < totalInFrames &&
               !m_stopRequested.load(std::memory_order_acquire) &&
               !m_seekPending.load(std::memory_order_acquire)) {
            std::uint64_t consumed = 0;
            const std::uint64_t outCap = resampledBuf.size() / 2;
            const std::uint64_t outFrames = m_resampler.processS16ToF32(
                pcmIn + inOffset * 2,
                totalInFrames - inOffset,
                resampledBuf.data(),
                outCap,
                &consumed
            );
            inOffset += std::max<std::uint64_t>(consumed, 1);

            std::uint64_t written = 0;
            while (written < outFrames &&
                   !m_stopRequested.load(std::memory_order_acquire) &&
                   !m_seekPending.load(std::memory_order_acquire)) {
                const std::uint32_t chunk = static_cast<std::uint32_t>(outFrames - written);
                const std::uint32_t w = m_ring->writeFrames(resampledBuf.data() + written * 2, chunk);
                written += w;
                if (w == 0) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(8));
                }
            }
        }
    }
}

} // namespace cd
