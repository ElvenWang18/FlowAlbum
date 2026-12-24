#pragma once

#include "audio/BiquadEq.h"
#include "core/Types.h"

#include <QObject>
#include <QTimer>
#include <QVector>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>

struct ma_device;
struct ma_decoder;

namespace audio {

// Pull-model gapless audio engine backed by miniaudio (WASAPI on Windows).
// Pre-opens the next album track so track transitions occur inside the same
// audio callback buffer with 0 ms silence gap.
// V0.2 adds:
//  - Lock-free SeqLock clock anchor for jitter-free 60 fps word-level lyrics
//  - ~15 ms de-click micro-fades strictly for manual pause/resume/seek
//  - Per-sample smoothed perceptual cubic volume + mute
class GaplessAudioEngine : public QObject {
    Q_OBJECT

public:
    explicit GaplessAudioEngine(QObject* parent = nullptr);
    ~GaplessAudioEngine() override;

    bool initialize();
    void shutdown();

    // Load a full album queue, start at trackIndex, optionally seeking and auto-playing.
    bool loadAlbumQueue(const QVector<core::TrackInfo>& tracks,
                        int startIndex = 0,
                        std::int64_t startPositionMs = 0,
                        bool autoPlay = true);

    void play();
    void pause();
    void togglePlayPause();
    bool seekMs(std::int64_t positionMs);
    bool playTrackAt(int index);
    bool nextTrack();
    bool previousTrack();

    void setVolume(double volume); // 0.0 .. 1.0
    double volume() const { return static_cast<double>(m_volume.load(std::memory_order_relaxed)); }

    void setMuted(bool muted);
    bool isMuted() const { return m_muted.load(std::memory_order_relaxed); }
    void toggleMute();

    void applyEqState(const EqState& state);

    bool isPlaying() const { return m_isPlaying.load(std::memory_order_acquire); }
    int currentTrackIndex() const { return m_currentIndex.load(std::memory_order_acquire); }
    bool canGoPrevious() const;
    bool canGoNext() const;

    std::int64_t positionMs() const;
    // Lock-free interpolated position in milliseconds (safe max 40 ms extrapolation) for 60 fps lyrics.
    std::int64_t interpolatedPositionMs() const;
    std::int64_t durationMs() const;
    const QVector<core::TrackInfo>& queue() const { return m_queue; }

signals:
    void playbackStateChanged(bool playing);
    void currentTrackChanged(int trackIndex);
    void positionChanged(qint64 positionMs, qint64 durationMs);
    void albumFinished();

private:
    enum class FadeState : int {
        Silent = 0,
        FadingIn = 1,
        Running = 2,
        FadingOutToPause = 3
    };

    struct ClockAnchor {
        std::atomic<std::uint64_t> seq{0}; // Even = consistent snapshot, Odd = write in progress
        std::uint64_t framePos{0};
        std::int64_t steadyTimeNs{0};
        bool playing{false};
    };

    struct DecoderHandle {
        std::unique_ptr<ma_decoder> decoder;
        std::uint64_t totalFrames = 0;
        std::uint64_t framesPlayed = 0;
        ~DecoderHandle();
    };

    static void audioDataCallback(ma_device* device, void* output, const void* input, std::uint32_t frameCount);
    void renderAudio(float* output, std::uint32_t frameCount);
    void processDsp(float* frames, std::uint32_t frameCount, std::uint32_t channels, FadeState state);
    void publishClockAnchor(std::uint64_t framePos, bool playing) noexcept;

    std::unique_ptr<DecoderHandle> openDecoder(const QString& filePath) const;
    void preloadNextDecoderLocked();
    void onPollTimer();

    static constexpr std::uint32_t kOutputSampleRate = 48000;
    static constexpr std::uint32_t kOutputChannels = 2;
    static constexpr float kDeclickDurationSec = 0.015f; // ~15 ms de-click ramp (720 frames @ 48 kHz)
    static constexpr float kDeclickStepPerFrame = 1.0f / (kOutputSampleRate * kDeclickDurationSec);
    static constexpr float kGainSmoothCoeff = 0.0045f;   // ~4.6 ms exponential smoothing against zipper noise
    static constexpr std::int64_t kMaxClockExtrapolationMs = 40;

    std::unique_ptr<ma_device> m_device;
    bool m_deviceInitialized = false;

    mutable std::mutex m_mutex;
    QVector<core::TrackInfo> m_queue;
    std::unique_ptr<DecoderHandle> m_currentDecoder;
    std::unique_ptr<DecoderHandle> m_nextDecoder;
    std::unique_ptr<DecoderHandle> m_retiredDecoder;

    std::atomic<int> m_currentIndex{-1};
    std::atomic<int> m_queueSize{0};
    std::atomic<bool> m_isPlaying{false};
    std::atomic<FadeState> m_fadeState{FadeState::Silent};
    std::atomic<float> m_volume{0.85f};
    std::atomic<bool> m_muted{false};
    std::atomic<std::uint64_t> m_currentFramePos{0};
    std::atomic<std::uint64_t> m_currentTotalFrames{0};
    std::atomic<bool> m_pendingTrackAdvance{false};
    std::atomic<bool> m_pendingAlbumFinished{false};

    // Audio-thread-only DSP state (touched exclusively inside audio callback or while stopped)
    float m_declickGain = 0.0f;
    float m_smoothedGain = 0.614f; // 0.85^3
    BiquadEq m_eq{static_cast<double>(kOutputSampleRate)};

    ClockAnchor m_clockAnchor;
    mutable std::atomic<std::int64_t> m_lastMonotonicMs{0};

    QTimer m_pollTimer;
};

} // namespace audio
