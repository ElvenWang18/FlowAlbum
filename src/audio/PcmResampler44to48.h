#pragma once

#include <cstdint>
#include <memory>

namespace audio {

// Lightweight 44.1 kHz s16le stereo -> 48 kHz f32le stereo resampler backed by miniaudio's ma_resampler.
// Implementation resides in GaplessAudioEngine.cpp so MINIAUDIO_IMPLEMENTATION stays in a single TU.
class PcmResampler44to48 {
public:
    PcmResampler44to48();
    ~PcmResampler44to48();

    PcmResampler44to48(const PcmResampler44to48&) = delete;
    PcmResampler44to48& operator=(const PcmResampler44to48&) = delete;

    bool initialize();
    void reset();

    // Resamples interleaved 16-bit signed stereo 44.1 kHz frames into interleaved float32 stereo 48 kHz frames.
    // Returns number of output frames written. inFramesConsumed receives how many input frames were consumed.
    std::uint64_t processS16ToF32(const std::int16_t* inS16,
                                  std::uint64_t inFrames,
                                  float* outF32,
                                  std::uint64_t outCapacityFrames,
                                  std::uint64_t* inFramesConsumed = nullptr);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace audio
