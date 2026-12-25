#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#include "miniaudio.h"

#include "GaplessAudioEngine.h"
#include "PcmResampler44to48.h"
#include "UniversalTrackSource.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <vector>

namespace audio {

// =============================================================================
// PcmResampler44to48 (hosted in this TU to avoid duplicate MINIAUDIO_IMPLEMENTATION)
// =============================================================================
struct PcmResampler44to48::Impl {
    ma_resampler resampler{};
    bool initialized = false;
    std::vector<float> scratchIn;
};

PcmResampler44to48::PcmResampler44to48()
    : m_impl(std::make_unique<Impl>()) {}

PcmResampler44to48::~PcmResampler44to48() {
    if (m_impl && m_impl->initialized) {
        ma_resampler_uninit(&m_impl->resampler, nullptr);
        m_impl->initialized = false;
    }
}

bool PcmResampler44to48::initialize() {
    if (!m_impl) {
        m_impl = std::make_unique<Impl>();
    }
    if (m_impl->initialized) {
        ma_resampler_uninit(&m_impl->resampler, nullptr);
        m_impl->initialized = false;
    }
    ma_resampler_config cfg = ma_resampler_config_init(
        ma_format_f32,
        2,
        44100,
        48000,
        ma_resample_algorithm_linear
    );
    cfg.linear.lpfOrder = 4;
    if (ma_resampler_init(&cfg, nullptr, &m_impl->resampler) != MA_SUCCESS) {
        return false;
    }
    m_impl->initialized = true;
    return true;
}

void PcmResampler44to48::reset() {
    if (m_impl && m_impl->initialized) {
        ma_resampler_reset(&m_impl->resampler);
    }
}

std::uint64_t PcmResampler44to48::processS16ToF32(const std::int16_t* inS16,
                                                  std::uint64_t inFrames,
                                                  float* outF32,
                                                  std::uint64_t outCapacityFrames,
                                                  std::uint64_t* inFramesConsumed) {
    if (!m_impl || !m_impl->initialized || !inS16 || !outF32 || inFrames == 0 || outCapacityFrames == 0) {
        if (inFramesConsumed) *inFramesConsumed = 0;
        return 0;
    }

    const std::size_t sampleCount = static_cast<std::size_t>(inFrames) * 2;
    if (m_impl->scratchIn.size() < sampleCount) {
        m_impl->scratchIn.resize(sampleCount);
    }
    constexpr float kInv32768 = 1.0f / 32768.0f;
    for (std::size_t i = 0; i < sampleCount; ++i) {
        m_impl->scratchIn[i] = static_cast<float>(inS16[i]) * kInv32768;
    }

    ma_uint64 framesIn = inFrames;
    ma_uint64 framesOut = outCapacityFrames;
    if (ma_resampler_process_pcm_frames(&m_impl->resampler,
                                        m_impl->scratchIn.data(),
                                        &framesIn,
                                        outF32,
                                        &framesOut) != MA_SUCCESS) {
        if (inFramesConsumed) *inFramesConsumed = 0;
        return 0;
    }
    if (inFramesConsumed) {
        *inFramesConsumed = framesIn;
    }
    return framesOut;
}

// =============================================================================
// Built-in local file track source (backed by ma_decoder)
// =============================================================================
namespace {

class FileTrackSource final : public IAudioTrackSource {
public:
    FileTrackSource() = default;
    ~FileTrackSource() override {
        if (m_initialized) {
            ma_decoder_uninit(&m_decoder);
            m_initialized = false;
        }
    }

    bool open(const QString& filePath,
              std::uint32_t sampleRate,
              std::uint32_t channels,
              std::int64_t cueStartMs = 0,
              std::int64_t cueEndMs = 0) {
        const QString realPath = core::realAudioFilePath(filePath);
        ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, channels, sampleRate);
        const std::wstring widePath = realPath.toStdWString();
        if (ma_decoder_init_file_w(widePath.c_str(), &cfg, &m_decoder) != MA_SUCCESS) {
            return false;
        }
        m_initialized = true;

        ma_uint64 fileLen = 0;
        if (ma_decoder_get_length_in_pcm_frames(&m_decoder, &fileLen) != MA_SUCCESS) {
            fileLen = 0;
        }

        const std::int64_t clampedStartMs = std::max<std::int64_t>(0, cueStartMs);
        m_startFrame = static_cast<std::uint64_t>(
            (clampedStartMs * static_cast<std::int64_t>(sampleRate)) / 1000LL
        );
        if (fileLen > 0 && m_startFrame > fileLen) {
            m_startFrame = fileLen;
        }

        if (cueEndMs > clampedStartMs) {
            m_endFrame = static_cast<std::uint64_t>(
                (cueEndMs * static_cast<std::int64_t>(sampleRate)) / 1000LL
            );
            if (fileLen > 0 && m_endFrame > fileLen) {
                m_endFrame = fileLen;
            }
            m_hasExplicitEnd = true;
        } else {
            m_endFrame = fileLen;
            m_hasExplicitEnd = false;
        }

        if (m_startFrame > 0) {
            if (ma_decoder_seek_to_pcm_frame(&m_decoder, m_startFrame) != MA_SUCCESS) {
                ma_decoder_uninit(&m_decoder);
                m_initialized = false;
                return false;
            }
        }

