#include "BiquadEq.h"

#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <complex>

namespace audio {
namespace {
constexpr double kPi = 3.14159265358979323846;
} // namespace

BiquadEq::BiquadEq(double sampleRate)
    : m_sampleRate(std::max(8000.0, sampleRate)) {
    m_lastState.peqBands = defaultPeqBands();
    applyState(m_lastState);
}

void BiquadEq::setSampleRate(double sampleRate) {
    m_sampleRate = std::max(8000.0, sampleRate);
    applyState(m_lastState);
}

BiquadEq::Coeffs BiquadEq::designBiquad(FilterType type,
                                        double sampleRate,
                                        double freqHz,
                                        double gainDb,
                                        double q) {
    Coeffs c;
    const double nyquist = sampleRate * 0.49;
    const double f0 = std::clamp(freqHz, 16.0, nyquist);
    const double clampedQ = std::clamp(q, 0.15, 18.0);
    const double clampedGain = std::clamp(gainDb, -24.0, 24.0);

    // Near-zero peaking/shelf gain is a transparent bypass
    if ((type == FilterType::Peaking || type == FilterType::LowShelf || type == FilterType::HighShelf) &&
        std::abs(clampedGain) < 0.01) {
        c.active = false;
        return c;
    }

    const double A = std::pow(10.0, clampedGain / 40.0);
    const double w0 = 2.0 * kPi * f0 / sampleRate;
    const double cosW0 = std::cos(w0);
    const double sinW0 = std::sin(w0);
    const double alpha = sinW0 / (2.0 * clampedQ);

    double b0 = 1.0, b1 = 0.0, b2 = 0.0;
    double a0 = 1.0, a1 = 0.0, a2 = 0.0;

    switch (type) {
    case FilterType::Peaking:
        b0 = 1.0 + alpha * A;
        b1 = -2.0 * cosW0;
        b2 = 1.0 - alpha * A;
        a0 = 1.0 + alpha / A;
        a1 = -2.0 * cosW0;
        a2 = 1.0 - alpha / A;
        break;
    case FilterType::LowShelf: {
        const double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;
        b0 = A * ((A + 1.0) - (A - 1.0) * cosW0 + twoSqrtAAlpha);
        b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cosW0);
        b2 = A * ((A + 1.0) - (A - 1.0) * cosW0 - twoSqrtAAlpha);
        a0 = (A + 1.0) + (A - 1.0) * cosW0 + twoSqrtAAlpha;
        a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cosW0);
        a2 = (A + 1.0) + (A - 1.0) * cosW0 - twoSqrtAAlpha;
        break;
    }
    case FilterType::HighShelf: {
        const double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;
        b0 = A * ((A + 1.0) + (A - 1.0) * cosW0 + twoSqrtAAlpha);
        b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cosW0);
        b2 = A * ((A + 1.0) + (A - 1.0) * cosW0 - twoSqrtAAlpha);
        a0 = (A + 1.0) - (A - 1.0) * cosW0 + twoSqrtAAlpha;
        a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cosW0);
        a2 = (A + 1.0) - (A - 1.0) * cosW0 - twoSqrtAAlpha;
        break;
    }
    case FilterType::LowPass:
        b0 = (1.0 - cosW0) * 0.5;
        b1 = 1.0 - cosW0;
        b2 = (1.0 - cosW0) * 0.5;
        a0 = 1.0 + alpha;
        a1 = -2.0 * cosW0;
        a2 = 1.0 - alpha;
        break;
    case FilterType::HighPass:
        b0 = (1.0 + cosW0) * 0.5;
        b1 = -(1.0 + cosW0);
        b2 = (1.0 + cosW0) * 0.5;
        a0 = 1.0 + alpha;
        a1 = -2.0 * cosW0;
        a2 = 1.0 - alpha;
        break;
    }

    if (std::abs(a0) < 1e-12) {
        c.active = false;
        return c;
    }

    c.b0 = b0 / a0;
    c.b1 = b1 / a0;
    c.b2 = b2 / a0;
    c.a1 = a1 / a0;
    c.a2 = a2 / a0;
    c.active = true;
    return c;
}

void BiquadEq::buildBank(const EqState& state, double sampleRate, CoeffBank& bank) {
    bank.enabled = state.enabled;
    bank.preampLinear = static_cast<float>(std::pow(10.0, std::clamp(state.preampDb, -18.0, 12.0) / 20.0));
    bank.bandCount = 0;

    if (!state.enabled) {
        return;
    }

    if (state.mode == EqMode::Graphic10) {
        constexpr double kOctaveQ = 1.41421356; // 1-octave ISO graphic EQ bandwidth
        for (int i = 0; i < kGeqBands; ++i) {
            const Coeffs c = designBiquad(FilterType::Peaking, sampleRate, kGeqFrequencies[i], state.geqGainsDb[i], kOctaveQ);
            if (c.active && bank.bandCount < kMaxCascadeBands) {
                bank.bands[bank.bandCount++] = c;
            }
        }
    } else {
        for (const auto& band : state.peqBands) {
            if (!band.enabled || bank.bandCount >= kMaxCascadeBands) {
                continue;
            }
            const Coeffs c = designBiquad(band.type, sampleRate, band.freqHz, band.gainDb, band.q);
            if (c.active) {
                bank.bands[bank.bandCount++] = c;
            }
        }
    }
}

