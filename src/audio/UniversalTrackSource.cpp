#include "UniversalTrackSource.h"

#include "audio/SpscRingBuffer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <propvarutil.h>
#endif

namespace audio {

namespace {

// Clean lightweight streaming linear-interpolated stereo float32 resampler (srcRate -> dstRate)
// so MediaFoundationTrackSource outputs exact 48000 Hz stereo PCM without touching miniaudio's TU.
class StereoLinearResampler {
public:
    void configure(std::uint32_t srcRate, std::uint32_t dstRate) {
        m_srcRate = std::max<std::uint32_t>(1, srcRate);
        m_dstRate = std::max<std::uint32_t>(1, dstRate);
        m_ratio = static_cast<double>(m_srcRate) / static_cast<double>(m_dstRate);
        reset();
    }

    void reset() {
        m_frac = 0.0;
        m_hasPrev = false;
        m_prevL = 0.0f;
        m_prevR = 0.0f;
    }

    void process(const float* inInterleaved, std::size_t inFrames, std::vector<float>& outAppend) {
        if (inFrames == 0) return;
        if (m_srcRate == m_dstRate) {
            outAppend.insert(outAppend.end(), inInterleaved, inInterleaved + inFrames * 2);
            return;
        }

        // Prepend previous boundary frame so cross-buffer interpolation is 100% click-free
        std::size_t baseOffset = 0;
        if (m_hasPrev) {
            m_scratch.resize((inFrames + 1) * 2);
            m_scratch[0] = m_prevL;
            m_scratch[1] = m_prevR;
            std::memcpy(m_scratch.data() + 2, inInterleaved, inFrames * 2 * sizeof(float));
            baseOffset = 1;
        } else {
            m_scratch.assign(inInterleaved, inInterleaved + inFrames * 2);
            m_hasPrev = true;
        }

        const std::size_t availFrames = m_scratch.size() / 2;
        double pos = m_frac;
        while (pos + 1.0 < static_cast<double>(availFrames)) {
            const std::size_t idx = static_cast<std::size_t>(pos);
            const float f = static_cast<float>(pos - static_cast<double>(idx));
            const float l0 = m_scratch[idx * 2];
            const float r0 = m_scratch[idx * 2 + 1];
            const float l1 = m_scratch[(idx + 1) * 2];
            const float r1 = m_scratch[(idx + 1) * 2 + 1];
            outAppend.push_back(l0 + (l1 - l0) * f);
            outAppend.push_back(r0 + (r1 - r0) * f);
            pos += m_ratio;
        }

        const std::size_t lastIdx = availFrames - 1;
        m_prevL = m_scratch[lastIdx * 2];
        m_prevR = m_scratch[lastIdx * 2 + 1];
        m_frac = pos - static_cast<double>(lastIdx);
        (void)baseOffset;
    }

private:
    std::uint32_t m_srcRate = 48000;
    std::uint32_t m_dstRate = 48000;
    double m_ratio = 1.0;
    double m_frac = 0.0;
    bool m_hasPrev = false;
    float m_prevL = 0.0f;
    float m_prevR = 0.0f;
    std::vector<float> m_scratch;
};

QString findFfmpegPath() {
    const QString local = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("ffmpeg.exe"));
    if (QFileInfo::exists(local)) {
        return local;
    }
    return QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
}

#ifdef _WIN32

// Process-wide Media Foundation initialization guard (safe across threads)
bool ensureMediaFoundationStarted() {
    static std::once_flag s_once;
    static bool s_ok = false;
    std::call_once(s_once, []() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        s_ok = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET));
    });
    return s_ok;
}

// =============================================================================
// TIER 1: Native Windows Media Foundation Track Source (M4A/ALAC/AAC/WMA/MP4/...)
// =============================================================================
class MediaFoundationTrackSource final : public IAudioTrackSource {
public:
    MediaFoundationTrackSource() = default;
    ~MediaFoundationTrackSource() override {
        stopWorker();
    }

