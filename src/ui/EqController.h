#pragma once

#include "audio/BiquadEq.h"
#include "audio/GaplessAudioEngine.h"
#include "core/LibraryDatabase.h"

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

namespace ui {

// Manages independent RBJ Biquad EQ pipelines for Primary Route A (channel 0)
// and Secondary Route B (channel 1), sharing a unified custom preset library.
class EqController : public QObject {
    Q_OBJECT

    // Active editing channel (0 = Primary Output A, 1 = Secondary Output B)
    Q_PROPERTY(int editingChannel READ editingChannel WRITE setEditingChannel NOTIFY stateChanged)

    // Properties bound to the currently selected editingChannel
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY stateChanged)
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY stateChanged) // "geq" | "peq"
    Q_PROPERTY(double preampDb READ preampDb WRITE setPreampDb NOTIFY stateChanged)
    Q_PROPERTY(QString activePreset READ activePreset NOTIFY stateChanged)
    Q_PROPERTY(bool activePresetBuiltIn READ activePresetBuiltIn NOTIFY stateChanged)
    Q_PROPERTY(QStringList presetNames READ presetNames NOTIFY presetsChanged)
    Q_PROPERTY(QVariantList geqFrequencies READ geqFrequencies CONSTANT)
    Q_PROPERTY(QVariantList geqGains READ geqGains NOTIFY stateChanged)
    Q_PROPERTY(QVariantList peqBands READ peqBands NOTIFY stateChanged)
    Q_PROPERTY(QVariantList curvePoints READ curvePoints NOTIFY stateChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)

    // Quick summary properties for AudioOutputPanel (independent A & B preset display)
    Q_PROPERTY(bool anyChannelEnabled READ anyChannelEnabled NOTIFY stateChanged)
    Q_PROPERTY(bool primaryEnabled READ primaryEnabled NOTIFY stateChanged)
    Q_PROPERTY(QString primaryPresetName READ primaryPresetName NOTIFY stateChanged)
    Q_PROPERTY(bool secondaryEnabled READ secondaryEnabled NOTIFY stateChanged)
    Q_PROPERTY(QString secondaryPresetName READ secondaryPresetName NOTIFY stateChanged)

public:
    explicit EqController(audio::GaplessAudioEngine& engine, QObject* parent = nullptr);

    void initialize(core::LibraryDatabase* db);

    int editingChannel() const { return m_editingChannel; }
    void setEditingChannel(int channel);

    bool enabled() const { return activeState().enabled; }
    void setEnabled(bool enabled);

    QString mode() const;
    void setMode(const QString& mode);

    double preampDb() const { return activeState().preampDb; }
    void setPreampDb(double db);

    QString activePreset() const { return activeState().activePreset; }
    bool activePresetBuiltIn() const;
    QStringList presetNames() const;

    QVariantList geqFrequencies() const;
    QVariantList geqGains() const;
    QVariantList peqBands() const;
    QVariantList curvePoints() const { return m_curvePoints; }
    QString statusMessage() const { return m_statusMessage; }

    bool anyChannelEnabled() const { return m_statePrimary.enabled || m_stateSecondary.enabled; }
    bool primaryEnabled() const { return m_statePrimary.enabled; }
    QString primaryPresetName() const { return m_statePrimary.activePreset; }
    bool secondaryEnabled() const { return m_stateSecondary.enabled; }
    QString secondaryPresetName() const { return m_stateSecondary.activePreset; }

    Q_INVOKABLE void setGeqBandGain(int index, double gainDb);
    Q_INVOKABLE void setPeqBand(int index, bool enabled, int type, double freqHz, double gainDb, double q);
    Q_INVOKABLE void addPeqBand();
    Q_INVOKABLE void removePeqBand(int index);

    Q_INVOKABLE void applyPreset(const QString& name);
    Q_INVOKABLE void applyPresetToChannel(int channel, const QString& name);
    Q_INVOKABLE void setChannelEnabled(int channel, bool enabled);
    Q_INVOKABLE void saveCustomPreset(const QString& name);
    Q_INVOKABLE void deleteCustomPreset(const QString& name);
    Q_INVOKABLE void resetFlat();
    Q_INVOKABLE bool importAutoEqText(const QString& text, const QString& presetName = {});

    void saveNow();

signals:
    void stateChanged();
    void presetsChanged();
    void statusMessageChanged();

private:
    audio::EqState& stateFor(int channel) { return (channel == 1) ? m_stateSecondary : m_statePrimary; }
    const audio::EqState& stateFor(int channel) const { return (channel == 1) ? m_stateSecondary : m_statePrimary; }
    audio::EqState& activeState() { return stateFor(m_editingChannel); }
    const audio::EqState& activeState() const { return stateFor(m_editingChannel); }

    bool isBuiltInName(const QString& name) const;
    void pushChannelToEngine(int channel);
    void applyAndNotify(bool markCustom = false);
    void recomputeCurve();
    void scheduleSave();
    void loadFromDatabase();
    void setStatus(const QString& msg);

    audio::GaplessAudioEngine& m_engine;
    core::LibraryDatabase* m_db = nullptr;

    int m_editingChannel = 0; // 0 = Primary A, 1 = Secondary B
    audio::EqState m_statePrimary;
    audio::EqState m_stateSecondary;
    QVector<audio::EqPreset> m_builtInPresets;
    QVector<audio::EqPreset> m_customPresets;
    QVariantList m_curvePoints;
    QString m_statusMessage;

    QTimer m_saveTimer;
};

} // namespace ui
