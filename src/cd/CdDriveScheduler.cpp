#include "CdDriveScheduler.h"

#include <chrono>
#include <thread>

namespace cd {

CdDriveScheduler::~CdDriveScheduler() {
    closeDrive();
}

bool CdDriveScheduler::openDrive(const QString& driveLetter) {
    std::lock_guard<std::mutex> lock(m_ioMutex);
    const QString norm = CdDriveReader::normalizeDriveLetter(driveLetter);
    if (m_reader.isOpen() && m_reader.driveLetter() == norm) {
        return true;
    }
    return m_reader.open(norm);
}

void CdDriveScheduler::closeDrive() {
    std::lock_guard<std::mutex> lock(m_ioMutex);
    m_reader.close();
}

bool CdDriveScheduler::isOpen() const {
    std::lock_guard<std::mutex> lock(m_ioMutex);
    return m_reader.isOpen();
}

QString CdDriveScheduler::driveLetter() const {
    std::lock_guard<std::mutex> lock(m_ioMutex);
    return m_reader.driveLetter();
}

bool CdDriveScheduler::checkMediaPresent() {
    std::lock_guard<std::mutex> lock(m_ioMutex);
    if (!m_reader.isOpen()) {
        return false;
    }
    return m_reader.checkMediaPresent();
}

bool CdDriveScheduler::readToc(CdToc& outToc, QString* errorOut) {
    std::lock_guard<std::mutex> lock(m_ioMutex);
    if (!m_reader.isOpen()) {
        if (errorOut) *errorOut = QStringLiteral("光驱未打开");
        return false;
    }
    return m_reader.readToc(outToc, errorOut);
}

bool CdDriveScheduler::ejectMedia() {
    std::lock_guard<std::mutex> lock(m_ioMutex);
    if (!m_reader.isOpen()) {
        return false;
    }
    const bool ok = m_reader.ejectMedia();
    m_reader.close();
    return ok;
}

bool CdDriveScheduler::readForPlayback(std::uint32_t startLba,
                                       std::uint32_t sectorCount,
                                       std::uint8_t* outBuffer,
                                       std::uint32_t* winErrorOut) {
    bool ok = false;
    {
        std::lock_guard<std::mutex> lock(m_ioMutex);
        if (!m_reader.isOpen()) {
            return false;
        }
        ok = m_reader.readRawSectors(startLba, sectorCount, outBuffer, winErrorOut);
    }

    if (ok && outBuffer != nullptr && sectorCount > 0) {
        std::lock_guard<std::mutex> tapLock(m_tapMutex);
        if (m_sectorTap != nullptr) {
            m_sectorTap->onSectorsRead(startLba, sectorCount, outBuffer);
        }
    }
    return ok;
}

bool CdDriveScheduler::readForRip(std::uint32_t startLba,
                                  std::uint32_t sectorCount,
                                  std::uint8_t* outBuffer,
                                  std::uint32_t* winErrorOut,
                                  const std::atomic<bool>& cancelFlag) {
    // Playback-first waterline arbitration:
    // Yield to real-time playback whenever its ring buffer drops below 2000 ms.
    int waitedMs = 0;
    while (!cancelFlag.load(std::memory_order_acquire) &&
           m_playbackActive.load(std::memory_order_acquire) &&
           m_playbackBufferMs.load(std::memory_order_relaxed) < 2000 &&
           waitedMs < 400) {
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        waitedMs += 15;
    }

    if (cancelFlag.load(std::memory_order_acquire)) {
        return false;
    }

    std::lock_guard<std::mutex> lock(m_ioMutex);
    if (!m_reader.isOpen()) {
        return false;
    }
    return m_reader.readRawSectors(startLba, sectorCount, outBuffer, winErrorOut);
}

void CdDriveScheduler::setSectorTap(ISectorTap* tap) {
    std::lock_guard<std::mutex> lock(m_tapMutex);
    m_sectorTap = tap;
}

} // namespace cd