        m_totalFrames = (m_endFrame > m_startFrame) ? (m_endFrame - m_startFrame) : 0ULL;
        m_framesPlayed = 0;
        return true;
    }

    std::uint64_t totalFrames() const noexcept override { return m_totalFrames; }
    std::uint64_t framesPlayed() const noexcept override { return m_framesPlayed; }

    std::uint32_t readFrames(float* outInterleaved,
                             std::uint32_t frameCount,
                             bool& isEof,
                             bool& isUnderrun) noexcept override {
        isEof = false;
        isUnderrun = false;
        if (!m_initialized) {
            isEof = true;
            return 0;
        }

        std::uint32_t toRead = frameCount;
        if (m_hasExplicitEnd) {
            const std::uint64_t absPos = m_startFrame + m_framesPlayed;
            if (absPos >= m_endFrame) {
                isEof = true;
                return 0;
            }
            const std::uint64_t remWindow = m_endFrame - absPos;
            toRead = static_cast<std::uint32_t>(std::min<std::uint64_t>(frameCount, remWindow));
        }

        ma_uint64 framesRead = 0;
        ma_decoder_read_pcm_frames(&m_decoder, outInterleaved, toRead, &framesRead);
        m_framesPlayed += framesRead;

        if (framesRead < toRead || (m_hasExplicitEnd && (m_startFrame + m_framesPlayed) >= m_endFrame)) {
            isEof = true;
        }
        return static_cast<std::uint32_t>(framesRead);
    }

    bool seekToFrame(std::uint64_t frameIndex) override {
        if (!m_initialized) {
            return false;
        }
        const std::uint64_t clamped = m_totalFrames > 0 ? std::min(frameIndex, m_totalFrames) : frameIndex;
        if (ma_decoder_seek_to_pcm_frame(&m_decoder, m_startFrame + clamped) != MA_SUCCESS) {
            return false;
        }
        m_framesPlayed = clamped;
        return true;
    }

private:
    ma_decoder m_decoder{};
    bool m_initialized = false;
    bool m_hasExplicitEnd = false;
    std::uint64_t m_startFrame = 0;
    std::uint64_t m_endFrame = 0;
    std::uint64_t m_totalFrames = 0;
    std::uint64_t m_framesPlayed = 0;
};

std::int64_t steadyNowNs() noexcept {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

QString extractEndpointId(const ma_device_info& info, const QString& fallbackName) {
#ifdef _WIN32
    if (info.id.wasapi[0] != L'\0') {
        return QString::fromWCharArray(info.id.wasapi);
    }
#endif
    return fallbackName;
}

} // namespace

// =============================================================================
// GaplessAudioEngine
// =============================================================================
struct GaplessAudioEngine::CachedEndpoint {
    QString id;
    QString name;
    bool isDefault = false;
    ma_device_id rawId{};
};

GaplessAudioEngine::GaplessAudioEngine(QObject* parent)
    : QObject(parent) {
    m_pollTimer.setInterval(50);
    connect(&m_pollTimer, &QTimer::timeout, this, &GaplessAudioEngine::onPollTimer);
}

GaplessAudioEngine::~GaplessAudioEngine() {
    shutdown();
}

void GaplessAudioEngine::setCustomSourceFactory(TrackSourceFactory factory) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_customSourceFactory = std::move(factory);
}

void GaplessAudioEngine::publishClockAnchor(std::uint64_t framePos, bool playing) noexcept {
    const std::uint64_t seq = m_clockAnchor.seq.load(std::memory_order_relaxed);
    m_clockAnchor.seq.store(seq + 1, std::memory_order_release);
    m_clockAnchor.framePos = framePos;
    m_clockAnchor.steadyTimeNs = steadyNowNs();
    m_clockAnchor.playing = playing;
    m_clockAnchor.seq.store(seq + 2, std::memory_order_release);
}

bool GaplessAudioEngine::ensureContextInitialized() {
    if (m_contextInitialized && m_context) {
        return true;
    }
    m_context = std::make_unique<ma_context>();
    if (ma_context_init(nullptr, 0, nullptr, m_context.get()) != MA_SUCCESS) {
        m_context.reset();
        return false;
    }
    m_contextInitialized = true;
    return true;
}

void GaplessAudioEngine::refreshEndpointCacheLocked() {
    m_cachedEndpoints.clear();
    if (!ensureContextInitialized()) {
        return;
    }

    ma_device_info* pPlaybackInfos = nullptr;
    ma_uint32 playbackCount = 0;
    if (ma_context_get_devices(m_context.get(), &pPlaybackInfos, &playbackCount, nullptr, nullptr) != MA_SUCCESS) {
        return;
    }

    m_cachedEndpoints.reserve(static_cast<int>(playbackCount));
    for (ma_uint32 i = 0; i < playbackCount; ++i) {
        CachedEndpoint ep;
        ep.name = QString::fromUtf8(pPlaybackInfos[i].name);
        ep.id = extractEndpointId(pPlaybackInfos[i], ep.name);
        ep.isDefault = (pPlaybackInfos[i].isDefault != 0);
        ep.rawId = pPlaybackInfos[i].id;
        m_cachedEndpoints.push_back(std::move(ep));
    }
}

