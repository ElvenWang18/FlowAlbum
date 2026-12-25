#include "LyricModel.h"

#include <QVariantMap>
#include <algorithm>

namespace ui {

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

    const auto& line = m_doc.lines[index.row()];
    switch (role) {
    case StartMsRole: return static_cast<qint64>(line.startMs);
    case EndMsRole: return static_cast<qint64>(line.endMs);
    case TextRole: return line.text;
    case TranslationRole: return line.translation;
    case RomajiRole: return line.romaji;
    case IsInterludeRole: return line.isInterlude;
    case HasWordsRole: return !line.words.isEmpty();
    case WordsRole: return m_cachedWordLists[index.row()];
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
    m_cachedWordLists.clear();
    m_cachedWordLists.reserve(m_doc.lines.size());

    // Pre-build QVariantList word maps once on document load (never during 60 fps ticks)
    for (const auto& line : m_doc.lines) {
        QVariantList wl;
        wl.reserve(line.words.size());
        for (const auto& w : line.words) {
            QVariantMap wm;
            wm.insert(QStringLiteral("startMs"), static_cast<qint64>(w.startMs));
            wm.insert(QStringLiteral("endMs"), static_cast<qint64>(w.endMs));
            wm.insert(QStringLiteral("text"), w.text);
            wl.push_back(std::move(wm));
        }
        m_cachedWordLists.push_back(std::move(wl));
    }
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
    setDocument(lyrics::LyricDocument{});
}

void LyricModel::setUserOffsetMs(int offsetMs) {
    if (m_userOffsetMs == offsetMs) {
        return;
    }
    m_userOffsetMs = offsetMs;
    emit offsetChanged();
    updatePlaybackPosition(m_lastRawPositionMs);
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
        return m_doc.isWordByWord ? QStringLiteral("逐字缓存") : QStringLiteral("已缓存");
    case lyrics::LyricSource::RemoteNetEase:
        return m_doc.isWordByWord ? QStringLiteral("网易云逐字") : QStringLiteral("网易云");
    case lyrics::LyricSource::RemoteLrcLib: return QStringLiteral("LRCLIB");
    case lyrics::LyricSource::UserImported: return QStringLiteral("已导入");
    case lyrics::LyricSource::None:
    default: return {};
    }
}

QString LyricModel::activeLineText() const {
    if (m_activeLineIndex >= 0 && m_activeLineIndex < m_doc.lines.size()) {
        return m_doc.lines[m_activeLineIndex].text;
    }
    return {};
}

QString LyricModel::activeLineTranslation() const {
    if (m_activeLineIndex >= 0 && m_activeLineIndex < m_doc.lines.size()) {
        return m_doc.lines[m_activeLineIndex].translation;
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
        return m_doc.lines[next].isInterlude ? QString() : m_doc.lines[next].text;
    }
    return {};
}

QString LyricModel::nextLineTranslation() const {
    const int next = m_activeLineIndex + 1;
    if (next >= 0 && next < m_doc.lines.size()) {
        return m_doc.lines[next].translation;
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
