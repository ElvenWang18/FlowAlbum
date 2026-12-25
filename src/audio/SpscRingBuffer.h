#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>

namespace audio {

// Wait-free Single-Producer Single-Consumer (SPSC) stereo float32 ring buffer.
// Producer: Primary WASAPI device callback (writes raw decoded PCM before channel-A EQ/volume).
// Consumer: Secondary WASAPI device callback (reads raw PCM and applies independent channel-B EQ/volume).
template <std::uint32_t CapacityFrames = 32768>
class SpscStereoRingBuffer {
    static_assert((CapacityFrames & (CapacityFrames - 1)) == 0, "CapacityFrames must be a power of 2");

public:
    static constexpr std::uint32_t kMask = CapacityFrames - 1;
    static constexpr std::uint32_t kChannels = 2;

    void reset() noexcept {
        m_writePos.store(0, std::memory_order_release);
        m_readPos.store(0, std::memory_order_release);
    }

    std::uint32_t availableToRead() const noexcept {
        const std::uint64_t w = m_writePos.load(std::memory_order_acquire);
        const std::uint64_t r = m_readPos.load(std::memory_order_relaxed);
        return (w >= r) ? static_cast<std::uint32_t>(std::min<std::uint64_t>(w - r, CapacityFrames)) : 0;
    }

    std::uint32_t writeFrames(const float* interleavedSrc, std::uint32_t frameCount) noexcept {
        const std::uint64_t w = m_writePos.load(std::memory_order_relaxed);
        const std::uint64_t r = m_readPos.load(std::memory_order_acquire);
        const std::uint64_t used = (w >= r) ? (w - r) : 0;
        const std::uint32_t freeFrames = (used < CapacityFrames)
                                             ? static_cast<std::uint32_t>(CapacityFrames - used)
                                             : 0;
        const std::uint32_t toWrite = std::min(frameCount, freeFrames);
        if (toWrite == 0) {
            return 0;
        }

        const std::uint32_t startIdx = static_cast<std::uint32_t>(w & kMask);
        const std::uint32_t firstPart = std::min(toWrite, CapacityFrames - startIdx);
        const std::uint32_t secondPart = toWrite - firstPart;

        std::memcpy(m_buffer.data() + static_cast<std::size_t>(startIdx) * kChannels,
                    interleavedSrc,
                    static_cast<std::size_t>(firstPart) * kChannels * sizeof(float));
        if (secondPart > 0) {
            std::memcpy(m_buffer.data(),
                        interleavedSrc + static_cast<std::size_t>(firstPart) * kChannels,
                        static_cast<std::size_t>(secondPart) * kChannels * sizeof(float));
        }

        m_writePos.store(w + toWrite, std::memory_order_release);
        return toWrite;
    }

    std::uint32_t readFrames(float* interleavedDst, std::uint32_t frameCount) noexcept {
        const std::uint64_t r = m_readPos.load(std::memory_order_relaxed);
        const std::uint64_t w = m_writePos.load(std::memory_order_acquire);
        const std::uint64_t avail = (w >= r) ? (w - r) : 0;
        const std::uint32_t toRead = static_cast<std::uint32_t>(std::min<std::uint64_t>(frameCount, avail));
        if (toRead == 0) {
            return 0;
        }

        const std::uint32_t startIdx = static_cast<std::uint32_t>(r & kMask);
        const std::uint32_t firstPart = std::min(toRead, CapacityFrames - startIdx);
        const std::uint32_t secondPart = toRead - firstPart;

        std::memcpy(interleavedDst,
                    m_buffer.data() + static_cast<std::size_t>(startIdx) * kChannels,
                    static_cast<std::size_t>(firstPart) * kChannels * sizeof(float));
        if (secondPart > 0) {
            std::memcpy(interleavedDst + static_cast<std::size_t>(firstPart) * kChannels,
                        m_buffer.data(),
                        static_cast<std::size_t>(secondPart) * kChannels * sizeof(float));
        }

        m_readPos.store(r + toRead, std::memory_order_release);
        return toRead;
    }

    std::uint32_t skipFrames(std::uint32_t frameCount) noexcept {
        const std::uint64_t r = m_readPos.load(std::memory_order_relaxed);
        const std::uint64_t w = m_writePos.load(std::memory_order_acquire);
        const std::uint64_t avail = (w >= r) ? (w - r) : 0;
        const std::uint32_t toSkip = static_cast<std::uint32_t>(std::min<std::uint64_t>(frameCount, avail));
        if (toSkip > 0) {
            m_readPos.store(r + toSkip, std::memory_order_release);
        }
        return toSkip;
    }

private:
    std::array<float, static_cast<std::size_t>(CapacityFrames) * kChannels> m_buffer{};
    alignas(64) std::atomic<std::uint64_t> m_writePos{0};
    alignas(64) std::atomic<std::uint64_t> m_readPos{0};
};

} // namespace audio