QVector<AudioDeviceInfo> GaplessAudioEngine::enumeratePlaybackDevices() {
    refreshEndpointCacheLocked();
    QVector<AudioDeviceInfo> result;
    result.reserve(m_cachedEndpoints.size());
    for (const auto& ep : m_cachedEndpoints) {
        result.push_back(AudioDeviceInfo{ep.id, ep.name, ep.isDefault});
    }
    return result;
}

void GaplessAudioEngine::teardownDevices() {
    m_dualActive.store(false, std::memory_order_release);
    if (m_secondaryInitialized && m_secondaryDevice) {
        ma_device_uninit(m_secondaryDevice.get());
        m_secondaryInitialized = false;
    }
    m_secondaryDevice.reset();

    if (m_primaryInitialized && m_primaryDevice) {
        ma_device_uninit(m_primaryDevice.get());
        m_primaryInitialized = false;
    }
    m_primaryDevice.reset();
    m_exclusiveActive = false;
    m_secondaryRing.reset();
    m_secondaryPrimed = false;
}

bool GaplessAudioEngine::openConfiguredDevices(const AudioOutputConfig& cfg) {
    if (!ensureContextInitialized()) {
        return false;
    }
    refreshEndpointCacheLocked();
    teardownDevices();

    auto findEndpoint = [this](const QString& targetId) -> const CachedEndpoint* {
        if (targetId.isEmpty()) {
            for (const auto& ep : m_cachedEndpoints) {
                if (ep.isDefault) return &ep;
            }
            return m_cachedEndpoints.isEmpty() ? nullptr : &m_cachedEndpoints.first();
        }
        for (const auto& ep : m_cachedEndpoints) {
            if (ep.id == targetId) return &ep;
        }
        return nullptr;
    };

    const CachedEndpoint* primaryEp = findEndpoint(cfg.primaryDeviceId);
    QString statusNote;
    if (!cfg.primaryDeviceId.isEmpty() && !primaryEp) {
        primaryEp = findEndpoint({});
        statusNote = QStringLiteral("原主输出设备已断开，已自动切换至系统默认设备");
    }

    const bool wantExclusive = cfg.exclusiveMode && !cfg.dualOutputEnabled;
    if (cfg.exclusiveMode && cfg.dualOutputEnabled) {
        statusNote = QStringLiteral("双人同时输出已使用共享同步路由");
    }

    auto initPrimary = [&](ma_share_mode mode) -> bool {
        m_primaryDevice = std::make_unique<ma_device>();
        ma_device_config devCfg = ma_device_config_init(ma_device_type_playback);
        devCfg.playback.format = ma_format_f32;
        devCfg.playback.channels = kOutputChannels;
        devCfg.playback.shareMode = mode;
        if (primaryEp && !cfg.primaryDeviceId.isEmpty()) {
            devCfg.playback.pDeviceID = &primaryEp->rawId;
        }
        devCfg.sampleRate = kOutputSampleRate;
        devCfg.dataCallback = &GaplessAudioEngine::primaryAudioCallback;
        devCfg.pUserData = this;

        if (ma_device_init(m_context.get(), &devCfg, m_primaryDevice.get()) != MA_SUCCESS) {
            m_primaryDevice.reset();
            return false;
        }
        m_primaryInitialized = true;
        return true;
    };

    if (wantExclusive) {
        if (initPrimary(ma_share_mode_exclusive)) {
            m_exclusiveActive = true;
            if (statusNote.isEmpty()) {
                statusNote = QStringLiteral("WASAPI 独占直通已启用");
            }
        } else if (initPrimary(ma_share_mode_shared)) {
            m_exclusiveActive = false;
            statusNote = QStringLiteral("该设备暂不支持独占或正被占用，已回退共享模式");
        } else {
            m_outputStatusMessage = QStringLiteral("音频输出设备初始化失败");
            return false;
        }
    } else {
        if (!initPrimary(ma_share_mode_shared)) {
            m_outputStatusMessage = QStringLiteral("音频输出设备初始化失败");
            return false;
        }
        m_exclusiveActive = false;
    }

    m_activePrimaryName = primaryEp ? primaryEp->name : QStringLiteral("系统默认输出");
    m_activeSecondaryName.clear();
    m_secondaryVolume.store(static_cast<float>(std::clamp(cfg.secondaryVolume, 0.0, 1.0)), std::memory_order_relaxed);
    m_secondaryMuted.store(cfg.secondaryMuted, std::memory_order_relaxed);
    m_secondaryDelayMs.store(std::clamp(cfg.secondaryDelayMs, 0, 250), std::memory_order_relaxed);

    // Optional Secondary Output (Dual simultaneous listening with independent EQ B)
    if (cfg.dualOutputEnabled) {
        const CachedEndpoint* secEp = cfg.secondaryDeviceId.isEmpty() ? nullptr : findEndpoint(cfg.secondaryDeviceId);
        const bool sameAsPrimary = (secEp && primaryEp && secEp->id == primaryEp->id);
        if (!secEp) {
            statusNote = QStringLiteral("请选择第二台独立音频设备以开启双人同时输出");
        } else if (sameAsPrimary) {
            statusNote = QStringLiteral("副输出设备不能与主输出相同，请选择另一台独立设备");
        } else {
            m_secondaryDevice = std::make_unique<ma_device>();
            ma_device_config secCfg = ma_device_config_init(ma_device_type_playback);
            secCfg.playback.format = ma_format_f32;
            secCfg.playback.channels = kOutputChannels;
            secCfg.playback.shareMode = ma_share_mode_shared;
            secCfg.playback.pDeviceID = &secEp->rawId;
            secCfg.sampleRate = kOutputSampleRate;
            secCfg.dataCallback = &GaplessAudioEngine::secondaryAudioCallback;
            secCfg.pUserData = this;

            if (ma_device_init(m_context.get(), &secCfg, m_secondaryDevice.get()) == MA_SUCCESS) {
                m_secondaryInitialized = true;
                m_secondaryRing.reset();
                m_secondaryPrimed = false;
                m_activeSecondaryName = secEp->name;
                m_dualActive.store(true, std::memory_order_release);
                if (statusNote.isEmpty()) {
                    statusNote = QStringLiteral("双人同时输出已就绪（A/B 独立 EQ）");
                }
            } else {
                m_secondaryDevice.reset();
                statusNote = QStringLiteral("副输出设备打开失败，当前仅保留主输出");
            }
        }
    }

    m_outputConfig = cfg;
    m_outputStatusMessage = statusNote;
    return true;
}

