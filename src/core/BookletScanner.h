#pragma once

#include "Types.h"

#include <QString>
#include <QVector>

namespace core {

class BookletScanner {
public:
    // Safely scans an album directory (and booklet subdirectories up to depth 2) for
    // high-resolution liner notes / scan images:
    // - Skips subdirectories that contain audio files (prevents scanning sibling/sub-albums)
    // - Filters out junk thumbnails (< 8 KB) and hidden/macOS resource files
    // - Excludes the primary cover via canonical path AND head+tail 64 KB content fingerprint
    // - Naturally sorts results with QCollator (numeric mode)
    static QVector<BookletImage> scanAlbumBooklet(const QString& albumFolder,
                                                  const QString& primaryCoverPath = {});
};

} // namespace core
