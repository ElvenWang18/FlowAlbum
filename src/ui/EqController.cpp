#include "EqController.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVariantMap>

#include <algorithm>

namespace ui {
namespace {

QJsonArray geqToJson(const std::array<double, 10>& gains) {
    QJsonArray arr;
    for (double g : gains) {
        arr.append(g);
    }
    return arr;
}

std::array<double, 10> geqFromJson(const QJsonArray& arr) {
    std::array<double, 10> gains = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    const int n = std::min<int>(10, static_cast<int>(arr.size()));
    for (int i = 0; i < n; ++i) {
        gains[i] = std::clamp(arr[i].toDouble(0.0), -12.0, 12.0);
    }
    return gains;
}

QJsonArray peqToJson(const QVector<audio::PeqBandConfig>& bands) {
    QJsonArray arr;
    for (const auto& b : bands) {
        QJsonObject o;
        o.insert(QStringLiteral("enabled"), b.enabled);
        o.insert(QStringLiteral("type"), static_cast<int>(b.type));
        o.insert(QStringLiteral("freqHz"), b.freqHz);
        o.insert(QStringLiteral("gainDb"), b.gainDb);
        o.insert(QStringLiteral("q"), b.q);
        arr.append(o);
    }
    return arr;
}

QVector<audio::PeqBandConfig> peqFromJson(const QJsonArray& arr) {
    QVector<audio::PeqBandConfig> bands;
    for (const auto& v : arr) {
        if (!v.isObject() || bands.size() >= audio::BiquadEq::kMaxCascadeBands) {
            continue;
        }
        const QJsonObject o = v.toObject();
        audio::PeqBandConfig b;
        b.enabled = o.value(QStringLiteral("enabled")).toBool(true);
        b.type = static_cast<audio::FilterType>(std::clamp(o.value(QStringLiteral("type")).toInt(0), 0, 4));
        b.freqHz = std::clamp(o.value(QStringLiteral("freqHz")).toDouble(1000.0), 20.0, 20000.0);
        b.gainDb = std::clamp(o.value(QStringLiteral("gainDb")).toDouble(0.0), -15.0, 15.0);
        b.q = std::clamp(o.value(QStringLiteral("q")).toDouble(1.0), 0.2, 12.0);
        bands.push_back(b);
    }
    return bands;
}

QJsonObject eqStateToJson(const audio::EqState& st) {
    QJsonObject obj;
    obj.insert(QStringLiteral("enabled"), st.enabled);
    obj.insert(QStringLiteral("mode"), st.mode == audio::EqMode::Parametric ? QStringLiteral("peq") : QStringLiteral("geq"));
    obj.insert(QStringLiteral("preampDb"), st.preampDb);
    obj.insert(QStringLiteral("activePreset"), st.activePreset);
    obj.insert(QStringLiteral("geqGains"), geqToJson(st.geqGainsDb));
    obj.insert(QStringLiteral("peqBands"), peqToJson(st.peqBands));
    return obj;
}

void eqStateFromJson(const QJsonObject& obj, audio::EqState& st) {
    st.enabled = obj.value(QStringLiteral("enabled")).toBool(false);
    st.mode = (obj.value(QStringLiteral("mode")).toString() == QStringLiteral("peq"))
                  ? audio::EqMode::Parametric
                  : audio::EqMode::Graphic10;
    st.preampDb = std::clamp(obj.value(QStringLiteral("preampDb")).toDouble(0.0), -12.0, 6.0);
    st.activePreset = obj.value(QStringLiteral("activePreset")).toString(QStringLiteral("平直原音"));
    st.geqGainsDb = geqFromJson(obj.value(QStringLiteral("geqGains")).toArray());
    const auto loadedPeq = peqFromJson(obj.value(QStringLiteral("peqBands")).toArray());
    st.peqBands = loadedPeq.isEmpty() ? audio::BiquadEq::defaultPeqBands() : loadedPeq;
}

} // namespace

EqController::EqController(audio::GaplessAudioEngine& engine, QObject* parent)
    : QObject(parent)
    , m_engine(engine)
    , m_builtInPresets(audio::BiquadEq::builtInPresets()) {
    m_statePrimary.peqBands = audio::BiquadEq::defaultPeqBands();
    m_stateSecondary.peqBands = audio::BiquadEq::defaultPeqBands();
    recomputeCurve();

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(300);
    connect(&m_saveTimer, &QTimer::timeout, this, &EqController::saveNow);
}

void EqController::initialize(core::LibraryDatabase* db) {
    m_db = db;
    loadFromDatabase();
    m_engine.applyEqState(m_statePrimary);
    m_engine.applySecondaryEqState(m_stateSecondary);
    recomputeCurve();
    emit presetsChanged();
    emit stateChanged();
}

void EqController::setEditingChannel(int channel) {
    const int clamped = (channel == 1) ? 1 : 0;
    if (m_editingChannel == clamped) {
        return;
    }
    m_editingChannel = clamped;
    recomputeCurve();
    emit stateChanged();
}

void EqController::setEnabled(bool enabled) {
    auto& st = activeState();
    if (st.enabled == enabled) {
        return;
    }
    st.enabled = enabled;
    applyAndNotify(false);
}

QString EqController::mode() const {
    return (activeState().mode == audio::EqMode::Parametric) ? QStringLiteral("peq") : QStringLiteral("geq");
}

void EqController::setMode(const QString& mode) {
    auto& st = activeState();
    const auto next = (mode == QStringLiteral("peq")) ? audio::EqMode::Parametric : audio::EqMode::Graphic10;
    if (st.mode == next) {
        return;
    }
    st.mode = next;
    if (st.peqBands.isEmpty()) {
        st.peqBands = audio::BiquadEq::defaultPeqBands();
    }
    applyAndNotify(false);
}

void EqController::setPreampDb(double db) {
    auto& st = activeState();
    const double clamped = std::clamp(db, -12.0, 6.0);
    if (std::abs(st.preampDb - clamped) < 0.01) {
        return;
    }
    st.preampDb = clamped;
    applyAndNotify(true);
}

bool EqController::isBuiltInName(const QString& name) const {
    for (const auto& p : m_builtInPresets) {
        if (p.name == name) {
            return true;
        }
    }
    return name == QStringLiteral("自定义");
}

bool EqController::activePresetBuiltIn() const {
    return isBuiltInName(activeState().activePreset);
}

QStringList EqController::presetNames() const {
    QStringList names;
    for (const auto& p : m_builtInPresets) {
        names.push_back(p.name);
    }
    for (const auto& p : m_customPresets) {
        if (!names.contains(p.name)) {
            names.push_back(p.name);
        }
    }
    return names;
}

QVariantList EqController::geqFrequencies() const {
    QVariantList list;
    for (double f : audio::BiquadEq::kGeqFrequencies) {
        if (f >= 1000.0) {
            list.push_back(QStringLiteral("%1k").arg(static_cast<int>(f / 1000.0)));
        } else {
            list.push_back(QString::number(static_cast<int>(f)));
        }
    }
    return list;
}

QVariantList EqController::geqGains() const {
    QVariantList list;
    list.reserve(10);
    for (double g : activeState().geqGainsDb) {
        list.push_back(g);
    }
    return list;
}

QVariantList EqController::peqBands() const {
    const auto& bands = activeState().peqBands;
    QVariantList list;
    list.reserve(bands.size());
    for (const auto& b : bands) {
        QVariantMap m;
        m.insert(QStringLiteral("enabled"), b.enabled);
        m.insert(QStringLiteral("type"), static_cast<int>(b.type));
        m.insert(QStringLiteral("freqHz"), b.freqHz);
        m.insert(QStringLiteral("gainDb"), b.gainDb);
        m.insert(QStringLiteral("q"), b.q);
        list.push_back(std::move(m));
    }
    return list;
}

void EqController::setGeqBandGain(int index, double gainDb) {
    if (index < 0 || index >= audio::BiquadEq::kGeqBands) {
        return;
    }
    auto& st = activeState();
    const double clamped = std::clamp(gainDb, -12.0, 12.0);
    if (std::abs(st.geqGainsDb[index] - clamped) < 0.01) {
        return;
    }
    st.geqGainsDb[index] = clamped;
    applyAndNotify(true);
}

void EqController::setPeqBand(int index, bool enabled, int type, double freqHz, double gainDb, double q) {
    auto& bands = activeState().peqBands;
    if (index < 0 || index >= bands.size()) {
        return;
    }
    auto& b = bands[index];
    b.enabled = enabled;
    b.type = static_cast<audio::FilterType>(std::clamp(type, 0, 4));
    b.freqHz = std::clamp(freqHz, 20.0, 20000.0);
    b.gainDb = std::clamp(gainDb, -15.0, 15.0);
    b.q = std::clamp(q, 0.2, 12.0);
    applyAndNotify(true);
}

void EqController::addPeqBand() {
    auto& bands = activeState().peqBands;
    if (bands.size() >= audio::BiquadEq::kMaxCascadeBands) {
        setStatus(QStringLiteral("已达最大 16 段上限"));
        return;
    }
    audio::PeqBandConfig b;
    b.enabled = true;
    b.type = audio::FilterType::Peaking;
    b.freqHz = 1000.0;
    b.gainDb = 0.0;
    b.q = 1.41;
    bands.push_back(b);
    applyAndNotify(true);
}

void EqController::removePeqBand(int index) {
    auto& bands = activeState().peqBands;
    if (index < 0 || index >= bands.size() || bands.size() <= 1) {
        return;
    }
    bands.removeAt(index);
    applyAndNotify(true);
}

void EqController::applyPreset(const QString& name) {
    applyPresetToChannel(m_editingChannel, name);
}

void EqController::applyPresetToChannel(int channel, const QString& name) {
    const int ch = (channel == 1) ? 1 : 0;
    auto applyFrom = [this, ch](const audio::EqPreset& p) {
        auto& st = stateFor(ch);
        st.mode = p.mode;
        st.preampDb = p.preampDb;
        st.geqGainsDb = p.geqGainsDb;
        if (!p.peqBands.isEmpty()) {
            st.peqBands = p.peqBands;
        }
        st.activePreset = p.name;
        st.enabled = true;
        pushChannelToEngine(ch);
        if (ch == m_editingChannel) {
            recomputeCurve();
        }
        emit stateChanged();
        scheduleSave();
        setStatus(QStringLiteral("通道 %1 已应用：%2").arg(ch == 0 ? QStringLiteral("A") : QStringLiteral("B"), p.name));
    };

    for (const auto& p : m_builtInPresets) {
        if (p.name == name) {
            applyFrom(p);
            return;
        }
    }
    for (const auto& p : m_customPresets) {
        if (p.name == name) {
            applyFrom(p);
            return;
        }
    }
}

void EqController::setChannelEnabled(int channel, bool enabled) {
    const int ch = (channel == 1) ? 1 : 0;
    auto& st = stateFor(ch);
    if (st.enabled == enabled) {
        return;
    }
    st.enabled = enabled;
    pushChannelToEngine(ch);
    if (ch == m_editingChannel) {
        recomputeCurve();
    }
    emit stateChanged();
    scheduleSave();
}

void EqController::saveCustomPreset(const QString& name) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        return;
    }
    for (const auto& bp : m_builtInPresets) {
        if (bp.name == trimmed) {
            setStatus(QStringLiteral("不能覆盖内置预设名"));
            return;
        }
    }

    auto& st = activeState();
    audio::EqPreset p;
    p.name = trimmed;
    p.builtIn = false;
    p.mode = st.mode;
    p.preampDb = st.preampDb;
    p.geqGainsDb = st.geqGainsDb;
    p.peqBands = st.peqBands;

    bool updated = false;
    for (auto& cp : m_customPresets) {
        if (cp.name == trimmed) {
            cp = p;
            updated = true;
            break;
        }
    }
    if (!updated) {
        m_customPresets.push_back(p);
    }

    st.activePreset = trimmed;
    emit presetsChanged();
    applyAndNotify(false);
    saveNow();
    setStatus(QStringLiteral("已保存预设：%1").arg(trimmed));
}