bool GaplessAudioEngine::initialize() {
    if (m_primaryInitialized) {
        return true;
    }
    if (!openConfiguredDevices(m_outputConfig)) {
        return false;
    }
    m_pollTimer.start();
    emit outputRouteChanged();
    return true;
}

bool GaplessAudioEngine::applyOutputConfig(const AudioOutputConfig& cfg) {
    const bool wasPlaying = m_isPlaying.load(std::memory_order_acquire);

    // Silence callbacks cleanly before tearing down WASAPI endpoints
    m_fadeState.store(FadeState::Silent, std::memory_order_release);
    m_declickGain = 0.0f;

    const bool ok = openConfiguredDevices(cfg);
    if (ok && !m_pollTimer.isActive()) {
        m_pollTimer.start();
    }

    if (ok && wasPlaying && m_currentIndex.load(std::memory_order_acquire) >= 0) {
        if (m_primaryDevice && !ma_device_is_started(m_primaryDevice.get())) {
            ma_device_start(m_primaryDevice.get());
        }
        if (m_dualActive.load(std::memory_order_acquire) && m_secondaryDevice &&
            !ma_device_is_started(m_secondaryDevice.get())) {
            ma_device_start(m_secondaryDevice.get());
        }
        m_isPlaying.store(true, std::memory_order_release);
        m_fadeState.store(FadeState::FadingIn, std::memory_order_release);
    } else if (!wasPlaying) {
        m_fadeState.store(FadeState::Silent, std::memory_order_release);
    }

    emit outputRouteChanged();
    return ok;
}

void GaplessAudioEngine::stopAndClearQueue() {
    const bool wasPlaying = m_isPlaying.exchange(false, std::memory_order_acq_rel);
    m_fadeState.store(FadeState::Silent, std::memory_order_release);
    m_declickGain = 0.0f;

    std::unique_ptr<IAudioTrackSource> oldCur;
    std::unique_ptr<IAudioTrackSource> oldNext;
    std::unique_ptr<IAudioTrackSource> oldRet;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        oldCur = std::move(m_currentSource);
        oldNext = std::move(m_nextSource);
        oldRet = std::move(m_retiredSource);
        m_nextPreloadArmed = false;
        m_queue.clear();
        m_queueSize.store(0, std::memory_order_release);
        m_currentIndex.store(-1, std::memory_order_release);
        m_currentFramePos.store(0, std::memory_order_release);
        m_currentTotalFrames.store(0, std::memory_order_release);
        m_pendingTrackAdvance.store(false, std::memory_order_release);
        m_pendingAlbumFinished.store(false, std::memory_order_release);
        m_pendingHardwareLost.store(false, std::memory_order_release);
        m_secondaryRing.reset();
        m_secondaryPrimed = false;
        m_lastMonotonicMs.store(0, std::memory_order_relaxed);
        publishClockAnchor(0, false);
    }
    // Destroy sources outside m_mutex so any reader thread teardown never blocks audio callback lock
    oldCur.reset();
    oldNext.reset();
    oldRet.reset();

    if (wasPlaying) {
        emit playbackStateChanged(false);
    }
    emit positionChanged(0, 0);
}

void GaplessAudioEngine::shutdown() {
    m_pollTimer.stop();
    m_isPlaying.store(false, std::memory_order_release);
    m_fadeState.store(FadeState::Silent, std::memory_order_release);

    teardownDevices();

    if (m_contextInitialized && m_context) {
        ma_context_uninit(m_context.get());
        m_contextInitialized = false;
    }
    m_context.reset();

    std::unique_ptr<IAudioTrackSource> oldCur;
    std::unique_ptr<IAudioTrackSource> oldNext;
    std::unique_ptr<IAudioTrackSource> oldRet;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        oldCur = std::move(m_currentSource);
        oldNext = std::move(m_nextSource);
        oldRet = std::move(m_retiredSource);
        m_nextPreloadArmed = false;
        m_queue.clear();
        m_queueSize.store(0, std::memory_order_release);
        m_currentIndex.store(-1, std::memory_order_release);
        m_lastMonotonicMs.store(0, std::memory_order_relaxed);
        publishClockAnchor(0, false);
    }
    oldCur.reset();
    oldNext.reset();
    oldRet.reset();
}

