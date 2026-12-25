#pragma once

#include "cd/CdTypes.h"

#include <QString>
#include <QVector>

#include <cstdint>

namespace cd {

struct RawTrackEntry {
    int trackNumber = 0;         // 1..99 or 0xAA for lead-out
    bool isData = false;
    std::uint32_t offsetFrames = 0; // MSF converted to absolute frames (LBA + 150)
};

// Direct Win32 optical drive IOCTL reader (zero admin/UAC requirement, zero external DDK headers).
class CdDriveReader {
public:
    CdDriveReader() = default;
    ~CdDriveReader();

    CdDriveReader(const CdDriveReader&) = delete;
    CdDriveReader& operator=(const CdDriveReader&) = delete;

    // Enumerate all optical drives (DRIVE_CDROM) with model name and media-loaded probe.
    static QVector<CdDriveInfo> enumerateDrives();
    static QString queryDriveModel(const QString& driveLetter);
    static QString normalizeDriveLetter(const QString& driveLetter);
    static QString toDevicePath(const QString& driveLetter);

    bool open(const QString& driveLetter);
    void close();
    bool isOpen() const;
    QString driveLetter() const { return m_driveLetter; }

    // Non-blocking check whether a disc is currently present in the drive.
    bool checkMediaPresent() const;

    // Read Audio CD TOC, filter data tracks, apply Enhanced CD (CD-Extra) 11400-sector lead-out correction,
    // and compute the standard MusicBrainz DiscID.
    bool readToc(CdToc& outToc, QString* errorOut = nullptr) const;

    // Raw 2352-byte CDDA sector read (IOCTL_CDROM_RAW_READ, DiskOffset = LBA * 2048LL).
    bool readRawSectors(std::uint32_t startLba,
                        std::uint32_t sectorCount,
                        std::uint8_t* outBuffer,
                        std::uint32_t* winErrorOut = nullptr) const;

    // Safely eject optical tray via IOCTL_STORAGE_EJECT_MEDIA.
    bool ejectMedia() const;

    // Pure algorithmic helpers (public for deterministic unit testing):
    // Build validated Audio CD TOC from raw track entries and optional multi-session first track of last session.
    static bool buildTocFromRawEntries(const QVector<RawTrackEntry>& rawEntries,
                                       int lastSessionFirstTrack,
                                       bool hasMultiSession,
                                       CdToc& outToc,
                                       QString* errorOut = nullptr);

    // Strict libdiscid-compliant MusicBrainz DiscID:
    // 804-byte uppercase ASCII hex payload -> SHA-1 -> URL-safe Base64 ('+'->'.', '/'->'_', '='->'-').
    static QString computeMusicBrainzDiscId(int firstTrack,
                                            int lastTrack,
                                            std::uint32_t leadOutOffsetFrames,
                                            const QVector<std::uint32_t>& trackOffsetsFrames);
    static QString computeMusicBrainzDiscId(const CdToc& toc);

private:
    void* m_handle = nullptr; // HANDLE (INVALID_HANDLE_VALUE represented as nullptr)
    QString m_driveLetter;
    QString m_modelName;
};

} // namespace cd