    bool open(const QString& filePath,
              std::uint32_t targetSampleRate,
              std::uint32_t targetChannels,
              std::int64_t knownDurationMs,
              bool startImmediately) {
        if (!ensureMediaFoundationStarted() || targetChannels != 2) {
            return false;
        }
        m_filePath = filePath;
        m_targetSampleRate = targetSampleRate;

        // Quick probe on calling thread to confirm Media Foundation truly supports this file
        IMFSourceReader* probeReader = nullptr;
        std::uint32_t srcRate = 0;
        std::uint32_t srcChannels = 0;
        std::int64_t durMs = 0;
        if (!createConfiguredReader(filePath, &probeReader, srcRate, srcChannels, durMs)) {
            return false;
        }
        probeReader->Release();

        if (durMs <= 0) durMs = knownDurationMs;
        if (durMs > 0) {
            m_totalFrames = static_cast<std::uint64_t>((durMs * static_cast<std::int64_t>(targetSampleRate)) / 1000LL);
        }

        if (startImmediately) {
            startWorkerAtFrame(0);
        }
        return true;
    }

    std::uint64_t totalFrames() const noexcept override { return m_totalFrames; }
    std::uint64_t framesPlayed() const noexcept override {
        return m_framesPlayed.load(std::memory_order_acquire);
    }

    std::uint32_t readFrames(float* outInterleaved,
                             std::uint32_t frameCount,
                             bool& isEof,
                             bool& isUnderrun) noexcept override {
        isEof = false;
        isUnderrun = false;
        if (!m_workerStarted.load(std::memory_order_acquire)) {
            isUnderrun = true;
            return 0;
        }
        const std::uint32_t got = m_ring->readFrames(outInterleaved, frameCount);
        m_framesPlayed.fetch_add(got, std::memory_order_release);
        if (got < frameCount) {
            if (m_eofReached.load(std::memory_order_acquire) && m_ring->availableToRead() == 0) {
                isEof = true;
            } else {
                isUnderrun = true;
            }
        }
        return got;
    }

    bool seekToFrame(std::uint64_t frameIndex) override {
        const std::uint64_t clamped = m_totalFrames > 0 ? std::min(frameIndex, m_totalFrames) : frameIndex;
        startWorkerAtFrame(clamped);
        return true;
    }

    void armPreload() override {
        if (!m_workerStarted.load(std::memory_order_acquire)) {
            startWorkerAtFrame(0);
        }
    }

private:
    static bool createConfiguredReader(const QString& filePath,
                                       IMFSourceReader** outReader,
                                       std::uint32_t& outSrcRate,
                                       std::uint32_t& outSrcChannels,
                                       std::int64_t& outDurationMs) {
        *outReader = nullptr;
        outSrcRate = 48000;
        outSrcChannels = 2;
        outDurationMs = 0;

        IMFSourceReader* reader = nullptr;
        const std::wstring wpath = filePath.toStdWString();
        HRESULT hr = MFCreateSourceReaderFromURL(wpath.c_str(), nullptr, &reader);
        if (FAILED(hr) || !reader) {
            return false;
        }

        // Disable all non-audio streams, select first audio stream
        reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        hr = reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);
        if (FAILED(hr)) {
            reader->Release();
            return false;
        }