void EqController::deleteCustomPreset(const QString& name) {
    for (int i = 0; i < m_customPresets.size(); ++i) {
        if (m_customPresets[i].name == name) {
            m_customPresets.removeAt(i);
            if (m_statePrimary.activePreset == name) {
                m_statePrimary.activePreset = QStringLiteral("自定义");
            }
            if (m_stateSecondary.activePreset == name) {
                m_stateSecondary.activePreset = QStringLiteral("自定义");
            }
            emit presetsChanged();
            emit stateChanged();
            saveNow();
            setStatus(QStringLiteral("已删除预设：%1").arg(name));
            return;
        }
    }
}

void EqController::resetFlat() {
    auto& st = activeState();
    st.preampDb = 0.0;
    if (st.mode == audio::EqMode::Graphic10) {
        st.geqGainsDb = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    } else {
        st.peqBands = audio::BiquadEq::defaultPeqBands();
    }
    st.activePreset = QStringLiteral("平直原音");
    applyAndNotify(false);
    setStatus(QStringLiteral("已归零至平直响应"));
}

bool EqController::importAutoEqText(const QString& text, const QString& presetName) {
    double preamp = 0.0;
    QVector<audio::PeqBandConfig> bands;
    if (!audio::BiquadEq::parseAutoEqText(text, preamp, bands)) {
        setStatus(QStringLiteral("未识别到有效的 AutoEQ / EqualizerAPO 频段"));
        return false;
    }

    auto& st = activeState();
    st.enabled = true;
    st.mode = audio::EqMode::Parametric;
    st.preampDb = preamp;
    st.peqBands = bands;

    if (!presetName.trimmed().isEmpty()) {
        saveCustomPreset(presetName.trimmed());
    } else {
        st.activePreset = QStringLiteral("AutoEQ 导入");
        applyAndNotify(false);
    }
    setStatus(QStringLiteral("已导入 %1 段 PEQ（Preamp %2 dB）").arg(bands.size()).arg(preamp, 0, 'f', 1));
    return true;
}

