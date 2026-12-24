#include "ColorExtractor.h"

#include <QColor>
#include <QImage>

#include <algorithm>
#include <array>
#include <cmath>

namespace core {
namespace {

constexpr int kHueBuckets = 24; // 15 deg per bucket

int circularBucketDistance(int a, int b) {
    const int d = std::abs(a - b);
    return std::min(d, kHueBuckets - d);
}

float wrapHue(float h) {
    h = std::fmod(h, 1.0f);
    return h < 0.0f ? (h + 1.0f) : h;
}

} // namespace

AlbumPalette ColorExtractor::extractFromImage(const QString& imagePath) {
    AlbumPalette palette;
    if (imagePath.isEmpty()) {
        return palette;
    }

    QImage img(imagePath);
    if (img.isNull()) {
        return palette;
    }

    img = img.scaled(64, 64, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
             .convertToFormat(QImage::Format_RGB32);

    struct Bucket {
        double weight = 0.0;
        double r = 0.0;
        double g = 0.0;
        double b = 0.0;
    };

    std::array<Bucket, kHueBuckets> buckets{};
    double fallbackWeight = 0.0;
    double fallbackR = 0.0;
    double fallbackG = 0.0;
    double fallbackB = 0.0;

    for (int y = 0; y < img.height(); ++y) {
        const auto* scanLine = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const QColor c(scanLine[x]);
            float h = 0.f, s = 0.f, v = 0.f;
            c.getHsvF(&h, &s, &v);

            fallbackWeight += 1.0;
            fallbackR += c.red();
            fallbackG += c.green();
            fallbackB += c.blue();

            // Skip near-black, near-white, and desaturated grays for vibrant hue extraction
            if (h < 0.f || s < 0.16f || v < 0.14f || v > 0.97f) {
                continue;
            }

            const int bucketIdx = std::clamp(static_cast<int>(h * kHueBuckets), 0, kHueBuckets - 1);
            const double w = static_cast<double>(s * s) * (0.35 + 0.65 * static_cast<double>(v));
            buckets[bucketIdx].weight += w;
            buckets[bucketIdx].r += c.red() * w;
            buckets[bucketIdx].g += c.green() * w;
            buckets[bucketIdx].b += c.blue() * w;
        }
    }

    int primaryIdx = -1;
    for (int i = 0; i < kHueBuckets; ++i) {
        if (buckets[i].weight > 0.5 &&
            (primaryIdx < 0 || buckets[i].weight > buckets[primaryIdx].weight)) {
            primaryIdx = i;
        }
    }

    // Find a secondary hue at least 45 degrees (3 buckets) away from the primary hue
    int secondaryIdx = -1;
    if (primaryIdx >= 0) {
        const double minSecondaryWeight = buckets[primaryIdx].weight * 0.12;
        for (int i = 0; i < kHueBuckets; ++i) {
            if (circularBucketDistance(i, primaryIdx) < 3) {
                continue;
            }
            if (buckets[i].weight >= std::max(0.5, minSecondaryWeight) &&
                (secondaryIdx < 0 || buckets[i].weight > buckets[secondaryIdx].weight)) {
                secondaryIdx = i;
            }
        }
    }

    QColor primaryBase;
    if (primaryIdx >= 0) {
        const auto& b = buckets[primaryIdx];
        primaryBase = QColor(
            static_cast<int>(b.r / b.weight),
            static_cast<int>(b.g / b.weight),
            static_cast<int>(b.b / b.weight)
        );
    } else if (fallbackWeight > 0.0) {
        primaryBase = QColor(
            static_cast<int>(fallbackR / fallbackWeight),
            static_cast<int>(fallbackG / fallbackWeight),
            static_cast<int>(fallbackB / fallbackWeight)
        );
    } else {
        return palette;
    }

    float ph = 0.f, ps = 0.f, pl = 0.f;
    primaryBase.getHslF(&ph, &ps, &pl);

    // Monochrome / B&W cover fallback: refined cinematic silver-slate-indigo gradient
    if (ph < 0.f || (primaryIdx < 0 && ps < 0.12f)) {
        palette.accentHex = QStringLiteral("#B4C0D0");
        palette.secondaryHex = QStringLiteral("#64748B");
        palette.highlightHex = QStringLiteral("#DCE5F2");
        palette.ambientHex = QStringLiteral("#1B2029");
        return palette;
    }

    // 1. Primary accent: luminous and legible on dark glass surfaces
    const QColor accent = QColor::fromHslF(
        ph,
        std::clamp(ps, 0.36f, 0.78f),
        std::clamp(pl, 0.54f, 0.70f)
    );

    // 2. Secondary hue: either distinct cover hue or harmonious analogous drift (+38 deg)
    QColor secondary;
    if (secondaryIdx >= 0) {
        const auto& sb = buckets[secondaryIdx];
        const QColor secBase(
            static_cast<int>(sb.r / sb.weight),
            static_cast<int>(sb.g / sb.weight),
            static_cast<int>(sb.b / sb.weight)
        );
        float sh = 0.f, ss = 0.f, sl = 0.f;
        secBase.getHslF(&sh, &ss, &sl);
        if (sh < 0.f) sh = wrapHue(ph + 0.105f);
        secondary = QColor::fromHslF(
            sh,
            std::clamp(ss, 0.30f, 0.72f),
            std::clamp(sl, 0.40f, 0.58f)
        );
    } else {
        secondary = QColor::fromHslF(
            wrapHue(ph + 0.105f),
            std::clamp(ps * 0.80f, 0.28f, 0.65f),
            0.46f
        );
    }

    // 3. Highlight: airy bright mist derived from primary/secondary blend for fluid shimmer
    float sh = 0.f, ss = 0.f, sl = 0.f;
    secondary.getHslF(&sh, &ss, &sl);
    const float highlightHue = wrapHue(ph - 0.045f);
    const QColor highlight = QColor::fromHslF(
        highlightHue,
        std::clamp(ps * 0.85f, 0.35f, 0.78f),
        0.74f
    );

    // 4. Ambient: deep theater-grade wash grounding the fluid canvas
    const QColor ambient = QColor::fromHslF(
        ph,
        std::clamp(ps * 0.72f, 0.24f, 0.56f),
        0.15f
    );

    palette.accentHex = accent.name(QColor::HexRgb);
    palette.secondaryHex = secondary.name(QColor::HexRgb);
    palette.highlightHex = highlight.name(QColor::HexRgb);
    palette.ambientHex = ambient.name(QColor::HexRgb);
    return palette;
}

} // namespace core