        // Request uncompressed IEEE float PCM
        IMFMediaType* partialType = nullptr;
        hr = MFCreateMediaType(&partialType);
        if (SUCCEEDED(hr) && partialType) {
            partialType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            partialType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
            hr = reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, partialType);
            partialType->Release();
        }
        if (FAILED(hr)) {
            reader->Release();
            return false;
        }

        IMFMediaType* actualType = nullptr;
        hr = reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &actualType);
        if (SUCCEEDED(hr) && actualType) {
            UINT32 sr = 48000;
            UINT32 ch = 2;
            actualType->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &sr);
            actualType->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
            outSrcRate = sr > 0 ? sr : 48000;
            outSrcChannels = ch > 0 ? ch : 2;
            actualType->Release();
        }

        PROPVARIANT var;
        PropVariantInit(&var);
        if (SUCCEEDED(reader->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE),
                                                       MF_PD_DURATION, &var))) {
            if (var.vt == VT_UI8) {
                outDurationMs = static_cast<std::int64_t>(var.uhVal.QuadPart / 10000ULL);
            } else if (var.vt == VT_I8) {
                outDurationMs = static_cast<std::int64_t>(var.hVal.QuadPart / 10000LL);
            }
        }
        PropVariantClear(&var);

        *outReader = reader;
        return true;
    }

    void stopWorker() {
        m_stopFlag.store(true, std::memory_order_release);
        if (m_worker.joinable()) {
            m_worker.join();
        }
        m_workerStarted.store(false, std::memory_order_release);
    }

    void startWorkerAtFrame(std::uint64_t startFrame) {
        stopWorker();
        m_stopFlag.store(false, std::memory_order_release);
        m_eofReached.store(false, std::memory_order_release);
        m_ring->reset();
        m_framesPlayed.store(startFrame, std::memory_order_release);
        m_workerStarted.store(true, std::memory_order_release);

        m_worker = std::thread([this, startFrame]() {
            CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            IMFSourceReader* reader = nullptr;
            std::uint32_t srcRate = 48000;
            std::uint32_t srcChannels = 2;
            std::int64_t durMs = 0;

            if (!createConfiguredReader(m_filePath, &reader, srcRate, srcChannels, durMs)) {
                m_eofReached.store(true, std::memory_order_release);
                CoUninitialize();
                return;
            }

            if (startFrame > 0) {
                const LONGLONG seekHns = static_cast<LONGLONG>((startFrame * 10000000ULL) / m_targetSampleRate);
                PROPVARIANT posVar;
                PropVariantInit(&posVar);
                posVar.vt = VT_I8;
                posVar.hVal.QuadPart = seekHns;
                reader->SetCurrentPosition(GUID_NULL, posVar);
                PropVariantClear(&posVar);
            }

            StereoLinearResampler resampler;
            resampler.configure(srcRate, m_targetSampleRate);

            std::vector<float> stereoIn;
            std::vector<float> resampledOut;
            resampledOut.reserve(16384);

            while (!m_stopFlag.load(std::memory_order_acquire)) {
                // Keep ring comfortably buffered (~1.5s max headroom) without busy spinning
                if (m_ring->availableToRead() > m_targetSampleRate) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(12));
                    continue;
                }

                DWORD streamFlags = 0;
                LONGLONG timestamp = 0;
                IMFSample* sample = nullptr;
                const HRESULT hr = reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM),
                                                      0, nullptr, &streamFlags, &timestamp, &sample);
                if (FAILED(hr) || (streamFlags & MF_SOURCE_READERF_ENDOFSTREAM)) {
                    if (sample) sample->Release();
                    break;
                }
                if (streamFlags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
                    IMFMediaType* newType = nullptr;
                    if (SUCCEEDED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &newType)) && newType) {
                        UINT32 sr = srcRate;
                        UINT32 ch = srcChannels;
                        newType->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &sr);
                        newType->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
                        srcRate = sr > 0 ? sr : srcRate;
                        srcChannels = ch > 0 ? ch : srcChannels;
                        resampler.configure(srcRate, m_targetSampleRate);
                        newType->Release();
                    }
                }
                if (!sample) {
                    continue;
                }

                IMFMediaBuffer* buf = nullptr;
                if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf)) && buf) {
                    BYTE* ptr = nullptr;
                    DWORD byteLen = 0;
                    if (SUCCEEDED(buf->Lock(&ptr, nullptr, &byteLen)) && ptr && byteLen > 0) {
                        const std::size_t totalFloats = byteLen / sizeof(float);
                        const std::size_t frames = (srcChannels > 0) ? (totalFloats / srcChannels) : 0;
                        const auto* fptr = reinterpret_cast<const float*>(ptr);

                        stereoIn.resize(frames * 2);
                        if (srcChannels == 2) {
                            std::memcpy(stereoIn.data(), fptr, frames * 2 * sizeof(float));
                        } else if (srcChannels == 1) {
                            for (std::size_t i = 0; i < frames; ++i) {
                                stereoIn[i * 2] = fptr[i];
                                stereoIn[i * 2 + 1] = fptr[i];
                            }
                        } else {
                            // Downmix multichannel (e.g. 5.1) front L/R cleanly
                            for (std::size_t i = 0; i < frames; ++i) {
                                stereoIn[i * 2] = fptr[i * srcChannels];
                                stereoIn[i * 2 + 1] = fptr[i * srcChannels + 1];
                            }
                        }
                        buf->Unlock();

                        resampledOut.clear();
                        resampler.process(stereoIn.data(), frames, resampledOut);

                        // Push into wait-free ring buffer (blocking gently if full)
                        std::size_t framesLeft = resampledOut.size() / 2;
                        std::size_t offset = 0;
                        while (framesLeft > 0 && !m_stopFlag.load(std::memory_order_acquire)) {
                            const std::uint32_t pushed = m_ring->writeFrames(
                                resampledOut.data() + offset * 2,
                                static_cast<std::uint32_t>(std::min<std::size_t>(framesLeft, 8192))
                            );
                            if (pushed == 0) {
                                std::this_thread::sleep_for(std::chrono::milliseconds(6));
                                continue;
                            }
                            offset += pushed;
                            framesLeft -= pushed;
                        }
                    }
                    buf->Release();
                }
                sample->Release();
            }

            reader->Release();
            m_eofReached.store(true, std::memory_order_release);
            CoUninitialize();
        });
    }

    QString m_filePath;
    std::uint32_t m_targetSampleRate = 48000;
    std::uint64_t m_totalFrames = 0;
    std::atomic<std::uint64_t> m_framesPlayed{0};
    std::atomic<bool> m_stopFlag{false};
    std::atomic<bool> m_eofReached{false};
    std::atomic<bool> m_workerStarted{false};
    std::unique_ptr<SpscStereoRingBuffer<131072>> m_ring = std::make_unique<SpscStereoRingBuffer<131072>>(); // ~2.7s @ 48 kHz
    std::thread m_worker;
};

