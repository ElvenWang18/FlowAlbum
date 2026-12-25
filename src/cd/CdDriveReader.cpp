#include "CdDriveReader.h"

#include <QCryptographicHash>
#include <QRegularExpression>

#include <algorithm>
#include <cstdio>
#include <cstring>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace cd {

// =============================================================================
// Self-contained Win32 WDK CDROM / Storage IOCTL ABI (zero <ddk/ntddcdrm.h> dep)
// =============================================================================
namespace {

#ifdef _WIN32

constexpr DWORD kIoctlCdromReadToc          = 0x00024000u; // CTL_CODE(0x02, 0x0000, METHOD_BUFFERED,   FILE_READ_ACCESS)
constexpr DWORD kIoctlCdromGetLastSession   = 0x00024038u; // CTL_CODE(0x02, 0x000E, METHOD_BUFFERED,   FILE_READ_ACCESS)
constexpr DWORD kIoctlCdromRawRead          = 0x0002403Eu; // CTL_CODE(0x02, 0x000F, METHOD_OUT_DIRECT, FILE_READ_ACCESS)
constexpr DWORD kIoctlStorageCheckVerify2   = 0x002D0800u; // CTL_CODE(0x2D, 0x0200, METHOD_BUFFERED,   FILE_ANY_ACCESS)
constexpr DWORD kIoctlStorageEjectMedia     = 0x002D4808u; // CTL_CODE(0x2D, 0x0202, METHOD_BUFFERED,   FILE_READ_ACCESS)
constexpr DWORD kIoctlStorageQueryProperty  = 0x002D1400u; // CTL_CODE(0x2D, 0x0500, METHOD_BUFFERED,   FILE_ANY_ACCESS)

constexpr ULONG kTrackModeCdda = 2u; // CDDA raw 2352-byte audio sectors

#pragma pack(push, 1)
struct RawTrackDataAbi {
    std::uint8_t reserved;
    std::uint8_t controlAdr; // low nibble = Control (bit 2 => data), high nibble = ADR
    std::uint8_t trackNumber;
    std::uint8_t reserved1;
    std::uint8_t address[4]; // [0]=0, [1]=M, [2]=S, [3]=F
};

struct RawCdromTocAbi {
    std::uint8_t length[2];
    std::uint8_t firstTrack;
    std::uint8_t lastTrack;
    RawTrackDataAbi trackData[100];
};

struct RawCdromTocSessionDataAbi {
    std::uint8_t length[2];
    std::uint8_t firstCompleteSession;
    std::uint8_t lastCompleteSession;
    RawTrackDataAbi trackData[1];
};
#pragma pack(pop)

struct RawReadInfoAbi {
    LARGE_INTEGER diskOffset;
    ULONG sectorCount;
    ULONG trackMode;
};

struct StoragePropertyQueryAbi {
    DWORD propertyId;
    DWORD queryType;
    BYTE additionalParameters[1];
};

struct StorageDeviceDescriptorAbi {
    DWORD version;
    DWORD size;
    BYTE deviceType;
    BYTE deviceTypeModifier;
    BOOLEAN removableMedia;
    BOOLEAN commandQueueing;
    DWORD vendorIdOffset;
    DWORD productIdOffset;
    DWORD productRevisionOffset;
    DWORD serialNumberOffset;
    DWORD busType;
    DWORD rawPropertiesLength;
    BYTE rawDeviceProperties[1];
};

static_assert(sizeof(RawTrackDataAbi) == 8, "TRACK_DATA ABI mismatch");
static_assert(sizeof(RawCdromTocAbi) == 804, "CDROM_TOC ABI mismatch");
static_assert(sizeof(RawCdromTocSessionDataAbi) == 12, "CDROM_TOC_SESSION_DATA ABI mismatch");
static_assert(sizeof(RawReadInfoAbi) == 16, "RAW_READ_INFO ABI mismatch");

std::uint32_t msfToFrames(const std::uint8_t addr[4]) noexcept {
    return (static_cast<std::uint32_t>(addr[1]) * 60u + static_cast<std::uint32_t>(addr[2])) * 75u
           + static_cast<std::uint32_t>(addr[3]);
}

QString readTrimmedAsciiOffset(const std::uint8_t* base, DWORD totalSize, DWORD offset) {
    if (offset == 0 || offset >= totalSize) {
        return {};
    }
    const char* ptr = reinterpret_cast<const char*>(base + offset);
    const DWORD maxLen = totalSize - offset;
    DWORD len = 0;
    while (len < maxLen && ptr[len] != '\0') {
        ++len;
    }
    return QString::fromLatin1(ptr, static_cast<int>(len)).trimmed();
}

QString queryModelFromHandle(HANDLE h) {
    if (h == INVALID_HANDLE_VALUE || h == nullptr) {
        return {};
    }
    StoragePropertyQueryAbi query{};
    query.propertyId = 0; // StorageDeviceProperty
    query.queryType = 0;  // PropertyStandardQuery

    std::uint8_t buf[1024]{};
    DWORD returned = 0;
    if (!DeviceIoControl(h,
                         kIoctlStorageQueryProperty,
                         &query,
                         sizeof(query),
                         buf,
                         sizeof(buf),
                         &returned,
                         nullptr)) {
        return {};
    }
    if (returned < sizeof(StorageDeviceDescriptorAbi)) {
        return {};
    }
    const auto* desc = reinterpret_cast<const StorageDeviceDescriptorAbi*>(buf);
    const QString vendor = readTrimmedAsciiOffset(buf, returned, desc->vendorIdOffset);
    const QString product = readTrimmedAsciiOffset(buf, returned, desc->productIdOffset);
    QString combined = (vendor + QLatin1Char(' ') + product).simplified();
    return combined;
}

#endif // _WIN32

bool isWindowsReservedDeviceName(const QString& baseUpper) {
    static const QStringList kReserved = {
        QStringLiteral("CON"), QStringLiteral("PRN"), QStringLiteral("AUX"), QStringLiteral("NUL"),
        QStringLiteral("COM1"), QStringLiteral("COM2"), QStringLiteral("COM3"), QStringLiteral("COM4"),
        QStringLiteral("COM5"), QStringLiteral("COM6"), QStringLiteral("COM7"), QStringLiteral("COM8"),
        QStringLiteral("COM9"),
        QStringLiteral("LPT1"), QStringLiteral("LPT2"), QStringLiteral("LPT3"), QStringLiteral("LPT4"),
        QStringLiteral("LPT5"), QStringLiteral("LPT6"), QStringLiteral("LPT7"), QStringLiteral("LPT8"),
        QStringLiteral("LPT9")
    };
    return kReserved.contains(baseUpper);
}

} // namespace