void BiquadEq::applyState(const EqState& state) {
    const bool modeSwitched = (state.mode != m_lastState.mode) || (state.enabled != m_lastState.enabled);
    m_lastState = state;

    const int writeIdx = m_nextWriteBank;
    buildBank(state, m_sampleRate, m_banks[writeIdx]);
    m_activeBank.store(writeIdx, std::memory_order_release);
    m_nextWriteBank = (writeIdx + 1) % static_cast<int>(m_banks.size());

    if (modeSwitched) {
        m_resetRequested.store(true, std::memory_order_release);
    }
}

void BiquadEq::resetFilterMemory() {
    m_resetRequested.store(true, std::memory_order_release);
}

void BiquadEq::process(float* frames, std::uint32_t frameCount, std::uint32_t channels) {
    if (m_resetRequested.exchange(false, std::memory_order_acquire)) {
        for (auto& bandMem : m_mem) {
            bandMem[0] = {};
            bandMem[1] = {};
        }
    }

    const CoeffBank& bank = m_banks[m_activeBank.load(std::memory_order_acquire)];
    if (!bank.enabled) {
        return;
    }

    const std::uint32_t chCount = std::min<std::uint32_t>(channels, 2);
    const double preamp = static_cast<double>(bank.preampLinear);

    for (std::uint32_t f = 0; f < frameCount; ++f) {
        for (std::uint32_t ch = 0; ch < chCount; ++ch) {
            double x = static_cast<double>(frames[f * channels + ch]) * preamp;

            for (int b = 0; b < bank.bandCount; ++b) {
                const Coeffs& c = bank.bands[b];
                ChannelMemory& mem = m_mem[b][ch];
                const double y = c.b0 * x + mem.z1;
                mem.z1 = c.b1 * x - c.a1 * y + mem.z2;
                mem.z2 = c.b2 * x - c.a2 * y;
                x = y;
            }

            // Gentle soft-clipper only when signal exceeds +/- 0.98 to protect ears/DAC from digital clipping
            if (x > 0.98) {
                x = 0.98 + 0.02 * std::tanh((x - 0.98) / 0.02);
            } else if (x < -0.98) {
                x = -0.98 + 0.02 * std::tanh((x + 0.98) / 0.02);
            }

            frames[f * channels + ch] = static_cast<float>(x);
        }
    }
}

QVector<double> BiquadEq::computeMagnitudeCurveDb(const EqState& state, double sampleRate, int numPoints) {
    QVector<double> curve;
    numPoints = std::max(16, numPoints);
    curve.resize(numPoints);

    CoeffBank bank;
    EqState evalState = state;
    evalState.enabled = true; // Always show curve preview even when bypassed (UI dims curve if bypassed)
    buildBank(evalState, sampleRate, bank);

    const double minLog = std::log10(20.0);
    const double maxLog = std::log10(20000.0);
    const double preampDb = std::clamp(state.preampDb, -18.0, 12.0);

    for (int i = 0; i < numPoints; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(numPoints - 1);
        const double freq = std::pow(10.0, minLog + t * (maxLog - minLog));
        const double w = 2.0 * kPi * freq / sampleRate;
        const std::complex<double> zInv1 = std::polar(1.0, -w);
        const std::complex<double> zInv2 = std::polar(1.0, -2.0 * w);

        double totalDb = preampDb;
        for (int b = 0; b < bank.bandCount; ++b) {
            const Coeffs& c = bank.bands[b];
            const std::complex<double> num = c.b0 + c.b1 * zInv1 + c.b2 * zInv2;
            const std::complex<double> den = 1.0 + c.a1 * zInv1 + c.a2 * zInv2;
            const double mag = std::abs(num / den);
            totalDb += 20.0 * std::log10(std::max(mag, 1e-6));
        }
        curve[i] = std::clamp(totalDb, -18.0, 18.0);
    }
    return curve;
}

QVector<PeqBandConfig> BiquadEq::defaultPeqBands() {
    return {
        {true, FilterType::LowShelf,  80.0,    0.0, 0.71},
        {true, FilterType::Peaking,   250.0,   0.0, 1.20},
        {true, FilterType::Peaking,   1000.0,  0.0, 1.41},
        {true, FilterType::Peaking,   3200.0,  0.0, 1.60},
        {true, FilterType::Peaking,   6500.0,  0.0, 2.00},
        {true, FilterType::HighShelf, 10000.0, 0.0, 0.71}
    };
}

