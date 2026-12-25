#include "UniversalTrackSource.h"

#include "audio/SpscRingBuffer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#ifdef FLOWALBUM_HAS_FFMPEG
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libavutil/samplefmt.h>
#include <libswresample/swresample.h>
}
#endif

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
// used by MediaFoundationTrackSource fallback.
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
        if (m_hasPrev) {
            m_scratch.resize((inFrames + 1) * 2);
            m_scratch[0] = m_prevL;
            m_scratch[1] = m_prevR;
            std::memcpy(m_scratch.data() + 2, inInterleaved, inFrames * 2 * sizeof(float));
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

// =============================================================================
// TIER 0: In-Process FFmpeg Decoder (libavformat + libavcodec + libswresample)
// =============================================================================
#ifdef FLOWALBUM_HAS_FFMPEG

void resolveInputChannelLayout(const AVChannelLayout& src, AVChannelLayout& dst) {
    av_channel_layout_uninit(&dst);
    if (src.nb_channels > 0 && src.order != AV_CHANNEL_ORDER_UNSPEC) {
        av_channel_layout_copy(&dst, &src);
    } else {
        const int ch = (src.nb_channels > 0) ? src.nb_channels : 2;
        av_channel_layout_default(&dst, ch);
    }
}

std::int64_t computeFfmpegDurationMs(const AVFormatContext* fmtCtx, const AVStream* stream) {
    if (stream && stream->duration != AV_NOPTS_VALUE && stream->duration > 0 &&
        stream->time_base.den > 0) {
        return av_rescale_q(stream->duration, stream->time_base, AVRational{1, 1000});
    }
    if (fmtCtx && fmtCtx->duration != AV_NOPTS_VALUE && fmtCtx->duration > 0) {
        return fmtCtx->duration / 1000LL; // AV_TIME_BASE is 1,000,000
    }
    return 0;
}

class FfmpegInProcessTrackSource final : public IAudioTrackSource {
public:
    FfmpegInProcessTrackSource() = default;
    ~FfmpegInProcessTrackSource() override {
        stopWorker();
    }

    bool open(const QString& filePath,
              std::uint32_t targetSampleRate,
              std::uint32_t targetChannels,
              std::int64_t knownDurationMs,
              bool startImmediately,
              std::int64_t cueStartMs,
              std::int64_t cueEndMs) {
        if (targetChannels != 2 || filePath.isEmpty() || !QFileInfo::exists(filePath)) {
            return false;
        }

        // Quick probe to confirm FFmpeg can open and locate a decodable audio stream
        AVFormatContext* probeFmt = nullptr;
        const QByteArray utf8Path = filePath.toUtf8();
        if (avformat_open_input(&probeFmt, utf8Path.constData(), nullptr, nullptr) < 0 || !probeFmt) {
            return false;
        }
        if (avformat_find_stream_info(probeFmt, nullptr) < 0) {
            avformat_close_input(&probeFmt);
            return false;
        }

        const AVCodec* decoder = nullptr;
        const int streamIdx = av_find_best_stream(probeFmt, AVMEDIA_TYPE_AUDIO, -1, -1, &decoder, 0);
        if (streamIdx < 0) {
            avformat_close_input(&probeFmt);
            return false;
        }
        if (!decoder) {
            decoder = avcodec_find_decoder(probeFmt->streams[streamIdx]->codecpar->codec_id);
        }
        if (!decoder) {
            avformat_close_input(&probeFmt);
            return false;
        }

        const std::int64_t fileDurMs = computeFfmpegDurationMs(probeFmt, probeFmt->streams[streamIdx]);
        avformat_close_input(&probeFmt);

        m_filePath = filePath;
        m_targetSampleRate = targetSampleRate;
        m_cueStartMs = std::max<std::int64_t>(0, cueStartMs);
        m_cueEndMs = (cueEndMs > m_cueStartMs) ? cueEndMs : 0;

        m_cueStartFrame = static_cast<std::uint64_t>(
            (m_cueStartMs * static_cast<std::int64_t>(targetSampleRate)) / 1000LL
        );
        m_cueEndFrame = (m_cueEndMs > m_cueStartMs)
                            ? static_cast<std::uint64_t>(
                                  (m_cueEndMs * static_cast<std::int64_t>(targetSampleRate)) / 1000LL)
                            : 0ULL;

        std::int64_t effectiveDurMs = 0;
        if (m_cueEndMs > m_cueStartMs) {
            effectiveDurMs = m_cueEndMs - m_cueStartMs;
        } else if (fileDurMs > m_cueStartMs) {
            effectiveDurMs = fileDurMs - m_cueStartMs;
        } else if (knownDurationMs > 0) {
            effectiveDurMs = knownDurationMs;
        }

        if (effectiveDurMs > 0) {
            m_totalFrames = static_cast<std::uint64_t>(
                (effectiveDurMs * static_cast<std::int64_t>(targetSampleRate)) / 1000LL
            );
        } else {
            m_totalFrames = 0;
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
        const std::uint64_t clamped = (m_totalFrames > 0) ? std::min(frameIndex, m_totalFrames) : frameIndex;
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

    void startWorkerAtFrame(std::uint64_t relativeStartFrame) {
        stopWorker();
        m_stopFlag.store(false, std::memory_order_release);
        m_eofReached.store(false, std::memory_order_release);
        m_ring->reset();
        m_framesPlayed.store(relativeStartFrame, std::memory_order_release);
        m_workerStarted.store(true, std::memory_order_release);

        m_worker = std::thread([this, relativeStartFrame]() {
            struct DecoderResources {
                AVFormatContext* fmtCtx = nullptr;
                AVCodecContext* codecCtx = nullptr;
                SwrContext* swr = nullptr;
                AVPacket* pkt = nullptr;
                AVFrame* frame = nullptr;
                AVChannelLayout activeInLayout{};
                ~DecoderResources() {
                    av_channel_layout_uninit(&activeInLayout);
                    if (frame) av_frame_free(&frame);
                    if (pkt) av_packet_free(&pkt);
                    if (swr) swr_free(&swr);
                    if (codecCtx) avcodec_free_context(&codecCtx);
                    if (fmtCtx) avformat_close_input(&fmtCtx);
                }
            } res;

            const QByteArray utf8Path = m_filePath.toUtf8();
            if (avformat_open_input(&res.fmtCtx, utf8Path.constData(), nullptr, nullptr) < 0 || !res.fmtCtx) {
                m_eofReached.store(true, std::memory_order_release);
                return;
            }
            if (avformat_find_stream_info(res.fmtCtx, nullptr) < 0) {
                m_eofReached.store(true, std::memory_order_release);
                return;
            }

            const AVCodec* decoder = nullptr;
            const int streamIdx = av_find_best_stream(res.fmtCtx, AVMEDIA_TYPE_AUDIO, -1, -1, &decoder, 0);
            if (streamIdx < 0) {
                m_eofReached.store(true, std::memory_order_release);
                return;
            }
            AVStream* stream = res.fmtCtx->streams[streamIdx];
            if (!decoder) {
                decoder = avcodec_find_decoder(stream->codecpar->codec_id);
            }
            if (!decoder) {
                m_eofReached.store(true, std::memory_order_release);
                return;
            }

            res.codecCtx = avcodec_alloc_context3(decoder);
            if (!res.codecCtx ||
                avcodec_parameters_to_context(res.codecCtx, stream->codecpar) < 0) {
                m_eofReached.store(true, std::memory_order_release);
                return;
            }
            res.codecCtx->thread_count = 1;
            if (avcodec_open2(res.codecCtx, decoder, nullptr) < 0) {
                m_eofReached.store(true, std::memory_order_release);
                return;
            }

            res.pkt = av_packet_alloc();
            res.frame = av_frame_alloc();
            if (!res.pkt || !res.frame) {
                m_eofReached.store(true, std::memory_order_release);
                return;
            }

            int activeInRate = 0;
            AVSampleFormat activeInFmt = AV_SAMPLE_FMT_NONE;

            auto ensureResampler = [&](int inRate, AVSampleFormat inFmt, const AVChannelLayout& frameLayout) -> bool {
                AVChannelLayout candidateIn{};
                resolveInputChannelLayout(frameLayout, candidateIn);

                const bool same =
                    (res.swr != nullptr) &&
                    (inRate == activeInRate) &&
                    (inFmt == activeInFmt) &&
                    (av_channel_layout_compare(&candidateIn, &res.activeInLayout) == 0);
                if (same) {
                    av_channel_layout_uninit(&candidateIn);
                    return true;
                }

                swr_free(&res.swr);
                AVChannelLayout outLayout{};
                av_channel_layout_default(&outLayout, 2); // Standard ITU-R BS.775 stereo downmix target

                const int rc = swr_alloc_set_opts2(
                    &res.swr,
                    &outLayout,
                    AV_SAMPLE_FMT_FLT,
                    static_cast<int>(m_targetSampleRate),
                    &candidateIn,
                    inFmt,
                    inRate,
                    0,
                    nullptr
                );
                av_channel_layout_uninit(&outLayout);

                if (rc < 0 || !res.swr || swr_init(res.swr) < 0) {
                    av_channel_layout_uninit(&candidateIn);
                    swr_free(&res.swr);
                    return false;
                }

                av_channel_layout_uninit(&res.activeInLayout);
                res.activeInLayout = candidateIn;
                activeInRate = inRate;
                activeInFmt = inFmt;
                return true;
            };

            const std::uint64_t targetAbsFrame = m_cueStartFrame + relativeStartFrame;
            const std::int64_t targetAbsMs = static_cast<std::int64_t>(
                (targetAbsFrame * 1000ULL) / m_targetSampleRate
            );

            // Millisecond-exact backward seek + subsequent pre-roll frame dropping
            if (targetAbsFrame > 0) {
                std::int64_t seekTs = av_rescale_q(targetAbsMs, AVRational{1, 1000}, stream->time_base);
                if (stream->start_time != AV_NOPTS_VALUE) {
                    seekTs += stream->start_time;
                }
                if (av_seek_frame(res.fmtCtx, streamIdx, seekTs, AVSEEK_FLAG_BACKWARD) < 0) {
                    av_seek_frame(res.fmtCtx, -1, targetAbsMs * 1000LL, AVSEEK_FLAG_BACKWARD);
                }
                avcodec_flush_buffers(res.codecCtx);
            }

            bool reachedTarget = (targetAbsFrame == 0);
            bool hitCueEnd = false;
            std::uint64_t emittedAbsFrame = targetAbsFrame;
            std::int64_t streamCursorOutFrame = 0;

            std::vector<float> outBuf;
            outBuf.reserve(16384);

            auto pushStereoToRing = [&](const float* data, std::size_t frames) {
                std::size_t offset = 0;
                std::size_t remaining = frames;
                while (remaining > 0 && !m_stopFlag.load(std::memory_order_acquire)) {
                    const std::uint32_t pushed = m_ring->writeFrames(
                        data + offset * 2,
                        static_cast<std::uint32_t>(std::min<std::size_t>(remaining, 8192))
                    );
                    if (pushed == 0) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(6));
                        continue;
                    }
                    offset += pushed;
                    remaining -= pushed;
                    emittedAbsFrame += pushed;
                }
            };

            auto processDecodedFrame = [&](AVFrame* f) {
                const int inRate = (f->sample_rate > 0) ? f->sample_rate : res.codecCtx->sample_rate;
                const auto inFmt = static_cast<AVSampleFormat>(
                    (f->format != AV_SAMPLE_FMT_NONE) ? f->format : res.codecCtx->sample_fmt
                );
                if (inRate <= 0 || inFmt == AV_SAMPLE_FMT_NONE || f->nb_samples <= 0) {
                    return;
                }
                const AVChannelLayout& srcLayout =
                    (f->ch_layout.nb_channels > 0) ? f->ch_layout : res.codecCtx->ch_layout;
                if (!ensureResampler(inRate, inFmt, srcLayout)) {
                    return;
                }

                // Determine frame start position at target 48 kHz timeline
                std::int64_t frameStartOutFrame = streamCursorOutFrame;
                std::int64_t pts = (f->best_effort_timestamp != AV_NOPTS_VALUE)
                                       ? f->best_effort_timestamp
                                       : f->pts;
                if (pts != AV_NOPTS_VALUE) {
                    if (stream->start_time != AV_NOPTS_VALUE) {
                        pts -= stream->start_time;
                    }
                    const std::int64_t scaled = av_rescale_q(
                        pts, stream->time_base, AVRational{1, static_cast<int>(m_targetSampleRate)}
                    );
                    frameStartOutFrame = std::max<std::int64_t>(0, scaled);
                }

                const std::int64_t delay = swr_get_delay(res.swr, activeInRate);
                const int maxOut = static_cast<int>(
                    av_rescale_rnd(delay + f->nb_samples, m_targetSampleRate, activeInRate, AV_ROUND_UP)
                );
                if (maxOut <= 0) {
                    return;
                }
                if (outBuf.size() < static_cast<std::size_t>(maxOut) * 2) {
                    outBuf.resize(static_cast<std::size_t>(maxOut) * 2);
                }

                uint8_t* outPlanes[1] = {reinterpret_cast<uint8_t*>(outBuf.data())};
                const int converted = swr_convert(
                    res.swr,
                    outPlanes,
                    maxOut,
                    const_cast<const uint8_t**>(f->extended_data),
                    f->nb_samples
                );
                if (converted <= 0) {
                    return;
                }
                streamCursorOutFrame = frameStartOutFrame + converted;

                std::size_t skipFrames = 0;
                std::size_t keepFrames = static_cast<std::size_t>(converted);

                if (!reachedTarget) {
                    const std::int64_t frameEndOutFrame = frameStartOutFrame + converted;
                    if (frameEndOutFrame <= static_cast<std::int64_t>(targetAbsFrame)) {
                        return; // Pure pre-roll frame prior to seek/CUE start target
                    }
                    if (frameStartOutFrame < static_cast<std::int64_t>(targetAbsFrame)) {
                        skipFrames = static_cast<std::size_t>(
                            static_cast<std::int64_t>(targetAbsFrame) - frameStartOutFrame
                        );
                        keepFrames = (skipFrames < static_cast<std::size_t>(converted))
                                         ? (static_cast<std::size_t>(converted) - skipFrames)
                                         : 0;
                        reachedTarget = true;
                        emittedAbsFrame = targetAbsFrame;
                    } else {
                        reachedTarget = true;
                        emittedAbsFrame = static_cast<std::uint64_t>(frameStartOutFrame);
                    }
                }

                if (keepFrames == 0) {
                    return;
                }

                if (m_cueEndFrame > 0) {
                    if (emittedAbsFrame >= m_cueEndFrame) {
                        hitCueEnd = true;
                        return;
                    }
                    if (emittedAbsFrame + keepFrames >= m_cueEndFrame) {
                        keepFrames = static_cast<std::size_t>(m_cueEndFrame - emittedAbsFrame);
                        hitCueEnd = true;
                    }
                }

                if (keepFrames > 0) {
                    pushStereoToRing(outBuf.data() + skipFrames * 2, keepFrames);
                }
            };

            while (!m_stopFlag.load(std::memory_order_acquire) && !hitCueEnd) {
                if (m_ring->availableToRead() > m_targetSampleRate) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    continue;
                }

                const int readRc = av_read_frame(res.fmtCtx, res.pkt);
                if (readRc < 0) {
                    break; // EOF or read error
                }
                if (res.pkt->stream_index != streamIdx) {
                    av_packet_unref(res.pkt);
                    continue;
                }

                if (avcodec_send_packet(res.codecCtx, res.pkt) >= 0) {
                    while (!m_stopFlag.load(std::memory_order_acquire) && !hitCueEnd) {
                        const int recvRc = avcodec_receive_frame(res.codecCtx, res.frame);
                        if (recvRc == AVERROR(EAGAIN) || recvRc == AVERROR_EOF || recvRc < 0) {
                            break;
                        }
                        processDecodedFrame(res.frame);
                        av_frame_unref(res.frame);
                    }
                }
                av_packet_unref(res.pkt);
            }

            // Flush decoder & resampler cleanly at natural EOF
            if (!m_stopFlag.load(std::memory_order_acquire) && !hitCueEnd) {
                avcodec_send_packet(res.codecCtx, nullptr);
                while (!m_stopFlag.load(std::memory_order_acquire) && !hitCueEnd) {
                    const int recvRc = avcodec_receive_frame(res.codecCtx, res.frame);
                    if (recvRc < 0) {
                        break;
                    }
                    processDecodedFrame(res.frame);
                    av_frame_unref(res.frame);
                }

                if (res.swr && reachedTarget && !hitCueEnd && !m_stopFlag.load(std::memory_order_acquire)) {
                    constexpr int kFlushChunk = 2048;
                    if (outBuf.size() < static_cast<std::size_t>(kFlushChunk) * 2) {
                        outBuf.resize(static_cast<std::size_t>(kFlushChunk) * 2);
                    }
                    while (!m_stopFlag.load(std::memory_order_acquire) && !hitCueEnd) {
                        uint8_t* outPlanes[1] = {reinterpret_cast<uint8_t*>(outBuf.data())};
                        const int flushed = swr_convert(res.swr, outPlanes, kFlushChunk, nullptr, 0);
                        if (flushed <= 0) {
                            break;
                        }
                        std::size_t keep = static_cast<std::size_t>(flushed);
                        if (m_cueEndFrame > 0) {
                            if (emittedAbsFrame >= m_cueEndFrame) {
                                hitCueEnd = true;
                                break;
                            }
                            if (emittedAbsFrame + keep >= m_cueEndFrame) {
                                keep = static_cast<std::size_t>(m_cueEndFrame - emittedAbsFrame);
                                hitCueEnd = true;
                            }
                        }
                        if (keep > 0) {
                            pushStereoToRing(outBuf.data(), keep);
                        }
                    }
                }
            }

            m_eofReached.store(true, std::memory_order_release);
        });
    }

    QString m_filePath;
    std::uint32_t m_targetSampleRate = 48000;
    std::int64_t m_cueStartMs = 0;
    std::int64_t m_cueEndMs = 0;
    std::uint64_t m_cueStartFrame = 0;
    std::uint64_t m_cueEndFrame = 0;
    std::uint64_t m_totalFrames = 0;
    std::atomic<std::uint64_t> m_framesPlayed{0};
    std::atomic<bool> m_stopFlag{false};
    std::atomic<bool> m_eofReached{false};
    std::atomic<bool> m_workerStarted{false};
    std::unique_ptr<SpscStereoRingBuffer<131072>> m_ring = std::make_unique<SpscStereoRingBuffer<131072>>();
    std::thread m_worker;
};

