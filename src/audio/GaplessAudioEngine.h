#pragma once

#include "audio/BiquadEq.h"
#include "audio/IAudioTrackSource.h"
#include "audio/SpscRingBuffer.h"
#include "core/Types.h"

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVector>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>

struct ma_context;
struct ma_device;

namespace audio {

struct AudioDeviceInfo {
    QString id;        // Stable WASAPI endpoint ID (empty = system default)
    QString name;      // Display name
    bool isDefault = false;
};

struct AudioOutputConfig {
    QString primaryDeviceId;     // Empty = system default playback device
    bool exclusiveMode = false;  // Single-route WASAPI Exclusive mode
    bool dualOutputEnabled = false;
    QString secondaryDeviceId;   // Must differ from primary when dual output is active
    double secondaryVolume = 0.85;
    bool secondaryMuted = false;
    int secondaryDelayMs = 20;   // 0 .. 250 ms sync compensation
};

// Pull-model gapless audio engine backed by miniaudio (WASAPI on Windows).
// V1.0 upgrades:
//  - Pluggable IAudioTrackSource abstraction (FileTrackSource with CUE windowing + In-process FFmpeg + cdda://)
//  - Strict separation of temporary buffer underrun vs true track EOF (zero false skips on optical/network seek)
//  - Real-time safe WASAPI callback (preload/armPreload strictly runs off the audio thread)
//  - Safe stopAndClearQueue() & sourceHardwareLost() notifications on drive eject/disconnect
class GaplessAudioEngine : public QObject {
    Q_OBJECT

public:
    using TrackSourceFactory = std::function<std::unique_ptr<IAudioTrackSource>(const core::TrackInfo&, bool startImmediately)>;

    explicit GaplessAudioEngine(QObject* parent = nullptr);
    ~GaplessAudioEngine() override;

    bool initialize();
    void shutdown();

    // Register optional custom source factory (e.g. cdda:// optical CD playback)
    void setCustomSourceFactory(TrackSourceFactory factory);

    // Device enumeration & multi-route output switching
    QVector<AudioDeviceInfo> enumeratePlaybackDevices();
    bool applyOutputConfig(const AudioOutputConfig& cfg);
    AudioOutputConfig outputConfig() const { return m_outputConfig; }
    bool isExclusiveActive() const { return m_exclusiveActive; }
    bool isDualOutputActive() const { return m_dualActive.load(std::memory_order_acquire); }
    QString activePrimaryDeviceName() const { return m_activePrimaryName; }
    QString activeSecondaryDeviceName() const { return m_activeSecondaryName; }
    QString outputStatusMessage() const { return m_outputStatusMessage; }

    // Load a full album queue, start at trackIndex, optionally seeking and auto-playing.
    bool loadAlbumQueue(const QVector<core::TrackInfo>& tracks,
                        int startIndex = 0,
                        std::int64_t startPositionMs = 0,
                        bool autoPlay = true);

    // Immediately silence output, drop queue, and destroy active/preloaded track sources.
    void stopAndClearQueue();

    void play();
    void pause();
    void togglePlayPause();
    bool seekMs(std::int64_t positionMs);
    bool playTrackAt(int index);
    bool nextTrack();
    bool previousTrack();

    // Primary output volume & mute
    void setVolume(double volume); // 0.0 .. 1.0
    double volume() const { return static_cast<double>(m_volume.load(std::memory_order_relaxed)); }
    void setMuted(bool muted);
    bool isMuted() const { return m_muted.load(std::memory_order_relaxed); }
    void toggleMute();

    // Secondary output independent volume, mute & sync delay
    void setSecondaryVolume(double volume);
    double secondaryVolume() const { return static_cast<double>(m_secondaryVolume.load(std::memory_order_relaxed)); }
    void setSecondaryMuted(bool muted);
    bool isSecondaryMuted() const { return m_secondaryMuted.load(std::memory_order_relaxed); }
    void setSecondaryDelayMs(int delayMs);
    int secondaryDelayMs() const { return m_secondaryDelayMs.load(std::memory_order_relaxed); }

    // Independent per-route Biquad EQ (channel A = primary, channel B = secondary)
    void applyEqState(const EqState& state);
    void applySecondaryEqState(const EqState& state);

    bool isPlaying() const { return m_isPlaying.load(std::memory_order_acquire); }
    int currentTrackIndex() const { return m_currentIndex.load(std::memory_order_acquire); }
    bool canGoPrevious() const;
    bool canGoNext() const;

    std::int64_t positionMs() const;
    // Lock-free interpolated position in milliseconds (safe max 40 ms extrapolation) for 60 fps lyrics.
    std::int64_t interpolatedPositionMs() const;
    std::int64_t durationMs() const;
    const QVector<core::TrackInfo>& queue() const { return m_queue; }