QString sanitizeWindowsPathSegment(const QString& raw, const QString& fallback) {
    QString out;
    out.reserve(raw.size());
    for (const QChar ch : raw) {
        const ushort code = ch.unicode();
        if (code < 0x20 || ch == QLatin1Char('<') || ch == QLatin1Char('>') ||
            ch == QLatin1Char(':') || ch == QLatin1Char('"') || ch == QLatin1Char('/') ||
            ch == QLatin1Char('\\') || ch == QLatin1Char('|') || ch == QLatin1Char('?') ||
            ch == QLatin1Char('*')) {
            out.append(QLatin1Char('_'));
        } else {
            out.append(ch);
        }
    }

    // Collapse repeated spaces and trim trailing dots/spaces (invalid on NTFS)
    out = out.simplified();
    while (!out.isEmpty() && (out.endsWith(QLatin1Char('.')) || out.endsWith(QLatin1Char(' ')))) {
        out.chop(1);
    }
    while (!out.isEmpty() && out.startsWith(QLatin1Char('.'))) {
        out.remove(0, 1);
    }
    out = out.trimmed();

    if (out.isEmpty()) {
        out = fallback;
    }

    // Check reserved Windows device names (even before an extension dot)
    const int dotPos = out.indexOf(QLatin1Char('.'));
    const QString stemUpper = (dotPos > 0 ? out.left(dotPos) : out).toUpper();
    if (isWindowsReservedDeviceName(stemUpper)) {
        out.prepend(QLatin1Char('_'));
    }

    if (out.size() > 110) {
        out = out.left(110).trimmed();
        while (!out.isEmpty() && (out.endsWith(QLatin1Char('.')) || out.endsWith(QLatin1Char(' ')))) {
            out.chop(1);
        }
    }
    return out.isEmpty() ? fallback : out;
}