bool probeAudioPropertiesFfmpeg(const QString& filePath,
                                std::int64_t& outDurationMs,
                                int& outSampleRate,
                                int& outBitDepth) {
    if (filePath.isEmpty() || !QFileInfo::exists(filePath)) {
        return false;
    }

    AVFormatContext* fmtCtx = nullptr;
    const QByteArray utf8Path = filePath.toUtf8();
    if (avformat_open_input(&fmtCtx, utf8Path.constData(), nullptr, nullptr) < 0 || !fmtCtx) {
        return false;
    }
    if (avformat_find_stream_info(fmtCtx, nullptr) < 0) {
        avformat_close_input(&fmtCtx);
        return false;
    }

    const int streamIdx = av_find_best_stream(fmtCtx, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    if (streamIdx < 0) {
        avformat_close_input(&fmtCtx);
        return false;
    }

    AVStream* stream = fmtCtx->streams[streamIdx];
    const AVCodecParameters* par = stream->codecpar;
    bool ok = false;

    const std::int64_t durMs = computeFfmpegDurationMs(fmtCtx, stream);
    if (durMs > 0) {
        outDurationMs = durMs;
        ok = true;
    }
    if (par->sample_rate > 0) {
        outSampleRate = par->sample_rate;
        ok = true;
    }
    if (par->bits_per_raw_sample > 0) {
        outBitDepth = par->bits_per_raw_sample;
    } else if (par->bits_per_coded_sample > 0 && par->bits_per_coded_sample <= 32) {
        outBitDepth = par->bits_per_coded_sample;
    } else if (par->codec_id == AV_CODEC_ID_DSD_LSBF ||
               par->codec_id == AV_CODEC_ID_DSD_MSBF ||
               par->codec_id == AV_CODEC_ID_DSD_LSBF_PLANAR ||
               par->codec_id == AV_CODEC_ID_DSD_MSBF_PLANAR) {
        outBitDepth = 1;
    } else if (outBitDepth <= 0) {
        outBitDepth = 16;
    }

    avformat_close_input(&fmtCtx);
    return ok;
}

#endif // FLOWALBUM_HAS_FFMPEG

#ifdef _WIN32

// Per-thread COM initialization RAII guard (safely checks S_OK / S_FALSE before CoUninitialize)
class ScopedComInit {
public:
    ScopedComInit() {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        m_shouldUninit = (hr == S_OK || hr == S_FALSE);
    }
    ~ScopedComInit() {
        if (m_shouldUninit) {
            CoUninitialize();
        }
    }
    ScopedComInit(const ScopedComInit&) = delete;
    ScopedComInit& operator=(const ScopedComInit&) = delete;

private:
    bool m_shouldUninit = false;
};

// Process-wide Media Foundation startup guard (COM is initialized per thread via ScopedComInit)
bool ensureMediaFoundationStarted() {
    static std::once_flag s_once;
    static bool s_ok = false;
    std::call_once(s_once, []() {
        s_ok = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET));
    });
    return s_ok;
}

