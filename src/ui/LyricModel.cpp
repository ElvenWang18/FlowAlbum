#include "LyricModel.h"

#include "lyrics/TextNormalizer.h"

#include <QVariantMap>
#include <algorithm>
#include <cmath>

namespace ui {
namespace {

QString providerDisplayLabel(const QString& provider) {
    if (provider == QStringLiteral("netease")) return QStringLiteral("网易云音乐");
    if (provider == QStringLiteral("kugou")) return QStringLiteral("酷狗音乐");
    if (provider == QStringLiteral("qqmusic")) return QStringLiteral("QQ 音乐");
    if (provider == QStringLiteral("lrclib")) return QStringLiteral("LRCLIB");
    return provider;
}

} // namespace

LyricModel::LyricModel(QObject* parent)
    : QAbstractListModel(parent) {}

int LyricModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(m_doc.lines.size());
}

QVariant LyricModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_doc.lines.size()) {
        return {};
    }

    const int row = index.row();
    const auto& line = m_doc.lines[row];
    switch (role) {
    case StartMsRole: return static_cast<qint64>(line.startMs);
    case EndMsRole: return static_cast<qint64>(line.endMs);
    case TextRole: return m_displayTexts[row];
    case TranslationRole: return m_displayTranslations[row];
    case RomajiRole: return line.romaji;
    case IsInterludeRole: return line.isInterlude;
    case HasWordsRole: return !line.words.isEmpty();
    case WordsRole: return m_cachedWordLists[row];
    default: return {};
    }
}

QHash<int, QByteArray> LyricModel::roleNames() const {
    return {
        {StartMsRole, "startMs"},
        {EndMsRole, "endMs"},
        {TextRole, "text"},
        {TranslationRole, "translation"},
        {RomajiRole, "romaji"},
        {IsInterludeRole, "isInterlude"},
        {HasWordsRole, "hasWords"},
        {WordsRole, "words"}
    };
}

QString LyricModel::applyChineseMode(const QString& text) const {
    if (text.isEmpty() || m_chineseMode == QStringLiteral("original")) {
        return text;
    }
    if (m_chineseMode == QStringLiteral("simplified")) {
        return lyrics::TextNormalizer::toSimplified(text);
    }
    if (m_chineseMode == QStringLiteral("traditional")) {
        return lyrics::TextNormalizer::toTraditional(text);
    }
    return text;
}

void LyricModel::rebuildDisplayCache() {
    m_displayTexts.clear();
    m_displayTranslations.clear();
    m_cachedWordLists.clear();

    const qsizetype count = m_doc.lines.size();
    m_displayTexts.reserve(count);
    m_displayTranslations.reserve(count);
    m_cachedWordLists.reserve(count);

    // Pre-build transformed display text & QVariantList word maps once on load / mode change
    // (never during 60 fps playback ticks, and never mutating m_doc or cached files).
    for (const auto& line : m_doc.lines) {
        m_displayTexts.push_back(applyChineseMode(line.text));
        m_displayTranslations.push_back(applyChineseMode(line.translation));

        QVariantList wl;
        wl.reserve(line.words.size());
        for (const auto& w : line.words) {
            QVariantMap wm;
            wm.insert(QStringLiteral("startMs"), static_cast<qint64>(w.startMs));
            wm.insert(QStringLiteral("endMs"), static_cast<qint64>(w.endMs));
            wm.insert(QStringLiteral("text"), applyChineseMode(w.text));
            wl.push_back(std::move(wm));
        }
        m_cachedWordLists.push_back(std::move(wl));
    }
}

void LyricModel::setLoading(bool loading) {
    if (m_isLoading == loading) {
        return;
    }
    m_isLoading = loading;
    emit loadingChanged();
}

void LyricModel::setDocument(const lyrics::LyricDocument& doc) {
    beginResetModel();
    m_doc = doc;
    rebuildDisplayCache();
    m_activeLineIndex = -1;
    m_activeLineProgress = 0.0;
    endResetModel();

    m_isLoading = false;
    emit loadingChanged();
    emit documentChanged();

    // Immediately evaluate active line for current playback position
    updatePlaybackPosition(m_lastRawPositionMs);
    emit activeLineChanged();
}

void LyricModel::clear() {
    const bool posWasNonZero = (m_lastRawPositionMs != 0 || m_effectivePositionMs != 0);
    m_lastRawPositionMs = 0;
    m_effectivePositionMs = 0;
    setDocument(lyrics::LyricDocument{});
    if (posWasNonZero) {
        emit playbackTickChanged();
    }
}