#endif // _WIN32

// =============================================================================
// TIER 2: FFmpeg Universal Pipe Track Source (APE / WavPack / AIFF / DSD / OGG / Opus / ...)
// =============================================================================
class FfmpegTrackSource final : public IAudioTrackSource {
public:
    FfmpegTrackSource() = default;
    ~FfmpegTrackSource() override {
        stopWorker();
    }

    bool open(const QString& filePath,
              const QString& ffmpegExe,
              std::uint32_t targetSampleRate,
              std::int64_t knownDurationMs,
              bool startImmediately) {
        if (ffmpegExe.isEmpty() || !QFileInfo::exists(filePath)) {
            return false;
        }
        m_filePath = filePath;
        m_ffmpegExe = ffmpegExe;
        m_targetSampleRate = targetSampleRate;
        if (knownDurationMs > 0) {
            m_totalFrames = static_cast<std::uint64_t>((knownDurationMs * static_cast<std::int64_t>(targetSampleRate)) / 1000LL);
        }
        if (startImmediately) {
            startWorkerAtFrame(0);
        }
        return true;
    }

    std::uint64_t totalFrames() const noexcept override { return m_totalFrames; }
    std::uint64_t framesPlayed() const noexcept override {
        return m_framesPlayed.load(std::memory_order_acquire);
    }