QVector<EqPreset> BiquadEq::builtInPresets() {
    QVector<EqPreset> presets;

    auto addGeq = [&](const QString& name, double preamp, std::array<double, 10> gains) {
        EqPreset p;
        p.name = name;
        p.builtIn = true;
        p.mode = EqMode::Graphic10;
        p.preampDb = preamp;
        p.geqGainsDb = gains;
        p.peqBands = defaultPeqBands();
        presets.push_back(std::move(p));
    };

    addGeq(QStringLiteral("平直原音"),   0.0,  {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0});
    addGeq(QStringLiteral("温润人声"),  -2.0,  {0.5, 1.0, 1.5, 1.0, 0.5, 1.5, 2.5, 1.5, 0.5, 0.0});
    addGeq(QStringLiteral("低频氛围"),  -3.5,  {3.5, 4.0, 2.5, 0.5, -0.5, 0.0, 0.5, 1.0, 1.5, 1.0});
    addGeq(QStringLiteral("清澈弦乐"),  -2.5,  {-0.5, 0.0, 0.5, 0.5, 0.0, 1.0, 2.0, 2.5, 3.0, 2.0});
    addGeq(QStringLiteral("深夜柔和"),  -1.5,  {2.0, 1.5, 0.5, 0.0, -0.5, -0.5, -1.0, -1.5, -2.0, -2.5});

    // Parametric Harman-inspired gentle listening preset
    EqPreset peq;
    peq.name = QStringLiteral("PEQ · 耳机轻暖校准");
    peq.builtIn = true;
    peq.mode = EqMode::Parametric;
    peq.preampDb = -3.0;
    peq.peqBands = {
        {true, FilterType::LowShelf,  95.0,    2.8, 0.71},
        {true, FilterType::Peaking,   220.0,  -1.0, 1.10},
        {true, FilterType::Peaking,   1800.0,  1.2, 1.40},
        {true, FilterType::Peaking,   5800.0, -1.8, 2.80},
        {true, FilterType::HighShelf, 11000.0, 1.5, 0.71}
    };
    presets.push_back(std::move(peq));

    return presets;
}

bool BiquadEq::parseAutoEqText(const QString& text, double& outPreampDb, QVector<PeqBandConfig>& outBands) {
    outPreampDb = 0.0;
    outBands.clear();

    static const QRegularExpression preampRe(
        QStringLiteral(R"(Preamp:\s*([+-]?\d+(?:\.\d+)?)\s*dB)"),
        QRegularExpression::CaseInsensitiveOption
    );
    static const QRegularExpression filterRe(
        QStringLiteral(R"(Filter\s+\d+:\s*(ON|OFF)\s+(PK|LSC|LS|HSC|HS|LP|LPQ|HP|HPQ)\s+Fc\s+(\d+(?:\.\d+)?)\s*Hz(?:\s+Gain\s+([+-]?\d+(?:\.\d+)?)\s*dB)?(?:\s+Q\s+(\d+(?:\.\d+)?))?)"),
        QRegularExpression::CaseInsensitiveOption
    );

    const QStringList lines = text.split(QRegularExpression(QStringLiteral(R"(\r?\n)")), Qt::SkipEmptyParts);
    for (const QString& line : lines) {
        const auto pm = preampRe.match(line);
        if (pm.hasMatch()) {
            outPreampDb = std::clamp(pm.captured(1).toDouble(), -18.0, 12.0);
            continue;
        }
        const auto fm = filterRe.match(line);
        if (fm.hasMatch() && outBands.size() < kMaxCascadeBands) {
            PeqBandConfig b;
            b.enabled = (fm.captured(1).compare(QStringLiteral("ON"), Qt::CaseInsensitive) == 0);
            const QString typeStr = fm.captured(2).toUpper();
            if (typeStr == QStringLiteral("PK")) b.type = FilterType::Peaking;
            else if (typeStr == QStringLiteral("LSC") || typeStr == QStringLiteral("LS")) b.type = FilterType::LowShelf;
            else if (typeStr == QStringLiteral("HSC") || typeStr == QStringLiteral("HS")) b.type = FilterType::HighShelf;
            else if (typeStr == QStringLiteral("LP") || typeStr == QStringLiteral("LPQ")) b.type = FilterType::LowPass;
            else if (typeStr == QStringLiteral("HP") || typeStr == QStringLiteral("HPQ")) b.type = FilterType::HighPass;

            b.freqHz = std::clamp(fm.captured(3).toDouble(), 20.0, 20000.0);
            b.gainDb = fm.captured(4).isEmpty() ? 0.0 : std::clamp(fm.captured(4).toDouble(), -15.0, 15.0);
            b.q = fm.captured(5).isEmpty() ? 0.71 : std::clamp(fm.captured(5).toDouble(), 0.2, 12.0);
            outBands.push_back(b);
        }
    }

    return !outBands.isEmpty();
}

} // namespace audio