void LyricModel::setUserOffsetMs(int offsetMs) {
    if (m_userOffsetMs == offsetMs) {
        return;
    }
    m_userOffsetMs = offsetMs;
    emit offsetChanged();
    updatePlaybackPosition(m_lastRawPositionMs);
}

void LyricModel::setChineseMode(const QString& mode) {
    QString normalized = mode.trimmed().toLower();
    if (normalized != QStringLiteral("simplified") && normalized != QStringLiteral("traditional")) {
        normalized = QStringLiteral("original");
    }
    if (m_chineseMode == normalized) {
        return;
    }
    m_chineseMode = normalized;
    rebuildDisplayCache();

    if (!m_doc.lines.isEmpty()) {
        emit dataChanged(index(0),
                         index(static_cast<int>(m_doc.lines.size()) - 1),
                         {TextRole, TranslationRole, WordsRole});
    }
    emit chineseModeChanged();
    emit activeLineChanged();
}

void LyricModel::setCandidateSearching(bool searching, const QString& statusText) {
    m_isSearchingCandidates = searching;
    if (!statusText.isEmpty() || searching) {
        m_candidateStatusText = statusText;
    }
    emit candidatesChanged();
}

void LyricModel::setCandidateResults(const QVector<lyrics::LyricCandidate>& candidates,
                                     const QString& statusText) {
    m_isSearchingCandidates = false;
    m_candidateStatusText = statusText;
    m_candidates = candidates;
    m_candidateResults.clear();
    m_candidateResults.reserve(candidates.size());

    for (int i = 0; i < candidates.size(); ++i) {
        const auto& c = candidates[i];
        QVariantMap item;
        item.insert(QStringLiteral("index"), i);
        item.insert(QStringLiteral("id"), c.id);
        item.insert(QStringLiteral("provider"), c.provider);
        item.insert(QStringLiteral("providerLabel"), providerDisplayLabel(c.provider));
        item.insert(QStringLiteral("title"), c.title);
        item.insert(QStringLiteral("artist"), c.artist);
        item.insert(QStringLiteral("album"), c.album);
        item.insert(QStringLiteral("durationMs"), c.durationMs);
        item.insert(QStringLiteral("durationDiffMs"), c.durationDiffMs);
        QString durDiffText;
        if (c.durationMs > 0) {
            const qint64 absDiff = std::llabs(c.durationDiffMs);
            if (absDiff <= 800) {
                durDiffText = QStringLiteral("时长匹配");
            } else {
                const double sec = static_cast<double>(c.durationDiffMs) / 1000.0;
                durDiffText = QStringLiteral("%1%2s")
                                  .arg(sec >= 0.0 ? QStringLiteral("+") : QString())
                                  .arg(sec, 0, 'f', 1);
            }
        }
        item.insert(QStringLiteral("durationDiffText"), durDiffText);
        item.insert(QStringLiteral("isWordByWord"), c.isWordByWord);
        item.insert(QStringLiteral("hasTranslation"), c.hasTranslation);
        item.insert(QStringLiteral("hasRomaji"), c.hasRomaji);
        item.insert(QStringLiteral("score"), c.score);
        item.insert(QStringLiteral("badge"), c.isWordByWord ? QStringLiteral("逐字") : QStringLiteral("同步"));
        m_candidateResults.push_back(std::move(item));
    }

    emit candidatesChanged();
}

void LyricModel::clearCandidates() {
    m_isSearchingCandidates = false;
    m_candidateStatusText.clear();
    m_candidates.clear();
    m_candidateResults.clear();
    emit candidatesChanged();
}

lyrics::LyricCandidate LyricModel::candidateAt(int index) const {
    if (index >= 0 && index < m_candidates.size()) {
        return m_candidates[index];
    }
    return {};
}

int LyricModel::findLineIndexForPosition(qint64 effectiveMs) const {
    if (!m_doc.isSynced || m_doc.lines.isEmpty()) {
        return -1;
    }
    const auto it = std::upper_bound(
        m_doc.lines.cbegin(),
        m_doc.lines.cend(),
        effectiveMs,
        [](qint64 pos, const lyrics::LyricLine& line) {
            return pos < line.startMs;
        }
    );
    if (it == m_doc.lines.cbegin()) {
        return -1;
    }
    return static_cast<int>(std::distance(m_doc.lines.cbegin(), it)) - 1;
}

double LyricModel::computeLineProgress(int idx, qint64 effectiveMs) const {
    if (idx < 0 || idx >= m_doc.lines.size()) {
        return 0.0;
    }
    const auto& line = m_doc.lines[idx];
    const qint64 span = line.endMs - line.startMs;
    if (span <= 0) {
        return 1.0;
    }
    return std::clamp(static_cast<double>(effectiveMs - line.startMs) / static_cast<double>(span), 0.0, 1.0);
}

