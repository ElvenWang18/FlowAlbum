#pragma once

#include "audio/IAudioTrackSource.h"

#include <QString>
#include <cstdint>
#include <memory>

namespace audio {

// Universal audio track source factory for formats beyond miniaudio's native FLAC/WAV/MP3:
//   Tier 1: Windows Media Foundation (IMFSourceReader) — built into Windows 10/11 (zero external DLLs!).
//           Natively decodes M4A (ALAC & AAC), AAC, WMA, MP4, M4B, ASF, and Windows-installed OGG/Opus.
//   Tier 2: FFmpeg streaming pipe fallback — decodes EVERY remaining format on Earth
//           (APE, WavPack .wv, AIFF, DSD .dsf/.dff, OGG, Opus, MPC, TTA, TAK, AC3, DTS, MKA, WEBM, CAF...).
// Both emit 48000 Hz stereo IEEE float32 PCM through IAudioTrackSource for 0ms gapless + Biquad EQ + Dual WASAPI.
std::unique_ptr<IAudioTrackSource> openUniversalTrackSource(const QString& filePath,
                                                            std::uint32_t targetSampleRate,
                                                            std::uint32_t targetChannels,
                                                            std::int64_t knownDurationMs,
                                                            bool startImmediately);

// Lightweight Windows Media Foundation metadata probe (duration, sampleRate, bitDepth)
// used by MetadataReader when native header parsing doesn't cover a container (e.g. WMA/ASF/M4A fallback).
bool probeAudioPropertiesMediaFoundation(const QString& filePath,
                                         std::int64_t& outDurationMs,
                                         int& outSampleRate,
                                         int& outBitDepth);

} // namespace audio