CdDriveReader::~CdDriveReader() {
    close();
}

QString CdDriveReader::normalizeDriveLetter(const QString& driveLetter) {
    QString s = driveLetter.trimmed().toUpper();
    if (s.startsWith(QStringLiteral("\\\\.\\"))) {
        s = s.mid(4);
    }
    if (s.endsWith(QLatin1Char('\\')) || s.endsWith(QLatin1Char('/'))) {
        s.chop(1);
    }
    if (s.size() == 1 && s[0].isLetter()) {
        s.append(QLatin1Char(':'));
    }
    if (s.size() == 2 && s[0].isLetter() && s[1] == QLatin1Char(':')) {
        return s;
    }
    return {};
}

QString CdDriveReader::toDevicePath(const QString& driveLetter) {
    const QString norm = normalizeDriveLetter(driveLetter);
    if (norm.isEmpty()) {
        return {};
    }
    return QStringLiteral("\\\\.\\") + norm;
}

QVector<CdDriveInfo> CdDriveReader::enumerateDrives() {
    QVector<CdDriveInfo> drives;
#ifdef _WIN32
    const DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if ((mask & (1u << i)) == 0) {
            continue;
        }
        wchar_t rootPath[4] = {static_cast<wchar_t>(L'A' + i), L':', L'\\', L'\0'};
        if (GetDriveTypeW(rootPath) != DRIVE_CDROM) {
            continue;
        }
        CdDriveInfo info;
        info.driveLetter = QString(QLatin1Char('A' + i)) + QLatin1Char(':');
        info.devicePath = toDevicePath(info.driveLetter);

        CdDriveReader probe;
        if (probe.open(info.driveLetter)) {
            info.modelName = probe.m_modelName;
            info.hasDisc = probe.checkMediaPresent();
            probe.close();
        }
        if (info.modelName.isEmpty()) {
            info.modelName = QStringLiteral("光驱 %1").arg(info.driveLetter);
        }
        drives.push_back(std::move(info));
    }
#endif
    return drives;
}

QString CdDriveReader::queryDriveModel(const QString& driveLetter) {
    CdDriveReader probe;
    if (probe.open(driveLetter) && !probe.m_modelName.isEmpty()) {
        return probe.m_modelName;
    }
    const QString norm = normalizeDriveLetter(driveLetter);
    return norm.isEmpty() ? QStringLiteral("光驱") : QStringLiteral("光驱 %1").arg(norm);
}