// Downmix arbitrary multichannel PCM (mono, stereo, quad, 5.1, 7.1) to stereo float32
// mixing Center at 0.707 (-3 dB) into L/R and Surrounds at 0.5 (-6 dB).
void downmixToStereo(const float* src, std::size_t frames, std::uint32_t srcChannels, std::vector<float>& stereoOut) {
    stereoOut.resize(frames * 2);
    if (srcChannels == 2) {
        std::memcpy(stereoOut.data(), src, frames * 2 * sizeof(float));
        return;
    }
    if (srcChannels == 1) {
        for (std::size_t i = 0; i < frames; ++i) {
            stereoOut[i * 2] = src[i];
            stereoOut[i * 2 + 1] = src[i];
        }
        return;
    }

    constexpr float kCenterGain = 0.70710678f;
    constexpr float kSurroundGain = 0.5f;

    if (srcChannels == 6) {
        // 5.1 layout: FL(0), FR(1), FC(2), LFE(3), BL/SL(4), BR/SR(5)
        for (std::size_t i = 0; i < frames; ++i) {
            const float* f = src + i * 6;
            const float c = f[2] * kCenterGain;
            stereoOut[i * 2] = std::clamp(f[0] + c + f[4] * kSurroundGain, -1.0f, 1.0f);
            stereoOut[i * 2 + 1] = std::clamp(f[1] + c + f[5] * kSurroundGain, -1.0f, 1.0f);
        }
    } else if (srcChannels >= 8) {
        // 7.1 layout: FL(0), FR(1), FC(2), LFE(3), BL(4), BR(5), SL(6), SR(7)
        for (std::size_t i = 0; i < frames; ++i) {
            const float* f = src + i * srcChannels;
            const float c = f[2] * kCenterGain;
            stereoOut[i * 2] = std::clamp(f[0] + c + (f[4] + f[6]) * kSurroundGain, -1.0f, 1.0f);
            stereoOut[i * 2 + 1] = std::clamp(f[1] + c + (f[5] + f[7]) * kSurroundGain, -1.0f, 1.0f);
        }
    } else if (srcChannels == 4) {
        // Quad layout: FL(0), FR(1), BL(2), BR(3)
        for (std::size_t i = 0; i < frames; ++i) {
            const float* f = src + i * 4;
            stereoOut[i * 2] = std::clamp(f[0] + f[2] * kSurroundGain, -1.0f, 1.0f);
            stereoOut[i * 2 + 1] = std::clamp(f[1] + f[3] * kSurroundGain, -1.0f, 1.0f);
        }
    } else if (srcChannels == 3) {
        // 3.0 layout: FL(0), FR(1), FC(2)
        for (std::size_t i = 0; i < frames; ++i) {
            const float* f = src + i * 3;
            const float c = f[2] * kCenterGain;
            stereoOut[i * 2] = std::clamp(f[0] + c, -1.0f, 1.0f);
            stereoOut[i * 2 + 1] = std::clamp(f[1] + c, -1.0f, 1.0f);
        }
    } else {
        // 5.0 / 7.0 fallback: FL(0), FR(1), FC(2), SL(3), SR(4)
        for (std::size_t i = 0; i < frames; ++i) {
            const float* f = src + i * srcChannels;
            const float c = f[2] * kCenterGain;
            const float sl = (srcChannels > 3) ? f[3] * kSurroundGain : 0.0f;
            const float sr = (srcChannels > 4) ? f[4] * kSurroundGain : 0.0f;
            stereoOut[i * 2] = std::clamp(f[0] + c + sl, -1.0f, 1.0f);
            stereoOut[i * 2 + 1] = std::clamp(f[1] + c + sr, -1.0f, 1.0f);
        }
    }
}

