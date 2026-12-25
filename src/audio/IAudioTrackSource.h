#pragma once

#include <cstdint>

namespace audio {

// Abstract PCM frame producer delivering interleaved 48 kHz stereo float32 frames
// to GaplessAudioEngine's lock-free real-time WASAPI callback.
class IAudioTrackSource {
public:
    virtual ~IAudioTrackSource() = default;

    // Total output frames at 48 kHz (0 if unknown).
    virtual std::uint64_t totalFrames() const noexcept = 0;

    // Frames already delivered at 48 kHz.
    virtual std::uint64_t framesPlayed() const noexcept = 0;

    // Pull interleaved float32 stereo frames (non-blocking in real-time audio callback).
    // Strictly distinguishes:
    //  - isEof == true: legitimate end of track -> trigger gapless advance to next track
    //  - isUnderrun == true (and !isEof): temporary buffer starvation (e.g. optical drive seek)
    //    -> output silence for remaining frames without skipping track or stopping playback.
    virtual std::uint32_t readFrames(float* outInterleaved,
                                     std::uint32_t frameCount,
                                     bool& isEof,
                                     bool& isUnderrun) noexcept = 0;

    // Seek to target 48 kHz frame position.
    virtual bool seekToFrame(std::uint64_t frameIndex) = 0;

    // Lazy pre-roll trigger invoked when the preceding track approaches its tail (~6s remaining).
    // File sources ignore this; CD sources start their background read-ahead thread here for 0ms gapless transition.
    virtual void armPreload() {}

    // Returns true if the underlying hardware source (e.g., ejected/unplugged optical drive) is lost.
    virtual bool hasHardwareError() const noexcept { return false; }
};

} // namespace audio