std::unique_ptr<IAudioTrackSource> GaplessAudioEngine::openTrackSource(const core::TrackInfo& track,
                                                                       bool startImmediately) const {
    if (track.filePath.startsWith(QStringLiteral("cdda://"), Qt::CaseInsensitive) && m_customSourceFactory) {
        auto custom = m_customSourceFactory(track, startImmediately);
        if (custom) {
            return custom;
        }
    }

    const QString realPath = core::realAudioFilePath(track.filePath);

    auto fileSource = std::make_unique<FileTrackSource>();
    if (fileSource->open(realPath, kOutputSampleRate, kOutputChannels, track.cueStartMs, track.cueEndMs)) {
        return fileSource;
    }

    // Fallback to universal decoder chain (In-Process FFmpeg -> Windows Media Foundation -> FFmpeg pipe)
    // supporting ALAC/AAC (.m4a), WMA, OGG, Opus, APE, WavPack, AIFF, DSD (.dsf/.dff), MKA, WEBM, etc.
    return openUniversalTrackSource(realPath,
                                    kOutputSampleRate,
                                    kOutputChannels,
                                    track.durationMs,
                                    startImmediately,
                                    track.cueStartMs,
                                    track.cueEndMs);
}

void GaplessAudioEngine::preloadNextSourceLocked() {
    m_nextSource.reset();
    m_nextPreloadArmed = false;
    const int nextIdx = m_currentIndex.load(std::memory_order_relaxed) + 1;
    if (nextIdx >= 0 && nextIdx < m_queue.size()) {
        // Lazy pre-roll: startImmediately = false so optical drives don't fight the current track's laser head.
        // If current track is already within the lazy pre-roll window (< 6s remaining), arm immediately off-callback.
        m_nextSource = openTrackSource(m_queue[nextIdx], false);
        const std::uint64_t curPos = m_currentFramePos.load(std::memory_order_relaxed);
        const std::uint64_t curTotal = m_currentTotalFrames.load(std::memory_order_relaxed);
        if (m_nextSource && curTotal > 0 && (curPos + kLazyPrerollThresholdFrames >= curTotal)) {
            m_nextPreloadArmed = true;
            m_nextSource->armPreload();
        }
    }
}

bool GaplessAudioEngine::loadAlbumQueue(const QVector<core::TrackInfo>& tracks,
                                        int startIndex,
                                        std::int64_t startPositionMs,
                                        bool autoPlay) {
    if (!m_primaryInitialized && !initialize()) {
        return false;
    }
    if (tracks.isEmpty()) {
        return false;
    }

    startIndex = std::clamp(startIndex, 0, static_cast<int>(tracks.size()) - 1);

    // Pause current source destruction cleanly before opening new optical track so drive scheduler isn't busy
    std::unique_ptr<IAudioTrackSource> prevCur;
    std::unique_ptr<IAudioTrackSource> prevNext;
    std::unique_ptr<IAudioTrackSource> prevRet;
    if (tracks[startIndex].filePath.startsWith(QStringLiteral("cdda://"), Qt::CaseInsensitive)) {
        m_fadeState.store(FadeState::Silent, std::memory_order_release);
        std::lock_guard<std::mutex> lock(m_mutex);
        prevCur = std::move(m_currentSource);
        prevNext = std::move(m_nextSource);
        prevRet = std::move(m_retiredSource);
    }
    prevCur.reset();
    prevNext.reset();
    prevRet.reset();

    auto firstSource = openTrackSource(tracks[startIndex], true);
    if (!firstSource) {
        return false;
    }

    if (startPositionMs > 0) {
        const std::uint64_t targetFrame =
            (static_cast<std::uint64_t>(startPositionMs) * kOutputSampleRate) / 1000ULL;
        const std::uint64_t total = firstSource->totalFrames();
        const std::uint64_t clamped = total > 0 ? std::min(targetFrame, total) : targetFrame;
        firstSource->seekToFrame(clamped);
    }

    std::unique_ptr<IAudioTrackSource> droppedCur;
    std::unique_ptr<IAudioTrackSource> droppedNext;
    std::unique_ptr<IAudioTrackSource> droppedRet;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_queue = tracks;
        m_queueSize.store(static_cast<int>(tracks.size()), std::memory_order_release);
        droppedRet = std::move(m_retiredSource);
        droppedCur = std::move(m_currentSource);
        droppedNext = std::move(m_nextSource);

        m_currentSource = std::move(firstSource);
        m_currentIndex.store(startIndex, std::memory_order_release);
        m_currentFramePos.store(m_currentSource->framesPlayed(), std::memory_order_release);
        m_currentTotalFrames.store(m_currentSource->totalFrames(), std::memory_order_release);
        m_pendingTrackAdvance.store(false, std::memory_order_release);
        m_pendingAlbumFinished.store(false, std::memory_order_release);
        m_pendingHardwareLost.store(false, std::memory_order_release);
        m_declickGain = 0.0f;
        m_secondaryRing.reset();
        m_secondaryPrimed = false;
        const std::int64_t initialMs = static_cast<std::int64_t>(
            (m_currentSource->framesPlayed() * 1000ULL) / kOutputSampleRate
        );
        m_lastMonotonicMs.store(initialMs, std::memory_order_relaxed);
        publishClockAnchor(m_currentSource->framesPlayed(), autoPlay);
        preloadNextSourceLocked();
    }
    droppedCur.reset();
    droppedNext.reset();
    droppedRet.reset();

    emit currentTrackChanged(startIndex);
    emit positionChanged(positionMs(), durationMs());

    if (autoPlay) {
        play();
    } else {
        pause();
    }
    return true;
}

