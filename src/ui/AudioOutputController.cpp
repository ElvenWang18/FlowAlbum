#include "AudioOutputController.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QVariantMap>

#include <algorithm>

namespace ui {

AudioOutputController::AudioOutputController(audio::GaplessAudioEngine& engine, QObject* parent)
    : QObject(parent)
    , m_engine(engine) {
    connect(&m_engine, &audio::GaplessAudioEngine::outputRouteChanged, this, &AudioOutputController::stateChanged);

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(300);
    connect(&m_saveTimer, &QTimer::timeout, this, &AudioOutputController::saveNow);
}

void AudioOutputController::initialize(core::LibraryDatabase* db) {
    m_db = db;
    loadFromDatabase();
    m_devices = m_engine.enumeratePlaybackDevices();
    m_engine.applyOutputConfig(m_config);
    emit devicesChanged();
    emit stateChanged();
}

QVariantList AudioOutputController::devices() const {
    QVariantList list;
    QVariantMap def;
    def.insert(QStringLiteral("id"), QString());
    def.insert(QStringLiteral("name"), QStringLiteral("系统默认输出"));
    def.insert(QStringLiteral("isDefault"), true);
    list.push_back(def);

    for (const auto& d : m_devices) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), d.id);
        m.insert(QStringLiteral("name"), d.isDefault ? (d.name + QStringLiteral("（默认）")) : d.name);
        m.insert(QStringLiteral("isDefault"), d.isDefault);
        list.push_back(std::move(m));
    }
    return list;
}

QStringList AudioOutputController::deviceNames() const {
    QStringList names;
    names.push_back(QStringLiteral("系统默认输出"));
    for (const auto& d : m_devices) {
        names.push_back(d.isDefault ? (d.name + QStringLiteral("（默认）")) : d.name);
    }
    return names;
}

int AudioOutputController::primaryDeviceIndex() const {
    if (m_config.primaryDeviceId.isEmpty()) {
        return 0;
    }
    for (int i = 0; i < m_devices.size(); ++i) {
        if (m_devices[i].id == m_config.primaryDeviceId) {
            return i + 1;
        }
    }
    return 0;
}

int AudioOutputController::secondaryDeviceIndex() const {
    if (m_config.secondaryDeviceId.isEmpty()) {
        return 0;
    }
    for (int i = 0; i < m_devices.size(); ++i) {
        if (m_devices[i].id == m_config.secondaryDeviceId) {
            return i + 1;
        }
    }
    return 0;
}

void AudioOutputController::setExclusiveRequested(bool enabled) {
    if (m_config.exclusiveMode == enabled) {
        return;
    }
    m_config.exclusiveMode = enabled;
    if (enabled && m_config.dualOutputEnabled) {
        // Exclusive locks single hardware endpoint; turning on exclusive cleanly switches back to single route
        m_config.dualOutputEnabled = false;
    }
    applyConfigToEngine();
}

void AudioOutputController::setDualOutputEnabled(bool enabled) {
    if (m_config.dualOutputEnabled == enabled) {
        return;
    }
    m_config.dualOutputEnabled = enabled;
    // Auto-pick a second distinct endpoint on first enable if available
    if (enabled && m_config.secondaryDeviceId.isEmpty() && m_devices.size() >= 2) {
        const QString resolvedPrimary = m_config.primaryDeviceId.isEmpty()
                                            ? ([this]() {
                                                  for (const auto& d : m_devices) {
                                                      if (d.isDefault) return d.id;
                                                  }
                                                  return m_devices.first().id;
                                              })()
                                            : m_config.primaryDeviceId;
        for (const auto& d : m_devices) {
            if (d.id != resolvedPrimary) {
                m_config.secondaryDeviceId = d.id;
                break;
            }
        }
    }
    applyConfigToEngine();
}

void AudioOutputController::setSecondaryVolume(double vol) {
    const double clamped = std::clamp(vol, 0.0, 1.0);
    if (std::abs(m_config.secondaryVolume - clamped) < 0.002) {
        return;
    }
    m_config.secondaryVolume = clamped;
    m_engine.setSecondaryVolume(clamped);
    emit stateChanged();
    scheduleSave();
}

