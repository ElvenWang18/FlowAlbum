#pragma once

#include "Types.h"

#include <QString>

namespace core {

class ColorExtractor {
public:
    // Extracts a harmonious 4-color cover palette (accent, secondary, highlight, ambient)
    // using 24 hue buckets with safe fallbacks for monochrome or dark covers.
    static AlbumPalette extractFromImage(const QString& imagePath);
};

} // namespace core
