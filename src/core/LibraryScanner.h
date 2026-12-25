#pragma once

#include "LibraryDatabase.h"

#include <QObject>
#include <QString>
#include <QVector>
#include <atomic>

namespace core {

struct ScannedAlbumBatch {
    AlbumInfo album;
    QVector<TrackInfo> tracks;
};

class LibraryScanner : public QObject {
    Q_OBJECT

public:
    LibraryScanner(LibraryDatabase& db, QString coverCacheDir, QObject* parent = nullptr);

    void scanFolderAsync(const QString& rootFolder);
    bool isScanning() const { return m_scanning.load(); }

    // Detect multi-disc subfolder names ("CD1", "Disc 2", "Disk 01", etc.) and resolve parent album folder.
    static bool detectDiscSubfolder(const QString& folderPath,
                                    const QString& rootFolder,
                                    QString& outParentFolder,
                                    int& outDiscNumber);

signals:
    void scanStarted(const QString& folder);
    void scanProgress(int scannedFiles, const QString& currentAlbum);
    void scanFinished(int albumCount, int trackCount);

private:
    LibraryDatabase& m_db;
    QString m_coverCacheDir;
    std::atomic<bool> m_scanning{false};
};

} // namespace core
