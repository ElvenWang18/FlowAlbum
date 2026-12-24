#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#include "miniaudio.h"

#include "GaplessAudioEngine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace audio {
namespace {

std::int64_t steadyNowNs() noexcept {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

} // namespace

GaplessAudioEngine::DecoderHandle::~DecoderHandle() {
    if (decoder) {
        ma_decoder_uninit(decoder.get());
    }
}

GaplessAudioEngine::GaplessAudioEngine(QObject* parent)
    : QObject(parent) {
    m_pollTimer.setInterval(50);
    connect(&m_pollTimer, &QTimer::timeout, this, &GaplessAudioEngine::onPollTimer);
}

GaplessAudioEngine::~GaplessAudioEngine() {
    shutdown();
}

void GaplessAudioEngine::publishClockAnchor(std::uint64_t framePos, bool playing) noexcept {
    const std::uint64_t seq = m_clockAnchor.seq.load(std::memory_order_relaxed);
    m_clockAnchor.seq.store(seq + 1, std::memory_order_release); // odd: writer active
    m_clockAnchor.framePos = framePos;
    m_clockAnchor.steadyTimeNs = steadyNowNs();
    m_clockAnchor.playing = playing;
    m_clockAnchor.seq.store(seq + 2, std::memory_order_release); // even: stable snapshot
}

bool GaplessAudioEngine::initialize() {
    if (m_deviceInitialized) {
        return true;
    }

    m_device = std::make_unique<ma_device>();
    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = kOutputChannels;
    config.sampleRate = kOutputSampleRate;
    config.dataCallback = &GaplessAudioEngine::audioDataCallback;
    config.pUserData = this;

    if (ma_device_init(nullptr, &config, m_device.get()) != MA_SUCCESS) {
        m_device.reset();
        return false;
    }

    m_deviceInitialized = true;
    m_pollTimer.start();
    return true;
}

void GaplessAudioEngine::shutdown() {
    m_pollTimer.stop();
    m_isPlaying.store(false, std::memory_order_release);
    m_fadeState.store(FadeState::Silent, std::memory_order_release);

    if (m_deviceInitialized && m_device) {
        ma_device_uninit(m_device.get());
        m_deviceInitialized = false;
    }
    m_device.reset();

    std::lock_guard<std::mutex> lock(m_mutex);
    m_currentDecoder.reset();
    m_nextDecoder.reset();
    m_retiredDecoder.reset();
    m_queue.clear();
    m_queueSize.store(0, std::memory_order_release);
    m_currentIndex.store(-1, std::memory_order_release);
    m_lastMonotonicMs.store(0, std::memory_order_relaxed);
    publishClockAnchor(0, false);
}

std::unique_ptr<GaplessAudioEngine::DecoderHandle> GaplessAudioEngine::openDecoder(const QString& filePath) const {
    auto handle = std::make_unique<DecoderHandle>();
    handle->decoder = std::make_unique<ma_decoder>();

    ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, kOutputChannels, kOutputSampleRate);
    const std::wstring widePath = filePath.toStdWString();
    if (ma_decoder_init_file_w(widePath.c_str(), &cfg, handle->decoder.get()) != MA_SUCCESS) {
        handle->decoder.reset();
        return nullptr;
    }

    ma_uint64 lengthFrames = 0;
    if (ma_decoder_get_length_in_pcm_frames(handle->decoder.get(), &lengthFrames) == MA_SUCCESS) {
        handle->totalFrames = lengthFrames;
    }
    return handle;
}

void GaplessAudioEngine::preloadNextDecoderLocked() {
    m_nextDecoder.reset();
    const int nextIdx = m_currentIndex.load(std::memory_order_relaxed) + 1;
    if (nextIdx >= 0 && nextIdx < m_queue.size()) {
        m_nextDecoder = openDecoder(m_queue[nextIdx].filePath);
    }
}