    std::uint32_t readFrames(float* outInterleaved,
                             std::uint32_t frameCount,
                             bool& isEof,
                             bool& isUnderrun) noexcept override {
        isEof = false;
        isUnderrun = false;
        if (!m_workerStarted.load(std::memory_order_acquire)) {
            isUnderrun = true;
            return 0;
        }
        const std::uint32_t got = m_ring->readFrames(outInterleaved, frameCount);
        m_framesPlayed.fetch_add(got, std::memory_order_release);
        if (got < frameCount) {
            if (m_eofReached.load(std::memory_order_acquire) && m_ring->availableToRead() == 0) {
                isEof = true;
            } else {
                isUnderrun = true;
            }
        }
        return got;
    }

    bool seekToFrame(std::uint64_t frameIndex) override {
        const std::uint64_t clamped = m_totalFrames > 0 ? std::min(frameIndex, m_totalFrames) : frameIndex;
        startWorkerAtFrame(clamped);
        return true;
    }

    void armPreload() override {
        if (!m_workerStarted.load(std::memory_order_acquire)) {
            startWorkerAtFrame(0);
        }
    }

private:
    void stopWorker() {
        m_stopFlag.store(true, std::memory_order_release);
        if (m_worker.joinable()) {
            m_worker.join();
        }
        m_workerStarted.store(false, std::memory_order_release);
    }

    void startWorkerAtFrame(std::uint64_t startFrame) {
        stopWorker();
        m_stopFlag.store(false, std::memory_order_release);
        m_eofReached.store(false, std::memory_order_release);
        m_ring->reset();
        m_framesPlayed.store(startFrame, std::memory_order_release);
        m_workerStarted.store(true, std::memory_order_release);

        m_worker = std::thread([this, startFrame]() {
            QProcess proc;
            QStringList args;
            args << QStringLiteral("-hide_banner")
                 << QStringLiteral("-loglevel") << QStringLiteral("error");
            if (startFrame > 0) {
                const double sec = static_cast<double>(startFrame) / static_cast<double>(m_targetSampleRate);
                args << QStringLiteral("-ss") << QString::number(sec, 'f', 3);
            }
            args << QStringLiteral("-i") << m_filePath
                 << QStringLiteral("-vn") << QStringLiteral("-sn") << QStringLiteral("-dn")
                 << QStringLiteral("-f") << QStringLiteral("f32le")
                 << QStringLiteral("-ac") << QStringLiteral("2")
                 << QStringLiteral("-ar") << QString::number(m_targetSampleRate)
                 << QStringLiteral("pipe:1");

            proc.start(m_ffmpegExe, args, QIODevice::ReadOnly);
            if (!proc.waitForStarted(4000)) {
                m_eofReached.store(true, std::memory_order_release);
                return;
            }

            QByteArray pending;
            pending.reserve(32768);
            constexpr int kFrameBytes = 8; // 2ch * float32

            while (!m_stopFlag.load(std::memory_order_acquire)) {
                if (m_ring->availableToRead() > m_targetSampleRate) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    continue;
                }

                if (proc.bytesAvailable() <= 0) {
                    if (!proc.waitForReadyRead(40)) {
                        if (proc.state() == QProcess::NotRunning && proc.bytesAvailable() <= 0) {
                            break;
                        }
                        continue;
                    }
                }

                const QByteArray chunk = proc.read(32768);
                if (chunk.isEmpty()) {
                    if (proc.state() == QProcess::NotRunning) break;
                    continue;
                }
                pending.append(chunk);

                const int completeFrames = pending.size() / kFrameBytes;
                if (completeFrames > 0) {
                    const auto* fptr = reinterpret_cast<const float*>(pending.constData());
                    int remaining = completeFrames;
                    int offset = 0;
                    while (remaining > 0 && !m_stopFlag.load(std::memory_order_acquire)) {
                        const std::uint32_t pushed = m_ring->writeFrames(
                            fptr + offset * 2,
                            static_cast<std::uint32_t>(std::min(remaining, 8192))
                        );
                        if (pushed == 0) {
                            std::this_thread::sleep_for(std::chrono::milliseconds(6));
                            continue;
                        }
                        offset += static_cast<int>(pushed);
                        remaining -= static_cast<int>(pushed);
                    }
                    pending.remove(0, completeFrames * kFrameBytes);
                }
            }

            if (proc.state() != QProcess::NotRunning) {
                proc.kill();
                proc.waitForFinished(1500);
            }
            m_eofReached.store(true, std::memory_order_release);
        });
    }

    QString m_filePath;
    QString m_ffmpegExe;
    std::uint32_t m_targetSampleRate = 48000;
    std::uint64_t m_totalFrames = 0;
    std::atomic<std::uint64_t> m_framesPlayed{0};
    std::atomic<bool> m_stopFlag{false};
    std::atomic<bool> m_eofReached{false};
    std::atomic<bool> m_workerStarted{false};
    std::unique_ptr<SpscStereoRingBuffer<131072>> m_ring = std::make_unique<SpscStereoRingBuffer<131072>>();
    std::thread m_worker;
};

} // namespace