    static constexpr std::uint32_t kOutputSampleRate = 48000;
    static constexpr std::uint32_t kOutputChannels = 2;

signals:
    void playbackStateChanged(bool playing);
    void currentTrackChanged(int trackIndex);
    void positionChanged(qint64 positionMs, qint64 durationMs);
    void albumFinished();
    void outputRouteChanged();
    void sourceHardwareLost();

private:
    enum class FadeState : int {
        Silent = 0,
        FadingIn = 1,
        Running = 2,
        FadingOutToPause = 3
    };

    struct ClockAnchor {
        std::atomic<std::uint64_t> seq{0};
        std::uint64_t framePos{0};
        std::int64_t steadyTimeNs{0};
        bool playing{false};
    };

    struct CachedEndpoint;

    static void primaryAudioCallback(ma_device* device, void* output, const void* input, std::uint32_t frameCount);
    static void secondaryAudioCallback(ma_device* device, void* output, const void* input, std::uint32_t frameCount);
    void renderPrimaryAudio(float* output, std::uint32_t frameCount);
    void renderSecondaryAudio(float* output, std::uint32_t frameCount);

    void applyDeclickEnvelope(float* frames, std::uint32_t frameCount, std::uint32_t channels, FadeState state);
    void applyVolumeGain(float* frames, std::uint32_t frameCount, std::uint32_t channels,
                         float targetGain, float& smoothedGain);
    void publishClockAnchor(std::uint64_t framePos, bool playing) noexcept;

    bool ensureContextInitialized();
    void teardownDevices();
    bool openConfiguredDevices(const AudioOutputConfig& cfg);
    void refreshEndpointCacheLocked();

    std::unique_ptr<IAudioTrackSource> openTrackSource(const core::TrackInfo& track, bool startImmediately) const;
    void preloadNextSourceLocked();
    void onPollTimer();

    static constexpr float kDeclickDurationSec = 0.015f;
    static constexpr float kDeclickStepPerFrame = 1.0f / (kOutputSampleRate * kDeclickDurationSec);
    static constexpr float kGainSmoothCoeff = 0.0045f;
    static constexpr std::int64_t kMaxClockExtrapolationMs = 40;
    static constexpr std::uint64_t kLazyPrerollThresholdFrames = kOutputSampleRate * 6ULL; // 6 seconds

    std::unique_ptr<ma_context> m_context;
    bool m_contextInitialized = false;
    std::unique_ptr<ma_device> m_primaryDevice;
    bool m_primaryInitialized = false;
    std::unique_ptr<ma_device> m_secondaryDevice;
    bool m_secondaryInitialized = false;

    QVector<CachedEndpoint> m_cachedEndpoints;
    AudioOutputConfig m_outputConfig;
    bool m_exclusiveActive = false;
    std::atomic<bool> m_dualActive{false};
    QString m_activePrimaryName;
    QString m_activeSecondaryName;
    QString m_outputStatusMessage;

    TrackSourceFactory m_customSourceFactory;

    mutable std::mutex m_mutex;
    QVector<core::TrackInfo> m_queue;
    std::unique_ptr<IAudioTrackSource> m_currentSource;
    std::unique_ptr<IAudioTrackSource> m_nextSource;
    std::unique_ptr<IAudioTrackSource> m_retiredSource;
    bool m_nextPreloadArmed = false;

    std::atomic<int> m_currentIndex{-1};
    std::atomic<int> m_queueSize{0};
    std::atomic<bool> m_isPlaying{false};
    std::atomic<FadeState> m_fadeState{FadeState::Silent};
    std::atomic<float> m_volume{0.85f};
    std::atomic<bool> m_muted{false};
    std::atomic<float> m_secondaryVolume{0.85f};
    std::atomic<bool> m_secondaryMuted{false};
    std::atomic<int> m_secondaryDelayMs{20};
    std::atomic<std::uint64_t> m_currentFramePos{0};
    std::atomic<std::uint64_t> m_currentTotalFrames{0};
    std::atomic<bool> m_pendingTrackAdvance{false};
    std::atomic<bool> m_pendingAlbumFinished{false};
    std::atomic<bool> m_pendingHardwareLost{false};

    // Audio-thread-only DSP state
    float m_declickGain = 0.0f;
    float m_primarySmoothedGain = 0.614f;
    float m_secondarySmoothedGain = 0.614f;
    bool m_secondaryPrimed = false;

    BiquadEq m_eqPrimary{static_cast<double>(kOutputSampleRate)};
    BiquadEq m_eqSecondary{static_cast<double>(kOutputSampleRate)};
    SpscStereoRingBuffer<32768> m_secondaryRing;

    ClockAnchor m_clockAnchor;
    mutable std::atomic<std::int64_t> m_lastMonotonicMs{0};

    QTimer m_pollTimer;
};

} // namespace audio
