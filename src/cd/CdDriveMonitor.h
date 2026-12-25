#pragma once

#include "cd/CdDriveScheduler.h"
#include "cd/CdTypes.h"

#include <QAbstractNativeEventFilter>
#include <QObject>
#include <QTimer>
#include <QVector>

#include <atomic>
#include <memory>

namespace cd {

// Monitors physical CD-ROM insertion/ejection using:
//  1. Windows WM_DEVICECHANGE native event filter (instant arrival/removal)
//  2. 600 ms x 8 backoff retry sequence for USB optical drive spin-up latency
//  3. 2500 ms lightweight background fallback poll
class CdDriveMonitor : public QObject, public QAbstractNativeEventFilter {
    Q_OBJECT

public:
    explicit CdDriveMonitor(std::shared_ptr<CdDriveScheduler> scheduler, QObject* parent = nullptr);
    ~CdDriveMonitor() override;

    void start();
    void stop();
    void probeNow(const QString& hintDrive = {});

    bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) override;

signals:
    void discInserted(const cd::CdToc& toc);
    void discRemoved(const QString& driveLetter);
    void drivesUpdated(const QVector<cd::CdDriveInfo>& drives);

private:
    void scheduleBackoffRetries(const QString& hintDrive);
    void runProbeAsync(const QString& hintDrive, bool isRetryAttempt);

    std::shared_ptr<CdDriveScheduler> m_scheduler;
    QTimer m_fallbackTimer;
    QTimer m_retryTimer;
    QString m_retryHintDrive;
    int m_retryRemaining = 0;

    bool m_started = false;
    bool m_filterInstalled = false;
    std::atomic<bool> m_probeInFlight{false};

    // Guarded on UI thread only
    QString m_activeDrive;
    QString m_activeDiscId;
};

} // namespace cd