void EqController::pushChannelToEngine(int channel) {
    if (channel == 1) {
        m_engine.applySecondaryEqState(m_stateSecondary);
    } else {
        m_engine.applyEqState(m_statePrimary);
    }
}

void EqController::applyAndNotify(bool markCustom) {
    auto& st = activeState();
    if (markCustom && isBuiltInName(st.activePreset)) {
        st.activePreset = QStringLiteral("自定义");
    }
    pushChannelToEngine(m_editingChannel);
    recomputeCurve();
    emit stateChanged();
    scheduleSave();
}

void EqController::recomputeCurve() {
    const auto curve = audio::BiquadEq::computeMagnitudeCurveDb(activeState(), 48000.0, 128);
    m_curvePoints.clear();
    m_curvePoints.reserve(curve.size());
    for (double db : curve) {
        m_curvePoints.push_back(db);
    }
}

void EqController::scheduleSave() {
    m_saveTimer.start();
}

void EqController::saveNow() {
    if (!m_db) {
        return;
    }
    QJsonObject root = eqStateToJson(m_statePrimary);
    root.insert(QStringLiteral("secondary"), eqStateToJson(m_stateSecondary));

    QJsonArray customs;
    for (const auto& p : m_customPresets) {
        QJsonObject po;
        po.insert(QStringLiteral("name"), p.name);
        po.insert(QStringLiteral("mode"), p.mode == audio::EqMode::Parametric ? QStringLiteral("peq") : QStringLiteral("geq"));
        po.insert(QStringLiteral("preampDb"), p.preampDb);
        po.insert(QStringLiteral("geqGains"), geqToJson(p.geqGainsDb));
        po.insert(QStringLiteral("peqBands"), peqToJson(p.peqBands));
        customs.append(po);
    }
    root.insert(QStringLiteral("customPresets"), customs);

    m_db->saveRawState(QStringLiteral("eq_state"),
                       QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact)));
}