// =============================================================================
// TIER 1: Native Windows Media Foundation Track Source (Fallback when FFmpeg disabled)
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
              bool startImmediately,
              std::int64_t cueStartMs,
              std::int64_t cueEndMs) {
        ScopedComInit comGuard;
        if (!ensureMediaFoundationStarted() || targetChannels != 2) {
            return false;
        }
        m_filePath = filePath;
        m_targetSampleRate = targetSampleRate;
        m_cueStartMs = std::max<std::int64_t>(0, cueStartMs);
        m_cueEndMs = (cueEndMs > m_cueStartMs) ? cueEndMs : 0;

        // Quick probe on calling thread to confirm Media Foundation truly supports this file
        IMFSourceReader* probeReader = nullptr;
        std::uint32_t srcRate = 0;
        std::uint32_t srcChannels = 0;
        std::int64_t fileDurMs = 0;
        if (!createConfiguredReader(filePath, &probeReader, srcRate, srcChannels, fileDurMs)) {
            return false;
        }
        probeReader->Release();

        m_cueStartFrame = static_cast<std::uint64_t>(
            (m_cueStartMs * static_cast<std::int64_t>(targetSampleRate)) / 1000LL
        );
        m_cueEndFrame = (m_cueEndMs > m_cueStartMs)
                            ? static_cast<std::uint64_t>(
                                  (m_cueEndMs * static_cast<std::int64_t>(targetSampleRate)) / 1000LL)
                            : 0ULL;

        std::int64_t effectiveDurMs = 0;
        if (m_cueEndMs > m_cueStartMs) {
            effectiveDurMs = m_cueEndMs - m_cueStartMs;
        } else if (fileDurMs > m_cueStartMs) {
            effectiveDurMs = fileDurMs - m_cueStartMs;
        } else if (knownDurationMs > 0) {
            effectiveDurMs = knownDurationMs;
        }

        if (effectiveDurMs > 0) {
            m_totalFrames = static_cast<std::uint64_t>(
                (effectiveDurMs * static_cast<std::int64_t>(targetSampleRate)) / 1000LL
            );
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
            ScopedComInit comGuard;
            IMFSourceReader* reader = nullptr;
            std::uint32_t srcRate = 48000;
            std::uint32_t srcChannels = 2;
            std::int64_t durMs = 0;

            if (!createConfiguredReader(m_filePath, &reader, srcRate, srcChannels, durMs)) {
                m_eofReached.store(true, std::memory_order_release);
                return;
            }

            const std::uint64_t targetAbsFrame = m_cueStartFrame + startFrame;
            const LONGLONG targetAbsHns = static_cast<LONGLONG>(
                (targetAbsFrame * 10000000ULL) / m_targetSampleRate
            );

            if (targetAbsHns > 0) {
                PROPVARIANT posVar;
                PropVariantInit(&posVar);
                posVar.vt = VT_I8;
                posVar.hVal.QuadPart = targetAbsHns;
                reader->SetCurrentPosition(GUID_NULL, posVar);
                PropVariantClear(&posVar);
            }

            StereoLinearResampler resampler;
            resampler.configure(srcRate, m_targetSampleRate);

            std::vector<float> stereoIn;
            std::vector<float> resampledOut;
            resampledOut.reserve(16384);

            bool reachedTarget = (targetAbsHns <= 0);
            bool hitCueEnd = false;
            std::uint64_t emittedAbsFrame = targetAbsFrame;

            while (!m_stopFlag.load(std::memory_order_acquire) && !hitCueEnd) {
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

                        downmixToStereo(fptr, frames, srcChannels, stereoIn);
                        buf->Unlock();

                        // Drop seek/CUE pre-roll samples prior to targetAbsHns so lyrics stay sample-locked
                        std::size_t skipSrcFrames = 0;
                        if (!reachedTarget && srcRate > 0) {
                            const LONGLONG sampleDurHns = static_cast<LONGLONG>(
                                (static_cast<std::uint64_t>(frames) * 10000000ULL) / srcRate
                            );
                            if (timestamp + sampleDurHns <= targetAbsHns) {
                                skipSrcFrames = frames; // Drop entire pre-roll packet
                            } else if (timestamp < targetAbsHns) {
                                const LONGLONG diffHns = targetAbsHns - timestamp;
                                skipSrcFrames = static_cast<std::size_t>(
                                    (static_cast<std::uint64_t>(diffHns) * srcRate) / 10000000ULL
                                );
                                skipSrcFrames = std::min(skipSrcFrames, frames);
                                reachedTarget = true;
                                emittedAbsFrame = targetAbsFrame;
                            } else {
                                reachedTarget = true;
                                emittedAbsFrame = static_cast<std::uint64_t>(
                                    (static_cast<std::uint64_t>(timestamp) * m_targetSampleRate) / 10000000ULL
                                );
                            }
                        }

                        if (skipSrcFrames < frames) {
                            resampledOut.clear();
                            resampler.process(stereoIn.data() + skipSrcFrames * 2,
                                              frames - skipSrcFrames,
                                              resampledOut);

                            std::size_t framesLeft = resampledOut.size() / 2;
                            if (m_cueEndFrame > 0) {
                                if (emittedAbsFrame >= m_cueEndFrame) {
                                    framesLeft = 0;
                                    hitCueEnd = true;
                                } else if (emittedAbsFrame + framesLeft >= m_cueEndFrame) {
                                    framesLeft = static_cast<std::size_t>(m_cueEndFrame - emittedAbsFrame);
                                    hitCueEnd = true;
                                }
                            }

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
                                emittedAbsFrame += pushed;
                            }
                        }
                    }
                    buf->Release();
                }
                sample->Release();
            }

            reader->Release();
            m_eofReached.store(true, std::memory_order_release);
        });
    }

    QString m_filePath;
    std::uint32_t m_targetSampleRate = 48000;
    std::int64_t m_cueStartMs = 0;
    std::int64_t m_cueEndMs = 0;
    std::uint64_t m_cueStartFrame = 0;
    std::uint64_t m_cueEndFrame = 0;
    std::uint64_t m_totalFrames = 0;
    std::atomic<std::uint64_t> m_framesPlayed{0};
    std::atomic<bool> m_stopFlag{false};
    std::atomic<bool> m_eofReached{false};
    std::atomic<bool> m_workerStarted{false};
    std::unique_ptr<SpscStereoRingBuffer<131072>> m_ring = std::make_unique<SpscStereoRingBuffer<131072>>();
    std::thread m_worker;
};