bool GaplessAudioEngine::loadAlbumQueue(const QVector<core::TrackInfo>& tracks,
                                        int startIndex,
                                        std::int64_t startPositionMs,
                                        bool autoPlay) {
    if (!m_deviceInitialized && !initialize()) {
        return false;
    }
    if (tracks.isEmpty()) {
        return false;
    }

    startIndex = std::clamp(startIndex, 0, static_cast<int>(tracks.size()) - 1);
    auto firstDecoder = openDecoder(tracks[startIndex].filePath);
    if (!firstDecoder) {
        return false;
    }

    if (startPositionMs > 0) {
        const std::uint64_t targetFrame =
            (static_cast<std::uint64_t>(startPositionMs) * kOutputSampleRate) / 1000ULL;
        const std::uint64_t clamped = firstDecoder->totalFrames > 0
                                          ? std::min(targetFrame, firstDecoder->totalFrames)
                                          : targetFrame;
        if (ma_decoder_seek_to_pcm_frame(firstDecoder->decoder.get(), clamped) == MA_SUCCESS) {
            firstDecoder->framesPlayed = clamped;
        }
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_queue = tracks;
        m_queueSize.store(static_cast<int>(tracks.size()), std::memory_order_release);
        m_retiredDecoder.reset();
        m_currentDecoder = std::move(firstDecoder);
        m_currentIndex.store(startIndex, std::memory_order_release);
        m_currentFramePos.store(m_currentDecoder->framesPlayed, std::memory_order_release);
        m_currentTotalFrames.store(m_currentDecoder->totalFrames, std::memory_order_release);
        m_pendingTrackAdvance.store(false, std::memory_order_release);
        m_pendingAlbumFinished.store(false, std::memory_order_release);
        m_declickGain = 0.0f;
        const std::int64_t initialMs = static_cast<std::int64_t>(
            (m_currentDecoder->framesPlayed * 1000ULL) / kOutputSampleRate);
        m_lastMonotonicMs.store(initialMs, std::memory_order_relaxed);
        publishClockAnchor(m_currentDecoder->framesPlayed, autoPlay);
        preloadNextDecoderLocked();
    }

    emit currentTrackChanged(startIndex);
    emit positionChanged(positionMs(), durationMs());

    if (autoPlay) {
        play();
    } else {
        m_fadeState.store(FadeState::Silent, std::memory_order_release);
        pause();
    }
    return true;
}

void GaplessAudioEngine::play() {
    if (!m_deviceInitialized || m_currentIndex.load(std::memory_order_acquire) < 0) {
        return;
    }
    if (!ma_device_is_started(m_device.get())) {
        if (ma_device_start(m_device.get()) != MA_SUCCESS) {
            return;
        }
    }
    m_fadeState.store(FadeState::FadingIn, std::memory_order_release);
    publishClockAnchor(m_currentFramePos.load(std::memory_order_acquire), true);
    const bool prev = m_isPlaying.exchange(true, std::memory_order_acq_rel);
    if (!prev) {
        emit playbackStateChanged(true);
    }
}

void GaplessAudioEngine::pause() {
    const bool prev = m_isPlaying.exchange(false, std::memory_order_acq_rel);
    if (prev) {
        // Trigger a gentle ~15 ms de-click fade-out in the audio callback.
        m_fadeState.store(FadeState::FadingOutToPause, std::memory_order_release);
        publishClockAnchor(m_currentFramePos.load(std::memory_order_acquire), false);
        emit playbackStateChanged(false);
    } else {
        m_fadeState.store(FadeState::Silent, std::memory_order_release);
    }
}

void GaplessAudioEngine::togglePlayPause() {
    if (m_isPlaying.load(std::memory_order_acquire)) {
        pause();
    } else {
        play();
    }
}