void EqController::loadFromDatabase() {
    if (!m_db) {
        return;
    }
    const QString raw = m_db->loadRawState(QStringLiteral("eq_state"));
    if (raw.isEmpty()) {
        return;
    }
    const auto doc = QJsonDocument::fromJson(raw.toUtf8());
    if (!doc.isObject()) {
        return;
    }
    const QJsonObject obj = doc.object();
    eqStateFromJson(obj, m_statePrimary);

    if (obj.value(QStringLiteral("secondary")).isObject()) {
        eqStateFromJson(obj.value(QStringLiteral("secondary")).toObject(), m_stateSecondary);
    }

    m_customPresets.clear();
    for (const auto& pv : obj.value(QStringLiteral("customPresets")).toArray()) {
        if (!pv.isObject()) continue;
        const QJsonObject po = pv.toObject();
        audio::EqPreset p;
        p.name = po.value(QStringLiteral("name")).toString();
        if (p.name.isEmpty()) continue;
        p.builtIn = false;
        p.mode = (po.value(QStringLiteral("mode")).toString() == QStringLiteral("peq"))
                     ? audio::EqMode::Parametric
                     : audio::EqMode::Graphic10;
        p.preampDb = std::clamp(po.value(QStringLiteral("preampDb")).toDouble(0.0), -12.0, 6.0);
        p.geqGainsDb = geqFromJson(po.value(QStringLiteral("geqGains")).toArray());
        p.peqBands = peqFromJson(po.value(QStringLiteral("peqBands")).toArray());
        m_customPresets.push_back(std::move(p));
    }
}

void EqController::setStatus(const QString& msg) {
    m_statusMessage = msg;
    emit statusMessageChanged();
}

} // namespace ui
