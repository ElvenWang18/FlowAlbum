#include "CdDriveMonitor.h"

#include "CdDriveReader.h"

#include <QCoreApplication>
#include <QMetaObject>
#include <QtConcurrent/QtConcurrent>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbt.h>
#endif

namespace cd {

namespace {

#ifdef _WIN32
QString firstDriveFromUnitMask(DWORD unitMask) {
    for (int i = 0; i < 26; ++i) {
        if (unitMask & (1u << i)) {
            return QString(QLatin1Char('A' + i)) + QLatin1Char(':');
        }
    }
    return {};
}
#endif

} // namespace

CdDriveMonitor::CdDriveMonitor(std::shared_ptr<CdDriveScheduler> scheduler, QObject* parent)
    : QObject(parent)
    , m_scheduler(std::move(scheduler)) {
    qRegisterMetaType<cd::CdDriveInfo>("cd::CdDriveInfo");
    qRegisterMetaType<cd::CdToc>("cd::CdToc");
    qRegisterMetaType<cd::CdMetadata>("cd::CdMetadata");

    m_fallbackTimer.setInterval(2500);
    connect(&m_fallbackTimer, &QTimer::timeout, this, [this]() {
        runProbeAsync({}, false);
    });

    m_retryTimer.setInterval(600);
    connect(&m_retryTimer, &QTimer::timeout, this, [this]() {
        if (m_retryRemaining <= 0) {
            m_retryTimer.stop();
            return;
        }
        --m_retryRemaining;
        runProbeAsync(m_retryHintDrive, true);
    });
}

CdDriveMonitor::~CdDriveMonitor() {
    stop();
}

void CdDriveMonitor::start() {
    if (m_started) {
        return;
    }
    m_started = true;
    if (auto* app = QCoreApplication::instance()) {
        app->installNativeEventFilter(this);
        m_filterInstalled = true;
    }
    m_fallbackTimer.start();
    // Immediate startup probe so an already-loaded Audio CD appears right away
    QTimer::singleShot(180, this, [this]() {
        if (m_started) {
            runProbeAsync({}, false);
        }
    });
}

void CdDriveMonitor::stop() {
    m_started = false;
    m_fallbackTimer.stop();
    m_retryTimer.stop();
    m_retryRemaining = 0;
    if (m_filterInstalled) {
        if (auto* app = QCoreApplication::instance()) {
            app->removeNativeEventFilter(this);
        }
        m_filterInstalled = false;
    }
}

void CdDriveMonitor::probeNow(const QString& hintDrive) {
    if (!m_started) {
        return;
    }
    runProbeAsync(hintDrive, false);
}

void CdDriveMonitor::scheduleBackoffRetries(const QString& hintDrive) {
    m_retryHintDrive = hintDrive;
    m_retryRemaining = 8; // 600 ms x 8 = 4.8 s USB drive spin-up window
    if (!m_retryTimer.isActive()) {
        m_retryTimer.start();
    }
    runProbeAsync(hintDrive, true);
}

bool CdDriveMonitor::nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) {
    (void)result;
#ifdef _WIN32
    if (!m_started || (eventType != "windows_generic_MSG" && eventType != "windows_dispatcher_MSG")) {
        return false;
    }
    auto* msg = static_cast<MSG*>(message);
    if (!msg || msg->message != WM_DEVICECHANGE) {
        return false;
    }

    const WPARAM evt = msg->wParam;
    if (evt == DBT_DEVICEARRIVAL || evt == DBT_DEVICEREMOVECOMPLETE || evt == DBT_DEVNODES_CHANGED) {
        QString hintDrive;
        if (msg->lParam != 0) {
            const auto* hdr = reinterpret_cast<const DEV_BROADCAST_HDR*>(msg->lParam);
            if (hdr->dbch_devicetype == DBT_DEVTYP_VOLUME) {
                const auto* vol = reinterpret_cast<const DEV_BROADCAST_VOLUME*>(msg->lParam);
                hintDrive = firstDriveFromUnitMask(vol->dbcv_unitmask);
            }
        }

        const bool isArrival = (evt == DBT_DEVICEARRIVAL || evt == DBT_DEVNODES_CHANGED);
        QMetaObject::invokeMethod(this, [this, hintDrive, isArrival]() {
            if (!m_started) return;
            if (isArrival) {
                scheduleBackoffRetries(hintDrive);
            } else {
                runProbeAsync(hintDrive, false);
            }
        }, Qt::QueuedConnection);
    }
#else
    (void)eventType;
    (void)message;
#endif
    return false;
}