bool GaplessAudioEngine::seekMs(std::int64_t positionMs) {
    if (positionMs < 0) {
        positionMs = 0;
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_currentDecoder || !m_currentDecoder->decoder) {
        return false;
    }

    const std::uint64_t targetFrame =
        (static_cast<std::uint64_t>(positionMs) * kOutputSampleRate) / 1000ULL;
    const std::uint64_t clamped = m_currentDecoder->totalFrames > 0
                                      ? std::min(targetFrame, m_currentDecoder->totalFrames)
                                      : targetFrame;

    if (ma_decoder_seek_to_pcm_frame(m_currentDecoder->decoder.get(), clamped) != MA_SUCCESS) {
        return false;
    }

    m_currentDecoder->framesPlayed = clamped;
    m_currentFramePos.store(clamped, std::memory_order_release);

    // Apply ~15 ms micro fade-in after discontinuity seek to eliminate waveform clicks
    m_declickGain = 0.0f;
    const bool playing = m_isPlaying.load(std::memory_order_acquire);
    m_fadeState.store(playing ? FadeState::FadingIn : FadeState::Silent, std::memory_order_release);

    const std::int64_t newMs = static_cast<std::int64_t>((clamped * 1000ULL) / kOutputSampleRate);
    m_lastMonotonicMs.store(newMs, std::memory_order_relaxed);
    publishClockAnchor(clamped, playing);

    emit positionChanged(newMs, durationMs());
    return true;
}

bool GaplessAudioEngine::playTrackAt(int index) {
    QVector<core::TrackInfo> copyQueue;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (index < 0 || index >= m_queue.size()) {
            return false;
        }
        copyQueue = m_queue;
    }
    return loadAlbumQueue(copyQueue, index, 0, true);
}

bool GaplessAudioEngine::nextTrack() {
    const int nextIdx = m_currentIndex.load(std::memory_order_acquire) + 1;
    return playTrackAt(nextIdx);
}

bool GaplessAudioEngine::previousTrack() {
    // If more than 3 seconds into a track, restart it; otherwise go to previous track.
    if (positionMs() > 3000) {
        return seekMs(0);
    }
    const int prevIdx = m_currentIndex.load(std::memory_order_acquire) - 1;
    if (prevIdx >= 0) {
        return playTrackAt(prevIdx);
    }
    return seekMs(0);
}

void GaplessAudioEngine::setVolume(double volume) {
    const float clamped = static_cast<float>(std::clamp(volume, 0.0, 1.0));
    m_volume.store(clamped, std::memory_order_relaxed);
}

void GaplessAudioEngine::setMuted(bool muted) {
    m_muted.store(muted, std::memory_order_relaxed);
}

void GaplessAudioEngine::toggleMute() {
    const bool current = m_muted.load(std::memory_order_relaxed);
    m_muted.store(!current, std::memory_order_relaxed);
}

void GaplessAudioEngine::applyEqState(const EqState& state) {
    m_eq.applyState(state);
}

bool GaplessAudioEngine::canGoPrevious() const {
    return m_currentIndex.load(std::memory_order_acquire) > 0;
}

bool GaplessAudioEngine::canGoNext() const {
    const int idx = m_currentIndex.load(std::memory_order_acquire);
    const int sz = m_queueSize.load(std::memory_order_acquire);
    return idx >= 0 && (idx + 1) < sz;
}

std::int64_t GaplessAudioEngine::positionMs() const {
    return static_cast<std::int64_t>((m_currentFramePos.load(std::memory_order_acquire) * 1000ULL) / kOutputSampleRate);
}

