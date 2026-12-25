#pragma once

#include "audio/IAudioTrackSource.h"

#include <QString>
#include <cstdint>
#include <memory>

namespace audio {

// Universal audio track source factory for formats beyond miniaudio's native FLAC/WAV/MP3
// (and virtual CUE slicing [cueStartMs, cueEndMs) for any format):
//   Tier 0 (when FLOWALBUM_HAS_FFMPEG): In-process FFmpeg (libavformat/libavcodec/libswresample) —
//           decodes ALL formats in-process (APE, WavPack, DSD .dsf/.dff, AIFF, OGG, Opus, M4A ALAC/AAC,
//           WMA, AC3, DTS, MPC, TTA, TAK, MKA, WEBM, CAF, FLAC, WAV, MP3...) with ITU-R BS.775 downmix,
//           band-limited resampling to 48 kHz float32 stereo, ms-exact seek, and CUE range slicing.
//   Tier 1: Windows Media Foundation (IMFSourceReader) — built into Windows 10/11 (zero external DLLs!).
//   Tier 2: FFmpeg CLI streaming pipe fallback (if ffmpeg executable is available on PATH/app dir).
std::unique_ptr<IAudioTrackSource> openUniversalTrackSource(const QString& filePath,
                                                            std::uint32_t targetSampleRate,
                                                            std::uint32_t targetChannels,
                                                            std::int64_t knownDurationMs,
                                                            bool startImmediately,
                                                            std::int64_t cueStartMs = 0,
                                                            std::int64_t cueEndMs = 0);

// Universal metadata probe (in-process FFmpeg when enabled, falling back to Windows Media Foundation).
bool probeAudioPropertiesUniversal(const QString& filePath,
                                   std::int64_t& outDurationMs,
                                   int& outSampleRate,
                                   int& outBitDepth);

// Backward-compatible wrapper used by MetadataReader (delegates to probeAudioPropertiesUniversal).
bool probeAudioPropertiesMediaFoundation(const QString& filePath,
                                         std::int64_t& outDurationMs,
                                         int& outSampleRate,
                                         int& outBitDepth);

} // namespace audio