void CdDriveMonitor::runProbeAsync(const QString& hintDrive, bool isRetryAttempt) {
    if (!m_started || m_probeInFlight.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

    const QString prevDrive = m_activeDrive;
    const QString prevDiscId = m_activeDiscId;
    auto scheduler = m_scheduler;

    (void)QtConcurrent::run([this, scheduler, prevDrive, prevDiscId, hintDrive, isRetryAttempt]() {
        struct ProbeResult {
            QVector<CdDriveInfo> drives;
            bool hasAudioDisc = false;
            CdToc toc;
            bool skipTocRead = false;
        } res;

        // If we already have an active disc and playback/ripping is running, do only a fast non-intrusive
        // media-present check through the scheduler so we never stall the optical pickup.
        if (!prevDrive.isEmpty() && !prevDiscId.isEmpty() && scheduler &&
            (scheduler->isPlaybackActive() || scheduler->isRipActive())) {
            if (scheduler->checkMediaPresent()) {
                res.skipTocRead = true;
                res.hasAudioDisc = true;
            }
        }

        if (!res.skipTocRead) {
            res.drives = CdDriveReader::enumerateDrives();

            // Prefer hintDrive if present, then prevDrive, then first loaded drive
            auto tryDrive = [&](const QString& letter) -> bool {
                if (letter.isEmpty()) return false;
                if (scheduler && scheduler->openDrive(letter)) {
                    if (scheduler->checkMediaPresent()) {
                        CdToc toc;
                        if (scheduler->readToc(toc) && toc.isValid()) {
                            res.hasAudioDisc = true;
                            res.toc = std::move(toc);
                            return true;
                        }
                    }
                }
                return false;
            };

            bool found = false;
            if (!hintDrive.isEmpty()) {
                for (const auto& d : res.drives) {
                    if (d.driveLetter.compare(hintDrive, Qt::CaseInsensitive) == 0 && d.hasDisc) {
                        found = tryDrive(d.driveLetter);
                        break;
                    }
                }
            }
            if (!found && !prevDrive.isEmpty()) {
                for (const auto& d : res.drives) {
                    if (d.driveLetter.compare(prevDrive, Qt::CaseInsensitive) == 0 && d.hasDisc) {
                        found = tryDrive(d.driveLetter);
                        break;
                    }
                }
            }
            if (!found) {
                for (const auto& d : res.drives) {
                    if (d.hasDisc && tryDrive(d.driveLetter)) {
                        found = true;
                        break;
                    }
                }
            }
            if (!found && scheduler && !scheduler->isPlaybackActive() && !scheduler->isRipActive()) {
                scheduler->closeDrive();
            }
        }

        QMetaObject::invokeMethod(this, [this, res = std::move(res), isRetryAttempt]() {
            m_probeInFlight.store(false, std::memory_order_release);
            if (!m_started) {
                return;
            }
            if (!res.skipTocRead) {
                emit drivesUpdated(res.drives);
            }
            if (res.skipTocRead) {
                return;
            }

            if (res.hasAudioDisc && res.toc.isValid()) {
                // Disc ready: stop backoff retries immediately
                if (isRetryAttempt) {
                    m_retryTimer.stop();
                    m_retryRemaining = 0;
                }
                const bool changed = (m_activeDrive != res.toc.driveLetter || m_activeDiscId != res.toc.discId);
                m_activeDrive = res.toc.driveLetter;
                m_activeDiscId = res.toc.discId;
                if (changed) {
                    emit discInserted(res.toc);
                }
            } else {
                if (!m_activeDrive.isEmpty() || !m_activeDiscId.isEmpty()) {
                    const QString removedDrive = m_activeDrive;
                    m_activeDrive.clear();
                    m_activeDiscId.clear();
                    emit discRemoved(removedDrive);
                }
            }
        }, Qt::QueuedConnection);
    });
}

} // namespace cd
