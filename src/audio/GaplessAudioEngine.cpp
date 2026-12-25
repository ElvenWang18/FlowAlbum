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

struct GaplessAudioEngine::CachedEndpoint {
    QString id;
    QString name;
    bool isDefault = false;
    ma_device_id rawId{};
};

namespace {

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
    const FadeState prevFade = m_fadeState.load(std::memory_order_acquire);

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
        m_fadeState.store(prevFade == FadeState::Silent ? FadeState::Silent : FadeState::Silent,
                          std::memory_order_release);
    }

    emit outputRouteChanged();
    return ok;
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
    if (!m_primaryInitialized && !initialize()) {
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
        m_secondaryRing.reset();
        m_secondaryPrimed = false;
        const std::int64_t initialMs = static_cast<std::int64_t>(
            (m_currentDecoder->framesPlayed * 1000ULL) / kOutputSampleRate
        );
        m_lastMonotonicMs.store(initialMs, std::memory_order_relaxed);
        publishClockAnchor(m_currentDecoder->framesPlayed, autoPlay);
        preloadNextDecoderLocked();
    }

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
            if (m_nextDecoder && m_nextDecoder->decoder) {
                m_retiredDecoder = std::move(m_currentDecoder);
                m_currentDecoder = std::move(m_nextDecoder);
                m_currentIndex.fetch_add(1, std::memory_order_acq_rel);
                m_currentFramePos.store(0, std::memory_order_release);
                m_currentTotalFrames.store(m_currentDecoder->totalFrames, std::memory_order_release);
                m_lastMonotonicMs.store(0, std::memory_order_relaxed);
                m_pendingTrackAdvance.store(true, std::memory_order_release);
            } else {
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

    // Prime buffer to target waterline before starting output to prevent stutter
    if (!m_secondaryPrimed) {
        if (avail < targetWaterline) {
            std::memset(output, 0, totalSamples * sizeof(float));
            return;
        }
        m_secondaryPrimed = true;
    }

    // Gentle hardware clock-drift protection: if secondary lags >60ms behind target, trim surplus frames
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

    // Independent Secondary Route B Biquad EQ + Secondary volume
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
    if (m_pendingTrackAdvance.exchange(false, std::memory_order_acq_rel)) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_retiredDecoder.reset();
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