void GaplessAudioEngine::play() {
    if (!m_primaryInitialized || m_currentIndex.load(std::memory_order_acquire) < 0) {
        return;
    }
    if (m_primaryDevice && !ma_device_is_started(m_primaryDevice.get())) {
        if (ma_device_start(m_primaryDevice.get()) != MA_SUCCESS) {
            return;
        }
    }
    if (m_dualActive.load(std::memory_order_acquire) && m_secondaryDevice &&
        !ma_device_is_started(m_secondaryDevice.get())) {
        ma_device_start(m_secondaryDevice.get());
    }
    m_fadeState.store(FadeState::FadingIn, std::memory_order_release);
    const bool prev = m_isPlaying.exchange(true, std::memory_order_acq_rel);
    publishClockAnchor(m_currentFramePos.load(std::memory_order_relaxed), true);
    if (!prev) {
        emit playbackStateChanged(true);
    }
}

void GaplessAudioEngine::pause() {
    const bool prev = m_isPlaying.exchange(false, std::memory_order_acq_rel);
    const FadeState cur = m_fadeState.load(std::memory_order_acquire);
    if (cur == FadeState::Running || cur == FadeState::FadingIn) {
        m_fadeState.store(FadeState::FadingOutToPause, std::memory_order_release);
    } else {
        m_fadeState.store(FadeState::Silent, std::memory_order_release);
    }
    publishClockAnchor(m_currentFramePos.load(std::memory_order_relaxed), false);
    if (prev) {
        emit playbackStateChanged(false);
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
    if (!m_currentSource) {
        return false;
    }

    const std::uint64_t targetFrame =
        (static_cast<std::uint64_t>(positionMs) * kOutputSampleRate) / 1000ULL;
    const std::uint64_t total = m_currentSource->totalFrames();
    const std::uint64_t clamped = total > 0 ? std::min(targetFrame, total) : targetFrame;

    if (!m_currentSource->seekToFrame(clamped)) {
        return false;
    }

    m_currentFramePos.store(clamped, std::memory_order_release);
    m_secondaryRing.reset();
    m_secondaryPrimed = false;
    const std::int64_t newPosMs = static_cast<std::int64_t>((clamped * 1000ULL) / kOutputSampleRate);
    m_lastMonotonicMs.store(newPosMs, std::memory_order_relaxed);

    const bool playing = m_isPlaying.load(std::memory_order_acquire);
    if (playing) {
        m_declickGain = 0.0f;
        m_fadeState.store(FadeState::FadingIn, std::memory_order_release);
    }
    publishClockAnchor(clamped, playing);
    emit positionChanged(newPosMs, durationMs());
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

void GaplessAudioEngine::setSecondaryVolume(double volume) {
    const float clamped = static_cast<float>(std::clamp(volume, 0.0, 1.0));
    m_secondaryVolume.store(clamped, std::memory_order_relaxed);
    m_outputConfig.secondaryVolume = static_cast<double>(clamped);
}

void GaplessAudioEngine::setSecondaryMuted(bool muted) {
    m_secondaryMuted.store(muted, std::memory_order_relaxed);
    m_outputConfig.secondaryMuted = muted;
}

void GaplessAudioEngine::setSecondaryDelayMs(int delayMs) {
    const int clamped = std::clamp(delayMs, 0, 250);
    m_secondaryDelayMs.store(clamped, std::memory_order_relaxed);
    m_outputConfig.secondaryDelayMs = clamped;
}

void GaplessAudioEngine::applyEqState(const EqState& state) {
    m_eqPrimary.applyState(state);
}

void GaplessAudioEngine::applySecondaryEqState(const EqState& state) {
    m_eqSecondary.applyState(state);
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

    for (int attempt = 0; attempt < 8; ++attempt) {
        const std::uint64_t seq1 = m_clockAnchor.seq.load(std::memory_order_acquire);
        if (seq1 & 1ULL) {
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

void GaplessAudioEngine::primaryAudioCallback(ma_device* device, void* output, const void*, std::uint32_t frameCount) {
    auto* engine = static_cast<GaplessAudioEngine*>(device->pUserData);
    auto* outFloats = static_cast<float*>(output);
    if (!engine) {
        std::memset(outFloats, 0, frameCount * kOutputChannels * sizeof(float));
        return;
    }
    engine->renderPrimaryAudio(outFloats, frameCount);
}

void GaplessAudioEngine::secondaryAudioCallback(ma_device* device, void* output, const void*, std::uint32_t frameCount) {
    auto* engine = static_cast<GaplessAudioEngine*>(device->pUserData);
    auto* outFloats = static_cast<float*>(output);
    if (!engine) {
        std::memset(outFloats, 0, frameCount * kOutputChannels * sizeof(float));
        return;
    }
    engine->renderSecondaryAudio(outFloats, frameCount);
}

void GaplessAudioEngine::renderPrimaryAudio(float* output, std::uint32_t frameCount) {
    const std::size_t totalSamples = static_cast<std::size_t>(frameCount) * kOutputChannels;
    const FadeState state = m_fadeState.load(std::memory_order_acquire);
    if (state == FadeState::Silent) {
        std::memset(output, 0, totalSamples * sizeof(float));
        return;
    }

    std::unique_lock<std::mutex> lock(m_mutex, std::try_to_lock);
    if (!lock.owns_lock() || !m_currentSource) {
        std::memset(output, 0, totalSamples * sizeof(float));
        return;
    }

    std::uint32_t framesWritten = 0;
    bool hardwareFailed = false;
    while (framesWritten < frameCount) {
        const std::uint32_t remaining = frameCount - framesWritten;
        float* writePtr = output + static_cast<std::size_t>(framesWritten) * kOutputChannels;

        bool isEof = false;
        bool isUnderrun = false;
        const std::uint32_t framesRead = m_currentSource->readFrames(writePtr, remaining, isEof, isUnderrun);
        framesWritten += framesRead;
        m_currentFramePos.store(m_currentSource->framesPlayed(), std::memory_order_release);

        if (m_currentSource->hasHardwareError()) {
            hardwareFailed = true;
            const std::uint32_t padFrames = frameCount - framesWritten;
            if (padFrames > 0) {
                std::memset(output + static_cast<std::size_t>(framesWritten) * kOutputChannels,
                            0,
                            static_cast<std::size_t>(padFrames) * kOutputChannels * sizeof(float));
            }
            m_isPlaying.store(false, std::memory_order_release);
            m_fadeState.store(FadeState::Silent, std::memory_order_release);
            m_declickGain = 0.0f;
            m_pendingHardwareLost.store(true, std::memory_order_release);
            break;
        }

        if (framesRead < remaining) {
            if (isUnderrun && !isEof) {
                // Temporary starvation (e.g. optical drive seek / spin-up): pad silence, NEVER skip track!
                const std::uint32_t padFrames = frameCount - framesWritten;
                if (padFrames > 0) {
                    std::memset(output + static_cast<std::size_t>(framesWritten) * kOutputChannels,
                                0,
                                static_cast<std::size_t>(padFrames) * kOutputChannels * sizeof(float));
                }
                break;
            }

            if (isEof) {
                if (m_nextSource) {
                    m_retiredSource = std::move(m_currentSource);
                    m_currentSource = std::move(m_nextSource);
                    m_nextPreloadArmed = false;
                    // NOTE: Never call armPreload() inside the real-time WASAPI callback thread!
                    // Preload is armed strictly in onPollTimer() / preloadNextSourceLocked() / openTrackSource().
                    m_currentIndex.fetch_add(1, std::memory_order_acq_rel);
                    m_currentFramePos.store(0, std::memory_order_release);
                    m_currentTotalFrames.store(m_currentSource->totalFrames(), std::memory_order_release);
                    m_lastMonotonicMs.store(0, std::memory_order_relaxed);
                    m_pendingTrackAdvance.store(true, std::memory_order_release);
                } else {
                    const std::uint32_t padFrames = frameCount - framesWritten;
                    if (padFrames > 0) {
                        std::memset(output + static_cast<std::size_t>(framesWritten) * kOutputChannels,
                                    0,
                                    static_cast<std::size_t>(padFrames) * kOutputChannels * sizeof(float));
                    }
                    m_isPlaying.store(false, std::memory_order_release);
                    m_fadeState.store(FadeState::Silent, std::memory_order_release);
                    m_declickGain = 0.0f;
                    m_pendingAlbumFinished.store(true, std::memory_order_release);
                    break;
                }
            } else {
                // Zero-read without EOF or underrun safeguard
                const std::uint32_t padFrames = frameCount - framesWritten;
                if (padFrames > 0) {
                    std::memset(output + static_cast<std::size_t>(framesWritten) * kOutputChannels,
                                0,
                                static_cast<std::size_t>(padFrames) * kOutputChannels * sizeof(float));
                }
                break;
            }
        }
    }

    if (hardwareFailed) {
        publishClockAnchor(m_currentFramePos.load(std::memory_order_relaxed), false);
        return;
    }

    // 1. Apply shared de-click envelope (keeps pause/resume/seek click-free for BOTH routes)
    applyDeclickEnvelope(output, frameCount, kOutputChannels, state);

    // 2. Tap raw pre-EQ PCM into the wait-free ring buffer for Secondary Route B
    if (m_dualActive.load(std::memory_order_acquire)) {
        m_secondaryRing.writeFrames(output, frameCount);
    }

    // 3. Process Primary Route A independent Biquad EQ + Primary volume
    m_eqPrimary.process(output, frameCount, kOutputChannels);
    const bool muted = m_muted.load(std::memory_order_relaxed);
    const float vol = m_volume.load(std::memory_order_relaxed);
    applyVolumeGain(output, frameCount, kOutputChannels, muted ? 0.0f : (vol * vol * vol), m_primarySmoothedGain);

    const bool stillPlaying = m_isPlaying.load(std::memory_order_relaxed);
    publishClockAnchor(m_currentFramePos.load(std::memory_order_relaxed), stillPlaying);
}

void GaplessAudioEngine::renderSecondaryAudio(float* output, std::uint32_t frameCount) {
    const std::size_t totalSamples = static_cast<std::size_t>(frameCount) * kOutputChannels;
    if (!m_dualActive.load(std::memory_order_acquire) ||
        m_fadeState.load(std::memory_order_acquire) == FadeState::Silent) {
        std::memset(output, 0, totalSamples * sizeof(float));
        m_secondaryPrimed = false;
        return;
    }

    const int delayMs = m_secondaryDelayMs.load(std::memory_order_relaxed);
    const std::uint32_t targetWaterline = static_cast<std::uint32_t>((30 + delayMs) * (kOutputSampleRate / 1000));
    const std::uint32_t avail = m_secondaryRing.availableToRead();

    if (!m_secondaryPrimed) {
        if (avail < targetWaterline) {
            std::memset(output, 0, totalSamples * sizeof(float));
            return;
        }
        m_secondaryPrimed = true;
    }

    const std::uint32_t maxDriftFrames = 2880; // 60 ms @ 48 kHz
    if (avail > targetWaterline + maxDriftFrames) {
        m_secondaryRing.skipFrames(avail - targetWaterline);
    }

    const std::uint32_t readCount = m_secondaryRing.readFrames(output, frameCount);
    if (readCount < frameCount) {
        std::memset(output + static_cast<std::size_t>(readCount) * kOutputChannels,
                    0,
                    static_cast<std::size_t>(frameCount - readCount) * kOutputChannels * sizeof(float));
        m_secondaryPrimed = false;
    }

    m_eqSecondary.process(output, frameCount, kOutputChannels);
    const bool muted = m_secondaryMuted.load(std::memory_order_relaxed);
    const float vol = m_secondaryVolume.load(std::memory_order_relaxed);
    applyVolumeGain(output, frameCount, kOutputChannels, muted ? 0.0f : (vol * vol * vol), m_secondarySmoothedGain);
}

void GaplessAudioEngine::applyDeclickEnvelope(float* frames,
                                              std::uint32_t frameCount,
                                              std::uint32_t channels,
                                              FadeState state) {
    float declick = m_declickGain;
    for (std::uint32_t f = 0; f < frameCount; ++f) {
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

        if (declick < 0.9999f) {
            const std::size_t base = static_cast<std::size_t>(f) * channels;
            for (std::uint32_t ch = 0; ch < channels; ++ch) {
                frames[base + ch] *= declick;
            }
        }
    }
    m_declickGain = declick;
}

void GaplessAudioEngine::applyVolumeGain(float* frames,
                                         std::uint32_t frameCount,
                                         std::uint32_t channels,
                                         float targetGain,
                                         float& smoothedGain) {
    float smoothed = smoothedGain;
    for (std::uint32_t f = 0; f < frameCount; ++f) {
        smoothed += (targetGain - smoothed) * kGainSmoothCoeff;
        const std::size_t base = static_cast<std::size_t>(f) * channels;
        for (std::uint32_t ch = 0; ch < channels; ++ch) {
            frames[base + ch] *= smoothed;
        }
    }
    smoothedGain = smoothed;
}

void GaplessAudioEngine::onPollTimer() {
    if (m_pendingHardwareLost.exchange(false, std::memory_order_acq_rel)) {
        stopAndClearQueue();
        emit sourceHardwareLost();
        return;
    }

    if (m_pendingTrackAdvance.exchange(false, std::memory_order_acq_rel)) {
        std::unique_ptr<IAudioTrackSource> retired;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            retired = std::move(m_retiredSource);
            // Safely ensure the newly promoted current source is armed on the control thread
            // (handles edge cases like seeking directly to the tail before lazy pre-roll ran).
            if (m_currentSource) {
                m_currentSource->armPreload();
            }
            preloadNextSourceLocked();
        }
        retired.reset();
        emit currentTrackChanged(m_currentIndex.load(std::memory_order_acquire));
    }

    // Lazy Pre-roll: when current track approaches its final ~6 seconds, arm the next track source
    if (m_isPlaying.load(std::memory_order_acquire)) {
        const std::uint64_t pos = m_currentFramePos.load(std::memory_order_acquire);
        const std::uint64_t total = m_currentTotalFrames.load(std::memory_order_acquire);
        if (total > 0 && (pos + kLazyPrerollThresholdFrames >= total)) {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_nextSource && !m_nextPreloadArmed) {
                m_nextPreloadArmed = true;
                m_nextSource->armPreload();
            }
        }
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