void LyricModel::updatePlaybackPosition(qint64 rawPositionMs) {
    m_lastRawPositionMs = rawPositionMs;
    const qint64 effectiveMs = std::max<qint64>(0, rawPositionMs + m_userOffsetMs);

    const int nextIndex = findLineIndexForPosition(effectiveMs);
    const double nextProgress = computeLineProgress(nextIndex, effectiveMs);

    const bool lineChanged = (nextIndex != m_activeLineIndex);
    const bool tickChanged = (effectiveMs != m_effectivePositionMs) ||
                             (std::abs(nextProgress - m_activeLineProgress) > 0.0005);

    m_activeLineIndex = nextIndex;
    m_effectivePositionMs = effectiveMs;
    m_activeLineProgress = nextProgress;

    if (lineChanged) {
        emit activeLineChanged();
    }
    if (tickChanged || lineChanged) {
        emit playbackTickChanged();
    }
}

QString LyricModel::sourceLabel() const {
    switch (m_doc.source) {
    case lyrics::LyricSource::LocalSidecar: return QStringLiteral("本地歌词");
    case lyrics::LyricSource::EmbeddedTag: return QStringLiteral("内嵌标签");
    case lyrics::LyricSource::LocalCache:
        return m_doc.isWordByWord ? QStringLiteral("逐字缓存") : QStringLiteral("本地歌词");
    case lyrics::LyricSource::RemoteNetEase:
        return m_doc.isWordByWord ? QStringLiteral("网易云逐字") : QStringLiteral("网易云");
    case lyrics::LyricSource::RemoteKugou:
        return m_doc.isWordByWord ? QStringLiteral("酷狗逐字") : QStringLiteral("酷狗音乐");
    case lyrics::LyricSource::RemoteQQMusic:
        return m_doc.isWordByWord ? QStringLiteral("QQ 逐字") : QStringLiteral("QQ 音乐");
    case lyrics::LyricSource::RemoteLrcLib: return QStringLiteral("LRCLIB");
    case lyrics::LyricSource::UserImported: return QStringLiteral("已导入");
    case lyrics::LyricSource::None:
    default: return {};
    }
}

QString LyricModel::activeLineText() const {
    if (m_activeLineIndex >= 0 && m_activeLineIndex < m_displayTexts.size()) {
        return m_displayTexts[m_activeLineIndex];
    }
    return {};
}

QString LyricModel::activeLineTranslation() const {
    if (m_activeLineIndex >= 0 && m_activeLineIndex < m_displayTranslations.size()) {
        return m_displayTranslations[m_activeLineIndex];
    }
    return {};
}

QString LyricModel::activeLineRomaji() const {
    if (m_activeLineIndex >= 0 && m_activeLineIndex < m_doc.lines.size()) {
        return m_doc.lines[m_activeLineIndex].romaji;
    }
    return {};
}

bool LyricModel::activeLineIsInterlude() const {
    if (m_activeLineIndex >= 0 && m_activeLineIndex < m_doc.lines.size()) {
        return m_doc.lines[m_activeLineIndex].isInterlude;
    }
    return false;
}

QVariantList LyricModel::activeLineWords() const {
    if (m_activeLineIndex >= 0 && m_activeLineIndex < m_cachedWordLists.size()) {
        return m_cachedWordLists[m_activeLineIndex];
    }
    return {};
}

QString LyricModel::nextLineText() const {
    const int next = m_activeLineIndex + 1;
    if (next >= 0 && next < m_doc.lines.size()) {
        return m_doc.lines[next].isInterlude ? QString() : m_displayTexts[next];
    }
    return {};
}

QString LyricModel::nextLineTranslation() const {
    const int next = m_activeLineIndex + 1;
    if (next >= 0 && next < m_displayTranslations.size()) {
        return m_displayTranslations[next];
    }
    return {};
}

QString LyricModel::nextLineRomaji() const {
    const int next = m_activeLineIndex + 1;
    if (next >= 0 && next < m_doc.lines.size()) {
        return m_doc.lines[next].romaji;
    }
    return {};
}

qint64 LyricModel::seekTargetForLine(int row) const {
    if (!m_doc.isSynced || row < 0 || row >= m_doc.lines.size()) {
        return -1;
    }
    return std::max<qint64>(0, m_doc.lines[row].startMs - m_userOffsetMs);
}

} // namespace ui