void AudioOutputController::setSecondaryMuted(bool muted) {
    if (m_config.secondaryMuted == muted) {
        return;
    }
    m_config.secondaryMuted = muted;
    m_engine.setSecondaryMuted(muted);
    emit stateChanged();
    scheduleSave();
}

void AudioOutputController::toggleSecondaryMute() {
    setSecondaryMuted(!m_config.secondaryMuted);
}

void AudioOutputController::setSecondaryDelayMs(int delayMs) {
    const int clamped = std::clamp(delayMs, 0, 250);
    if (m_config.secondaryDelayMs == clamped) {
        return;
    }
    m_config.secondaryDelayMs = clamped;
    m_engine.setSecondaryDelayMs(clamped);
    emit stateChanged();
    scheduleSave();
}

QString AudioOutputController::modeBadge() const {
    if (m_engine.isDualOutputActive()) {
        return QStringLiteral("双人同时输出");
    }
    if (m_engine.isExclusiveActive()) {
        return QStringLiteral("WASAPI 独占");
    }
    return QStringLiteral("WASAPI 共享");
}

void AudioOutputController::refreshDevices() {
    m_devices = m_engine.enumeratePlaybackDevices();
    emit devicesChanged();
    emit stateChanged();
}

void AudioOutputController::selectPrimaryDeviceByIndex(int index) {
    QString nextId;
    if (index > 0 && (index - 1) < m_devices.size()) {
        nextId = m_devices[index - 1].id;
    }
    if (m_config.primaryDeviceId == nextId) {
        return;
    }
    m_config.primaryDeviceId = nextId;
    applyConfigToEngine();
}

void AudioOutputController::selectSecondaryDeviceByIndex(int index) {
    QString nextId;
    if (index > 0 && (index - 1) < m_devices.size()) {
        nextId = m_devices[index - 1].id;
    }
    if (m_config.secondaryDeviceId == nextId) {
        return;
    }
    m_config.secondaryDeviceId = nextId;
    applyConfigToEngine();
}

void AudioOutputController::applyConfigToEngine() {
    m_engine.applyOutputConfig(m_config);
    emit stateChanged();
    scheduleSave();
}

void AudioOutputController::scheduleSave() {
    m_saveTimer.start();
}

void AudioOutputController::saveNow() {
    if (!m_db) {
        return;
    }
    QJsonObject obj;
    obj.insert(QStringLiteral("primaryDeviceId"), m_config.primaryDeviceId);
    obj.insert(QStringLiteral("exclusiveMode"), m_config.exclusiveMode);
    obj.insert(QStringLiteral("dualOutputEnabled"), m_config.dualOutputEnabled);
    obj.insert(QStringLiteral("secondaryDeviceId"), m_config.secondaryDeviceId);
    obj.insert(QStringLiteral("secondaryVolume"), m_config.secondaryVolume);
    obj.insert(QStringLiteral("secondaryMuted"), m_config.secondaryMuted);
    obj.insert(QStringLiteral("secondaryDelayMs"), m_config.secondaryDelayMs);
    m_db->saveRawState(QStringLiteral("audio_output_config"),
                       QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)));
}

void AudioOutputController::loadFromDatabase() {
    if (!m_db) {
        return;
    }
    const QString raw = m_db->loadRawState(QStringLiteral("audio_output_config"));
    if (raw.isEmpty()) {
        return;
    }
    const auto doc = QJsonDocument::fromJson(raw.toUtf8());
    if (!doc.isObject()) {
        return;
    }
    const QJsonObject obj = doc.object();
    m_config.primaryDeviceId = obj.value(QStringLiteral("primaryDeviceId")).toString();
    m_config.exclusiveMode = obj.value(QStringLiteral("exclusiveMode")).toBool(false);
    m_config.dualOutputEnabled = obj.value(QStringLiteral("dualOutputEnabled")).toBool(false);
    m_config.secondaryDeviceId = obj.value(QStringLiteral("secondaryDeviceId")).toString();
    m_config.secondaryVolume = std::clamp(obj.value(QStringLiteral("secondaryVolume")).toDouble(0.85), 0.0, 1.0);
    m_config.secondaryMuted = obj.value(QStringLiteral("secondaryMuted")).toBool(false);
    m_config.secondaryDelayMs = std::clamp(obj.value(QStringLiteral("secondaryDelayMs")).toInt(20), 0, 250);
}

} // namespace ui