std::int64_t GaplessAudioEngine::interpolatedPositionMs() const {
    std::uint64_t framePos = 0;
    std::int64_t anchorNs = 0;
    bool playing = false;

    // Lock-free SeqLock read loop (zero blocking on audio thread)
    for (int attempt = 0; attempt < 8; ++attempt) {
        const std::uint64_t seq1 = m_clockAnchor.seq.load(std::memory_order_acquire);
        if ((seq1 & 1ULL) != 0) {
            continue;
        }
        framePos = m_clockAnchor.framePos;
        anchorNs = m_clockAnchor.steadyTimeNs;
        playing = m_clockAnchor.playing;
        std::atomic_thread_fence(std::memory_order_acquire);
        const std::uint64_t seq2 = m_clockAnchor.seq.load(std::memory_order_relaxed);
        if (seq1 == seq2) {
            break;
        }
    }

    const std::int64_t baseMs = static_cast<std::int64_t>((framePos * 1000ULL) / kOutputSampleRate);
    std::int64_t estMs = baseMs;
    if (playing && anchorNs > 0) {
        const std::int64_t elapsedMs = (steadyNowNs() - anchorNs) / 1'000'000LL;
        estMs += std::clamp<std::int64_t>(elapsedMs, 0, kMaxClockExtrapolationMs);
    }

    const std::uint64_t totalFrames = m_currentTotalFrames.load(std::memory_order_acquire);
    if (totalFrames > 0) {
        const std::int64_t maxMs = static_cast<std::int64_t>((totalFrames * 1000ULL) / kOutputSampleRate);
        estMs = std::min(estMs, maxMs);
    }

    // Keep monotonic within the same track so minor timer jitter never steps backwards
    if (playing) {
        const std::int64_t prev = m_lastMonotonicMs.load(std::memory_order_relaxed);
        if (estMs < prev && (prev - estMs) < 120) {
            estMs = prev;
        } else {
            m_lastMonotonicMs.store(estMs, std::memory_order_relaxed);
        }
    }
    return std::max<std::int64_t>(0, estMs);
}

std::int64_t GaplessAudioEngine::durationMs() const {
    const std::uint64_t total = m_currentTotalFrames.load(std::memory_order_acquire);
    if (total > 0) {
        return static_cast<std::int64_t>((total * 1000ULL) / kOutputSampleRate);
    }
    const int idx = m_currentIndex.load(std::memory_order_acquire);
    std::lock_guard<std::mutex> lock(m_mutex);
    if (idx >= 0 && idx < m_queue.size()) {
        return m_queue[idx].durationMs;
    }
    return 0;
}

void GaplessAudioEngine::audioDataCallback(ma_device* device, void* output, const void*, std::uint32_t frameCount) {
    auto* engine = static_cast<GaplessAudioEngine*>(device->pUserData);
    auto* outFloats = static_cast<float*>(output);
    if (!engine) {
        std::memset(outFloats, 0, frameCount * kOutputChannels * sizeof(float));
        return;
    }
    engine->renderAudio(outFloats, frameCount);
}

void GaplessAudioEngine::renderAudio(float* output, std::uint32_t frameCount) {
    const std::size_t totalSamples = static_cast<std::size_t>(frameCount) * kOutputChannels;
    const FadeState state = m_fadeState.load(std::memory_order_acquire);
    if (state == FadeState::Silent) {
        std::memset(output, 0, totalSamples * sizeof(float));
        return;
    }

    // Non-blocking try_lock keeps the real-time WASAPI thread glitch-free during seek/load.
    std::unique_lock<std::mutex> lock(m_mutex, std::try_to_lock);
    if (!lock.owns_lock() || !m_currentDecoder || !m_currentDecoder->decoder) {
        std::memset(output, 0, totalSamples * sizeof(float));
        return;
    }

    std::uint32_t framesWritten = 0;
    while (framesWritten < frameCount) {
        const std::uint32_t remaining = frameCount - framesWritten;
        ma_uint64 framesRead = 0;
        float* writePtr = output + static_cast<std::size_t>(framesWritten) * kOutputChannels;

        ma_decoder_read_pcm_frames(m_currentDecoder->decoder.get(), writePtr, remaining, &framesRead);
        m_currentDecoder->framesPlayed += framesRead;
        framesWritten += static_cast<std::uint32_t>(framesRead);
        m_currentFramePos.store(m_currentDecoder->framesPlayed, std::memory_order_release);

        if (framesRead < remaining) {
            // Reached natural EOF of current track: hand off to preloaded next track with 0 ms gap
            // and ZERO fade interruption so live albums / concept albums stay bit-continuous.
            if (m_nextDecoder && m_nextDecoder->decoder) {
                m_retiredDecoder = std::move(m_currentDecoder);
                m_currentDecoder = std::move(m_nextDecoder);
                m_currentIndex.fetch_add(1, std::memory_order_acq_rel);
                m_currentFramePos.store(0, std::memory_order_release);
                m_currentTotalFrames.store(m_currentDecoder->totalFrames, std::memory_order_release);
                m_lastMonotonicMs.store(0, std::memory_order_relaxed);
                m_pendingTrackAdvance.store(true, std::memory_order_release);
            } else {
                // Album complete: zero-pad remainder of this buffer and notify UI thread.
                const std::uint32_t padFrames = frameCount - framesWritten;
                std::memset(output + static_cast<std::size_t>(framesWritten) * kOutputChannels,
                            0,
                            static_cast<std::size_t>(padFrames) * kOutputChannels * sizeof(float));
                m_isPlaying.store(false, std::memory_order_release);
                m_fadeState.store(FadeState::Silent, std::memory_order_release);
                m_declickGain = 0.0f;
                m_pendingAlbumFinished.store(true, std::memory_order_release);
                break;
            }
        }
    }

    processDsp(output, frameCount, kOutputChannels, state);

    const bool stillPlaying = m_isPlaying.load(std::memory_order_relaxed);
    publishClockAnchor(m_currentFramePos.load(std::memory_order_relaxed), stillPlaying);
}