bool CdDriveReader::open(const QString& driveLetter) {
    close();
    const QString norm = normalizeDriveLetter(driveLetter);
    if (norm.isEmpty()) {
        return false;
    }
#ifdef _WIN32
    const std::wstring devPath = toDevicePath(norm).toStdWString();
    // Standard non-elevated read handle: GENERIC_READ + shared read/write
    HANDLE h = CreateFileW(devPath.c_str(),
                           GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr,
                           OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL,
                           nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    m_handle = static_cast<void*>(h);
    m_driveLetter = norm;
    m_modelName = queryModelFromHandle(h);
    if (m_modelName.isEmpty()) {
        m_modelName = QStringLiteral("光驱 %1").arg(norm);
    }
    return true;
#else
    return false;
#endif
}

void CdDriveReader::close() {
#ifdef _WIN32
    if (m_handle != nullptr) {
        CloseHandle(static_cast<HANDLE>(m_handle));
        m_handle = nullptr;
    }
#endif
    m_driveLetter.clear();
    m_modelName.clear();
}

bool CdDriveReader::isOpen() const {
    return m_handle != nullptr;
}

bool CdDriveReader::checkMediaPresent() const {
#ifdef _WIN32
    if (m_handle == nullptr) {
        return false;
    }
    DWORD bytesReturned = 0;
    const BOOL ok = DeviceIoControl(static_cast<HANDLE>(m_handle),
                                    kIoctlStorageCheckVerify2,
                                    nullptr,
                                    0,
                                    nullptr,
                                    0,
                                    &bytesReturned,
                                    nullptr);
    return ok != FALSE;
#else
    return false;
#endif
}

bool CdDriveReader::buildTocFromRawEntries(const QVector<RawTrackEntry>& rawEntries,
                                           int lastSessionFirstTrack,
                                           bool hasMultiSession,
                                           CdToc& outToc,
                                           QString* errorOut) {
    outToc.tracks.clear();
    outToc.isEnhancedCd = false;
    outToc.firstTrack = 1;
    outToc.lastTrack = 0;
    outToc.leadOutLba = 0;
    outToc.discId.clear();

    if (rawEntries.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("光盘 TOC 为空");
        return false;
    }

    std::uint32_t rawLeadOutOffset = 0;
    bool hasLeadOut = false;
    QVector<RawTrackEntry> tracks;
    tracks.reserve(rawEntries.size());
    for (const auto& e : rawEntries) {
        if (e.trackNumber == 0xAA) {
            rawLeadOutOffset = e.offsetFrames;
            hasLeadOut = true;
        } else if (e.trackNumber >= 1 && e.trackNumber <= 99) {
            tracks.push_back(e);
        }
    }

    if (tracks.isEmpty() || !hasLeadOut) {
        if (errorOut) *errorOut = QStringLiteral("未检测到有效音轨或 Lead-out");
        return false;
    }

    std::sort(tracks.begin(), tracks.end(), [](const RawTrackEntry& a, const RawTrackEntry& b) {
        return a.trackNumber < b.trackNumber;
    });

    // Identify trailing data track / Enhanced CD (CD-Extra) second session
    int firstTrailingDataIdx = -1;
    for (int i = 0; i < tracks.size(); ++i) {
        if (tracks[i].isData) {
            // If we already saw audio tracks, this is a trailing data track (CD-Extra / Mixed)
            if (i > 0) {
                firstTrailingDataIdx = i;
                break;
            }
        }
    }

    int lastSessionDataIdx = -1;
    if (hasMultiSession && lastSessionFirstTrack > 1) {
        for (int i = 0; i < tracks.size(); ++i) {
            if (tracks[i].trackNumber == lastSessionFirstTrack && tracks[i].isData) {
                lastSessionDataIdx = i;
                break;
            }
        }
    }

    const int cutIdx = (lastSessionDataIdx >= 0) ? lastSessionDataIdx : firstTrailingDataIdx;
    const bool isEnhanced = (lastSessionDataIdx >= 0) ||
                            (firstTrailingDataIdx > 0 && hasMultiSession);

    QVector<RawTrackEntry> audioTracks;
    const int limit = (cutIdx >= 0) ? cutIdx : static_cast<int>(tracks.size());
    for (int i = 0; i < limit; ++i) {
        if (!tracks[i].isData) {
            audioTracks.push_back(tracks[i]);
        }
    }

    if (audioTracks.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("该光盘不包含音频轨（可能为纯数据盘）");
        return false;
    }

    std::uint32_t effectiveLeadOutOffset = rawLeadOutOffset;
    if (cutIdx >= 0) {
        const std::uint32_t dataStartOffset = tracks[cutIdx].offsetFrames;
        if (isEnhanced) {
            outToc.isEnhancedCd = true;
            if (dataStartOffset > kEnhancedCdLeadoutGapSectors + kCdPreGapSectors) {
                effectiveLeadOutOffset = dataStartOffset - kEnhancedCdLeadoutGapSectors;
            } else {
                effectiveLeadOutOffset = dataStartOffset;
            }
        } else {
            effectiveLeadOutOffset = dataStartOffset;
        }
    }

    if (effectiveLeadOutOffset < kCdPreGapSectors) {
        if (errorOut) *errorOut = QStringLiteral("Lead-out 扇区偏移无效");
        return false;
    }

    outToc.firstTrack = audioTracks.first().trackNumber;
    outToc.lastTrack = audioTracks.last().trackNumber;
    outToc.leadOutLba = effectiveLeadOutOffset - kCdPreGapSectors;

    outToc.tracks.reserve(audioTracks.size());
    for (int i = 0; i < audioTracks.size(); ++i) {
        const auto& cur = audioTracks[i];
        const std::uint32_t nextOffset = (i + 1 < audioTracks.size())
                                             ? audioTracks[i + 1].offsetFrames
                                             : effectiveLeadOutOffset;
        const std::uint32_t curLba = (cur.offsetFrames >= kCdPreGapSectors)
                                         ? (cur.offsetFrames - kCdPreGapSectors)
                                         : 0u;
        const std::uint32_t endLba = (nextOffset >= kCdPreGapSectors)
                                         ? (nextOffset - kCdPreGapSectors)
                                         : curLba;
        const std::uint32_t lenSectors = (endLba > curLba) ? (endLba - curLba) : 0u;

        CdTrackToc t;
        t.trackNumber = cur.trackNumber;
        t.startLba = curLba;
        t.lengthSectors = lenSectors;
        t.endLba = curLba + lenSectors;
        t.durationMs = (static_cast<std::int64_t>(lenSectors) * 1000LL) / kCdSectorsPerSecond;
        t.isAudio = true;
        outToc.tracks.push_back(t);
    }

    outToc.discId = computeMusicBrainzDiscId(outToc);
    return outToc.isValid();
}

bool CdDriveReader::readToc(CdToc& outToc, QString* errorOut) const {
#ifdef _WIN32
    if (m_handle == nullptr) {
        if (errorOut) *errorOut = QStringLiteral("光驱句柄未打开");
        return false;
    }

    RawCdromTocAbi rawToc{};
    DWORD bytesReturned = 0;
    if (!DeviceIoControl(static_cast<HANDLE>(m_handle),
                         kIoctlCdromReadToc,
                         nullptr,
                         0,
                         &rawToc,
                         sizeof(rawToc),
                         &bytesReturned,
                         nullptr)) {
        if (errorOut) {
            *errorOut = QStringLiteral("读取光盘目录失败 (Win32 Error %1)").arg(GetLastError());
        }
        return false;
    }

    if (bytesReturned < 4) {
        if (errorOut) *errorOut = QStringLiteral("TOC 数据长度异常");
        return false;
    }

    const int tocDataBytes = (static_cast<int>(rawToc.length[0]) << 8) | static_cast<int>(rawToc.length[1]);
    const int entryBytes = std::min<int>(std::max(0, tocDataBytes - 2), static_cast<int>(bytesReturned) - 4);
    const int entryCount = std::min(100, entryBytes / static_cast<int>(sizeof(RawTrackDataAbi)));

    QVector<RawTrackEntry> entries;
    entries.reserve(entryCount);
    for (int i = 0; i < entryCount; ++i) {
        const auto& td = rawToc.trackData[i];
        RawTrackEntry entry;
        entry.trackNumber = td.trackNumber;
        entry.isData = ((td.controlAdr & 0x04u) != 0);
        entry.offsetFrames = msfToFrames(td.address);
        entries.push_back(entry);
    }

    // Probe multi-session info to handle Enhanced CD (CD-Extra) correctly
    bool hasMultiSession = false;
    int lastSessionFirstTrack = 0;
    RawCdromTocSessionDataAbi sessionData{};
    DWORD sessionBytes = 0;
    if (DeviceIoControl(static_cast<HANDLE>(m_handle),
                        kIoctlCdromGetLastSession,
                        nullptr,
                        0,
                        &sessionData,
                        sizeof(sessionData),
                        &sessionBytes,
                        nullptr) &&
        sessionBytes >= sizeof(RawCdromTocSessionDataAbi)) {
        if (sessionData.lastCompleteSession > sessionData.firstCompleteSession) {
            hasMultiSession = true;
            lastSessionFirstTrack = sessionData.trackData[0].trackNumber;
        }
    }

    outToc.driveLetter = m_driveLetter;
    outToc.modelName = m_modelName;
    if (!buildTocFromRawEntries(entries, lastSessionFirstTrack, hasMultiSession, outToc, errorOut)) {
        return false;
    }
    outToc.driveLetter = m_driveLetter;
    outToc.modelName = m_modelName;
    return true;
#else
    if (errorOut) *errorOut = QStringLiteral("当前平台不支持 Win32 CDDA 读取");
    return false;
#endif
}

bool CdDriveReader::readRawSectors(std::uint32_t startLba,
                                   std::uint32_t sectorCount,
                                   std::uint8_t* outBuffer,
                                   std::uint32_t* winErrorOut) const {
    if (winErrorOut) *winErrorOut = 0;
#ifdef _WIN32
    if (m_handle == nullptr || outBuffer == nullptr || sectorCount == 0) {
        return false;
    }

    RawReadInfoAbi info{};
    info.diskOffset.QuadPart = static_cast<LONGLONG>(startLba) * 2048LL;
    info.sectorCount = static_cast<ULONG>(sectorCount);
    info.trackMode = kTrackModeCdda;

    const DWORD outBytes = static_cast<DWORD>(sectorCount * kCdSectorBytes);
    DWORD returned = 0;
    if (!DeviceIoControl(static_cast<HANDLE>(m_handle),
                         kIoctlCdromRawRead,
                         &info,
                         sizeof(info),
                         outBuffer,
                         outBytes,
                         &returned,
                         nullptr)) {
        if (winErrorOut) *winErrorOut = GetLastError();
        return false;
    }
    return returned == outBytes;
#else
    (void)startLba;
    (void)sectorCount;
    (void)outBuffer;
    return false;
#endif
}

bool CdDriveReader::ejectMedia() const {
#ifdef _WIN32
    if (m_handle == nullptr) {
        return false;
    }
    DWORD bytesReturned = 0;
    return DeviceIoControl(static_cast<HANDLE>(m_handle),
                           kIoctlStorageEjectMedia,
                           nullptr,
                           0,
                           nullptr,
                           0,
                           &bytesReturned,
                           nullptr) != FALSE;
#else
    return false;
#endif
}

QString CdDriveReader::computeMusicBrainzDiscId(int firstTrack,
                                                int lastTrack,
                                                std::uint32_t leadOutOffsetFrames,
                                                const QVector<std::uint32_t>& trackOffsetsFrames) {
    if (firstTrack < 1 || lastTrack < firstTrack || lastTrack > 99) {
        return {};
    }

    // Strict libdiscid 804-byte uppercase ASCII hex payload:
    //  2 bytes: first track (%02X)
    //  2 bytes: last track  (%02X)
    //  8 bytes: lead-out offset (%08X)
    // 99*8 = 792 bytes: track 1..99 offsets (%08X), 00000000 for unused tracks
    QByteArray payload;
    payload.reserve(804);

    char tmp[16]{};
    std::snprintf(tmp, sizeof(tmp), "%02X%02X%08X",
                  static_cast<unsigned>(firstTrack & 0xFF),
                  static_cast<unsigned>(lastTrack & 0xFF),
                  static_cast<unsigned>(leadOutOffsetFrames));
    payload.append(tmp, 12);

    for (int track = 1; track <= 99; ++track) {
        std::uint32_t offset = 0;
        if (track >= firstTrack && track <= lastTrack) {
            const int idx = track - firstTrack;
            if (idx >= 0 && idx < trackOffsetsFrames.size()) {
                offset = trackOffsetsFrames[idx];
            }
        }
        std::snprintf(tmp, sizeof(tmp), "%08X", static_cast<unsigned>(offset));
        payload.append(tmp, 8);
    }

    if (payload.size() != 804) {
        return {};
    }

    const QByteArray sha1 = QCryptographicHash::hash(payload, QCryptographicHash::Sha1);
    QByteArray b64 = sha1.toBase64();
    b64.replace('+', '.');
    b64.replace('/', '_');
    b64.replace('=', '-');
    return QString::fromLatin1(b64);
}

QString CdDriveReader::computeMusicBrainzDiscId(const CdToc& toc) {
    if (toc.tracks.isEmpty()) {
        return {};
    }
    const int first = toc.firstTrack;
    const int last = toc.lastTrack;
    QVector<std::uint32_t> offsets(last - first + 1, 0u);
    for (const auto& t : toc.tracks) {
        const int idx = t.trackNumber - first;
        if (idx >= 0 && idx < offsets.size()) {
            offsets[idx] = t.startLba + kCdPreGapSectors;
        }
    }
    return computeMusicBrainzDiscId(first, last, toc.leadOutLba + kCdPreGapSectors, offsets);
}

} // namespace cd