bool probeAudioPropertiesMediaFoundationImpl(const QString& filePath,
                                             std::int64_t& outDurationMs,
                                             int& outSampleRate,
                                             int& outBitDepth) {
    ScopedComInit comGuard;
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
}

#endif // _WIN32

// =============================================================================
// TIER 2: FFmpeg CLI Streaming Pipe Fallback (when in-process FFmpeg is disabled)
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
              bool startImmediately,
              std::int64_t cueStartMs,
              std::int64_t cueEndMs) {
        if (ffmpegExe.isEmpty() || !QFileInfo::exists(filePath)) {
            return false;
        }
        m_filePath = filePath;
        m_ffmpegExe = ffmpegExe;
        m_targetSampleRate = targetSampleRate;
        m_cueStartMs = std::max<std::int64_t>(0, cueStartMs);
        m_cueEndMs = (cueEndMs > m_cueStartMs) ? cueEndMs : 0;

        const std::int64_t effectiveDurMs =
            (m_cueEndMs > m_cueStartMs) ? (m_cueEndMs - m_cueStartMs) : knownDurationMs;
        if (effectiveDurMs > 0) {
            m_totalFrames = static_cast<std::uint64_t>(
                (effectiveDurMs * static_cast<std::int64_t>(targetSampleRate)) / 1000LL
            );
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

            const double absStartSec =
                (static_cast<double>(m_cueStartMs) / 1000.0) +
                (static_cast<double>(startFrame) / static_cast<double>(m_targetSampleRate));
            if (absStartSec > 0.0005) {
                args << QStringLiteral("-ss") << QString::number(absStartSec, 'f', 3);
            }
            args << QStringLiteral("-i") << m_filePath;
            if (m_cueEndMs > m_cueStartMs) {
                const double endSec = static_cast<double>(m_cueEndMs) / 1000.0;
                const double remSec = std::max(0.0, endSec - absStartSec);
                args << QStringLiteral("-t") << QString::number(remSec, 'f', 3);
            }
            args << QStringLiteral("-vn") << QStringLiteral("-sn") << QStringLiteral("-dn")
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
    std::int64_t m_cueStartMs = 0;
    std::int64_t m_cueEndMs = 0;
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
                                                            bool startImmediately,
                                                            std::int64_t cueStartMs,
                                                            std::int64_t cueEndMs) {
#ifdef FLOWALBUM_HAS_FFMPEG
    // Tier 0: In-process FFmpeg (all formats, ITU-R BS.775 downmix, band-limited resampling, exact seek & CUE slicing)
    auto ffInProc = std::make_unique<FfmpegInProcessTrackSource>();
    if (ffInProc->open(filePath, targetSampleRate, targetChannels, knownDurationMs,
                       startImmediately, cueStartMs, cueEndMs)) {
        return ffInProc;
    }
#endif

#ifdef _WIN32
    // Tier 1: Native Windows Media Foundation (M4A/ALAC/AAC/WMA/MP4/OGG/Opus)
    auto mfSrc = std::make_unique<MediaFoundationTrackSource>();
    if (mfSrc->open(filePath, targetSampleRate, targetChannels, knownDurationMs,
                    startImmediately, cueStartMs, cueEndMs)) {
        return mfSrc;
    }
#endif

    // Tier 2: Universal FFmpeg CLI streaming pipe fallback
    const QString ffmpegExe = findFfmpegPath();
    if (!ffmpegExe.isEmpty()) {
        auto ffSrc = std::make_unique<FfmpegTrackSource>();
        if (ffSrc->open(filePath, ffmpegExe, targetSampleRate, knownDurationMs,
                        startImmediately, cueStartMs, cueEndMs)) {
            return ffSrc;
        }
    }

    return nullptr;
}

bool probeAudioPropertiesUniversal(const QString& filePath,
                                   std::int64_t& outDurationMs,
                                   int& outSampleRate,
                                   int& outBitDepth) {
#ifdef FLOWALBUM_HAS_FFMPEG
    if (probeAudioPropertiesFfmpeg(filePath, outDurationMs, outSampleRate, outBitDepth)) {
        return true;
    }
#endif

#ifdef _WIN32
    return probeAudioPropertiesMediaFoundationImpl(filePath, outDurationMs, outSampleRate, outBitDepth);
#else
    (void)filePath;
    (void)outDurationMs;
    (void)outSampleRate;
    (void)outBitDepth;
    return false;
#endif
}

bool probeAudioPropertiesMediaFoundation(const QString& filePath,
                                         std::int64_t& outDurationMs,
                                         int& outSampleRate,
                                         int& outBitDepth) {
    return probeAudioPropertiesUniversal(filePath, outDurationMs, outSampleRate, outBitDepth);
}

} // namespace audio
