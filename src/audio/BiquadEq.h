#pragma once

#include <QString>
#include <QVector>

#include <array>
#include <atomic>
#include <cstdint>

namespace audio {

enum class EqMode {
    Graphic10 = 0,
    Parametric = 1
};

enum class FilterType {
    Peaking = 0,
    LowShelf = 1,
    HighShelf = 2,
    LowPass = 3,
    HighPass = 4
};

struct PeqBandConfig {
    bool enabled = true;
    FilterType type = FilterType::Peaking;
    double freqHz = 1000.0;
    double gainDb = 0.0;
    double q = 1.0;
};

struct EqState {
    bool enabled = false;
    EqMode mode = EqMode::Graphic10;
    double preampDb = 0.0;
    QString activePreset = QStringLiteral("平直原音");
    std::array<double, 10> geqGainsDb = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    QVector<PeqBandConfig> peqBands;
};

struct EqPreset {
    QString name;
    bool builtIn = false;
    EqMode mode = EqMode::Graphic10;
    double preampDb = 0.0;
    std::array<double, 10> geqGainsDb = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    QVector<PeqBandConfig> peqBands;
};

// Lock-free real-time 2nd-order IIR Biquad cascade (RBJ Audio EQ Cookbook, Direct Form II Transposed).
// UI thread writes new filter coefficients into the inactive bank and atomically flips active index;
// the WASAPI callback reads coefficients with zero heap allocations and zero mutex blocking.
class BiquadEq {
public:
    static constexpr int kGeqBands = 10;
    static constexpr int kMaxCascadeBands = 16;
    static constexpr std::array<double, kGeqBands> kGeqFrequencies = {
        31.0, 62.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0
    };

    explicit BiquadEq(double sampleRate = 48000.0);

    void setSampleRate(double sampleRate);
    void applyState(const EqState& state);
    void resetFilterMemory();

    // Real-time audio thread processing (interleaved stereo float32 PCM).
    void process(float* frames, std::uint32_t frameCount, std::uint32_t channels);

    // Exact combined magnitude response in dB across 20 Hz .. 20 kHz (log-spaced) for UI curve rendering.
    static QVector<double> computeMagnitudeCurveDb(const EqState& state,
                                                   double sampleRate = 48000.0,
                                                   int numPoints = 128);

    // Built-in musical presets & AutoEQ / EqualizerAPO text parser.
    static QVector<EqPreset> builtInPresets();
    static QVector<PeqBandConfig> defaultPeqBands();
    static bool parseAutoEqText(const QString& text, double& outPreampDb, QVector<PeqBandConfig>& outBands);

private:
    struct Coeffs {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0;
        double a1 = 0.0, a2 = 0.0;
        bool active = false;
    };

    struct CoeffBank {
        bool enabled = false;
        float preampLinear = 1.0f;
        int bandCount = 0;
        std::array<Coeffs, kMaxCascadeBands> bands{};
    };

    struct ChannelMemory {
        double z1 = 0.0;
        double z2 = 0.0;
    };

    static Coeffs designBiquad(FilterType type, double sampleRate, double freqHz, double gainDb, double q);
    static void buildBank(const EqState& state, double sampleRate, CoeffBank& bank);

    double m_sampleRate = 48000.0;
    EqState m_lastState;

    // Triple-buffered coefficient slots so UI updates never race with audio reads
    std::array<CoeffBank, 3> m_banks{};
    std::atomic<int> m_activeBank{0};
    int m_nextWriteBank = 1;
    std::atomic<bool> m_resetRequested{false};

    // Audio-thread-only filter state (Direct Form II Transposed) for stereo channels
    std::array<std::array<ChannelMemory, 2>, kMaxCascadeBands> m_mem{};
};

} // namespace audio
