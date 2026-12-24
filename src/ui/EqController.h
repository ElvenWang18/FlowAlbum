#pragma once

#include "audio/BiquadEq.h"
#include "audio/GaplessAudioEngine.h"
#include "core/LibraryDatabase.h"

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

namespace ui {

class EqController : public QObject {
    Q_OBJECT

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

public:
    explicit EqController(audio::GaplessAudioEngine& engine, QObject* parent = nullptr);

    void initialize(core::LibraryDatabase* db);

    bool enabled() const { return m_state.enabled; }
    void setEnabled(bool enabled);

    QString mode() const;
    void setMode(const QString& mode);

    double preampDb() const { return m_state.preampDb; }
    void setPreampDb(double db);

    QString activePreset() const { return m_state.activePreset; }
    bool activePresetBuiltIn() const;
    QStringList presetNames() const;

    QVariantList geqFrequencies() const;
    QVariantList geqGains() const;
    QVariantList peqBands() const;
    QVariantList curvePoints() const { return m_curvePoints; }
    QString statusMessage() const { return m_statusMessage; }

    Q_INVOKABLE void setGeqBandGain(int index, double gainDb);
    Q_INVOKABLE void setPeqBand(int index, bool enabled, int type, double freqHz, double gainDb, double q);
    Q_INVOKABLE void addPeqBand();
    Q_INVOKABLE void removePeqBand(int index);

    Q_INVOKABLE void applyPreset(const QString& name);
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
    void applyAndNotify(bool markCustom = false);
    void recomputeCurve();
    void scheduleSave();
    void loadFromDatabase();
    void setStatus(const QString& msg);

    audio::GaplessAudioEngine& m_engine;
    core::LibraryDatabase* m_db = nullptr;

    audio::EqState m_state;
    QVector<audio::EqPreset> m_builtInPresets;
    QVector<audio::EqPreset> m_customPresets;
    QVariantList m_curvePoints;
    QString m_statusMessage;

    QTimer m_saveTimer;
};

} // namespace ui