void GaplessAudioEngine::processDsp(float* frames,
                                    std::uint32_t frameCount,
                                    std::uint32_t channels,
                                    FadeState state) {
    // 1. Lock-free RBJ Biquad 10-band GEQ / Parametric EQ cascade
    m_eq.process(frames, frameCount, channels);

    // 2. Per-sample smoothed perceptual cubic volume + de-click ramp
    const bool muted = m_muted.load(std::memory_order_relaxed);
    const float vol = m_volume.load(std::memory_order_relaxed);
    // Perceptual cubic taper (x^3) gives natural dB resolution across the entire slider range
    const float targetGain = muted ? 0.0f : (vol * vol * vol);

    float smoothed = m_smoothedGain;
    float declick = m_declickGain;

    for (std::uint32_t f = 0; f < frameCount; ++f) {
        // Exponential per-frame volume smoothing eliminates zipper noise on fast drags
        smoothed += (targetGain - smoothed) * kGainSmoothCoeff;

        if (state == FadeState::FadingIn) {
            declick += kDeclickStepPerFrame;
            if (declick >= 1.0f) {
                declick = 1.0f;
                FadeState expected = FadeState::FadingIn;
                m_fadeState.compare_exchange_strong(expected, FadeState::Running, std::memory_order_acq_rel);
                state = FadeState::Running;
            }
        } else if (state == FadeState::FadingOutToPause) {
            declick -= kDeclickStepPerFrame;
            if (declick <= 0.0f) {
                declick = 0.0f;
                FadeState expected = FadeState::FadingOutToPause;
                m_fadeState.compare_exchange_strong(expected, FadeState::Silent, std::memory_order_acq_rel);
                state = FadeState::Silent;
            }
        } else if (state == FadeState::Silent) {
            declick = 0.0f;
        } else {
            declick = 1.0f;
        }

        const float finalGain = smoothed * declick;
        const std::size_t base = static_cast<std::size_t>(f) * channels;
        for (std::uint32_t ch = 0; ch < channels; ++ch) {
            frames[base + ch] *= finalGain;
        }
    }

    m_smoothedGain = smoothed;
    m_declickGain = declick;
}

void GaplessAudioEngine::onPollTimer() {
    if (m_pendingTrackAdvance.exchange(false, std::memory_order_acq_rel)) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_retiredDecoder.reset(); // Safe to deallocate on non-audio thread
            preloadNextDecoderLocked();
        }
        emit currentTrackChanged(m_currentIndex.load(std::memory_order_acquire));
    }

    if (m_pendingAlbumFinished.exchange(false, std::memory_order_acq_rel)) {
        emit playbackStateChanged(false);
        emit albumFinished();
    }

    if (m_isPlaying.load(std::memory_order_acquire)) {
        emit positionChanged(positionMs(), durationMs());
    }
}

} // namespace audio