std::unique_ptr<IAudioTrackSource> openUniversalTrackSource(const QString& filePath,
                                                            std::uint32_t targetSampleRate,
                                                            std::uint32_t targetChannels,
                                                            std::int64_t knownDurationMs,
                                                            bool startImmediately) {
#ifdef _WIN32
    // Tier 1: Native Windows Media Foundation (M4A/ALAC/AAC/WMA/MP4/OGG/Opus — zero external deps!)
    auto mfSrc = std::make_unique<MediaFoundationTrackSource>();
    if (mfSrc->open(filePath, targetSampleRate, targetChannels, knownDurationMs, startImmediately)) {
        return mfSrc;
    }
#endif

    // Tier 2: Universal FFmpeg streaming pipe fallback (APE, WavPack, AIFF, DSD, OGG, Opus, MPC, TTA, ...)
    const QString ffmpegExe = findFfmpegPath();
    if (!ffmpegExe.isEmpty()) {
        auto ffSrc = std::make_unique<FfmpegTrackSource>();
        if (ffSrc->open(filePath, ffmpegExe, targetSampleRate, knownDurationMs, startImmediately)) {
            return ffSrc;
        }
    }

    return nullptr;
}

bool probeAudioPropertiesMediaFoundation(const QString& filePath,
                                         std::int64_t& outDurationMs,
                                         int& outSampleRate,
                                         int& outBitDepth) {
#ifdef _WIN32
    if (!ensureMediaFoundationStarted()) return false;

    IMFSourceReader* reader = nullptr;
    const std::wstring wpath = filePath.toStdWString();
    if (FAILED(MFCreateSourceReaderFromURL(wpath.c_str(), nullptr, &reader)) || !reader) {
        return false;
    }

    bool ok = false;
    IMFMediaType* nativeType = nullptr;
    if (SUCCEEDED(reader->GetNativeMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, &nativeType)) && nativeType) {
        UINT32 sr = 0;
        UINT32 bps = 0;
        if (SUCCEEDED(nativeType->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &sr)) && sr > 0) {
            outSampleRate = static_cast<int>(sr);
            ok = true;
        }
        if (SUCCEEDED(nativeType->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bps)) && bps > 0) {
            outBitDepth = static_cast<int>(bps);
        }
        nativeType->Release();
    }

    PROPVARIANT var;
    PropVariantInit(&var);
    if (SUCCEEDED(reader->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE),
                                                   MF_PD_DURATION, &var))) {
        if (var.vt == VT_UI8) {
            outDurationMs = static_cast<std::int64_t>(var.uhVal.QuadPart / 10000ULL);
            ok = true;
        } else if (var.vt == VT_I8) {
            outDurationMs = static_cast<std::int64_t>(var.hVal.QuadPart / 10000LL);
            ok = true;
        }
    }
    PropVariantClear(&var);
    reader->Release();
    return ok;
#else
    (void)filePath;
    (void)outDurationMs;
    (void)outSampleRate;
    (void)outBitDepth;
    return false;
#endif
}

} // namespace audio
