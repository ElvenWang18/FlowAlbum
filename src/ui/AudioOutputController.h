#pragma once

#include "audio/GaplessAudioEngine.h"
#include "core/LibraryDatabase.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

namespace ui {

class AudioOutputController : public QObject {
    Q_OBJECT

    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(QStringList deviceNames READ deviceNames NOTIFY devicesChanged)
    Q_PROPERTY(int primaryDeviceIndex READ primaryDeviceIndex NOTIFY stateChanged)
    Q_PROPERTY(int secondaryDeviceIndex READ secondaryDeviceIndex NOTIFY stateChanged)

    Q_PROPERTY(QString primaryDeviceName READ primaryDeviceName NOTIFY stateChanged)
    Q_PROPERTY(QString secondaryDeviceName READ secondaryDeviceName NOTIFY stateChanged)
    Q_PROPERTY(bool exclusiveRequested READ exclusiveRequested WRITE setExclusiveRequested NOTIFY stateChanged)
    Q_PROPERTY(bool exclusiveActive READ exclusiveActive NOTIFY stateChanged)
    Q_PROPERTY(bool dualOutputEnabled READ dualOutputEnabled WRITE setDualOutputEnabled NOTIFY stateChanged)
    Q_PROPERTY(bool dualOutputActive READ dualOutputActive NOTIFY stateChanged)

    Q_PROPERTY(double secondaryVolume READ secondaryVolume WRITE setSecondaryVolume NOTIFY stateChanged)
    Q_PROPERTY(bool secondaryMuted READ secondaryMuted WRITE setSecondaryMuted NOTIFY stateChanged)
    Q_PROPERTY(int secondaryDelayMs READ secondaryDelayMs WRITE setSecondaryDelayMs NOTIFY stateChanged)

    Q_PROPERTY(QString modeBadge READ modeBadge NOTIFY stateChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY stateChanged)

public:
    explicit AudioOutputController(audio::GaplessAudioEngine& engine, QObject* parent = nullptr);

    void initialize(core::LibraryDatabase* db);

    QVariantList devices() const;
    QStringList deviceNames() const;
    int primaryDeviceIndex() const;
    int secondaryDeviceIndex() const;

    QString primaryDeviceName() const { return m_engine.activePrimaryDeviceName(); }
    QString secondaryDeviceName() const { return m_engine.activeSecondaryDeviceName(); }

    bool exclusiveRequested() const { return m_config.exclusiveMode; }
    void setExclusiveRequested(bool enabled);
    bool exclusiveActive() const { return m_engine.isExclusiveActive(); }

    bool dualOutputEnabled() const { return m_config.dualOutputEnabled; }
    void setDualOutputEnabled(bool enabled);
    bool dualOutputActive() const { return m_engine.isDualOutputActive(); }

    double secondaryVolume() const { return m_config.secondaryVolume; }
    void setSecondaryVolume(double vol);
    bool secondaryMuted() const { return m_config.secondaryMuted; }
    void setSecondaryMuted(bool muted);
    int secondaryDelayMs() const { return m_config.secondaryDelayMs; }
    void setSecondaryDelayMs(int delayMs);

    QString modeBadge() const;
    QString statusMessage() const { return m_engine.outputStatusMessage(); }

    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void selectPrimaryDeviceByIndex(int index);
    Q_INVOKABLE void selectSecondaryDeviceByIndex(int index);
    Q_INVOKABLE void toggleSecondaryMute();

    void saveNow();

signals:
    void devicesChanged();
    void stateChanged();

private:
    void applyConfigToEngine();
    void loadFromDatabase();
    void scheduleSave();

    audio::GaplessAudioEngine& m_engine;
    core::LibraryDatabase* m_db = nullptr;

    QVector<audio::AudioDeviceInfo> m_devices;
    audio::AudioOutputConfig m_config;
    QTimer m_saveTimer;
};

} // namespace ui
