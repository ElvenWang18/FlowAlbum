#include "CdTrackListModel.h"

#include <algorithm>

namespace ui {

CdTrackListModel::CdTrackListModel(QObject* parent)
    : QAbstractListModel(parent) {}

int CdTrackListModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(m_tracks.size());
}

QVariant CdTrackListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_tracks.size()) {
        return {};
    }
    const auto& t = m_tracks[index.row()];
    const double rp = (index.row() < m_ripProgress.size()) ? m_ripProgress[index.row()] : 0.0;

    switch (role) {
    case IdRole: return static_cast<qint64>(t.id);
    case DiscNumberRole: return t.discNumber;
    case TrackNumberRole: return t.trackNumber;
    case TitleRole: return t.title;
    case ArtistRole: return t.artist;
    case DurationMsRole: return static_cast<qint64>(t.durationMs);
    case DurationTextRole: return formatDuration(t.durationMs);
    case QualityBadgeRole: return QStringLiteral("CDDA · 16-bit / 44.1 kHz");
    case IsLovedRole: return t.isLoved;
    case IsPlayingTrackRole: return (m_activeTrackId != 0 && t.id == m_activeTrackId);
    case RipProgressRole: return rp;
    case IsRippedRole: return rp >= 0.999;
    default: return {};
    }
}

QHash<int, QByteArray> CdTrackListModel::roleNames() const {
    return {
        {IdRole, "trackId"},
        {DiscNumberRole, "discNumber"},
        {TrackNumberRole, "trackNumber"},
        {TitleRole, "title"},
        {ArtistRole, "artist"},
        {DurationMsRole, "durationMs"},
        {DurationTextRole, "durationText"},
        {QualityBadgeRole, "qualityBadge"},
        {IsLovedRole, "isLoved"},
        {IsPlayingTrackRole, "isPlayingTrack"},
        {RipProgressRole, "ripProgress"},
        {IsRippedRole, "isRipped"}
    };
}

QVariantMap CdTrackListModel::get(int row) const {
    QVariantMap m;
    if (row < 0 || row >= m_tracks.size()) {
        return m;
    }
    const auto& t = m_tracks[row];
    const double rp = (row < m_ripProgress.size()) ? m_ripProgress[row] : 0.0;
    m.insert(QStringLiteral("trackId"), static_cast<qint64>(t.id));
    m.insert(QStringLiteral("discNumber"), t.discNumber);
    m.insert(QStringLiteral("trackNumber"), t.trackNumber);
    m.insert(QStringLiteral("title"), t.title);
    m.insert(QStringLiteral("artist"), t.artist);
    m.insert(QStringLiteral("durationMs"), static_cast<qint64>(t.durationMs));
    m.insert(QStringLiteral("durationText"), formatDuration(t.durationMs));
    m.insert(QStringLiteral("qualityBadge"), QStringLiteral("CDDA · 16-bit / 44.1 kHz"));
    m.insert(QStringLiteral("isLoved"), t.isLoved);
    m.insert(QStringLiteral("isPlayingTrack"), (m_activeTrackId != 0 && t.id == m_activeTrackId));
    m.insert(QStringLiteral("ripProgress"), rp);
    m.insert(QStringLiteral("isRipped"), rp >= 0.999);
    return m;
}

void CdTrackListModel::setTracks(const QVector<core::TrackInfo>& tracks) {
    beginResetModel();
    m_tracks = tracks;
    m_ripProgress.fill(0.0, tracks.size());
    endResetModel();
    emit countChanged();
}

void CdTrackListModel::setActiveTrackId(std::int64_t trackId) {
    if (m_activeTrackId == trackId) {
        return;
    }
    m_activeTrackId = trackId;
    if (!m_tracks.isEmpty()) {
        emit dataChanged(index(0), index(static_cast<int>(m_tracks.size()) - 1), {IsPlayingTrackRole});
    }
}

void CdTrackListModel::setTrackRipProgress(int row, double progress) {
    if (row < 0 || row >= m_ripProgress.size()) {
        return;
    }
    m_ripProgress[row] = std::clamp(progress, 0.0, 1.0);
    emit dataChanged(index(row), index(row), {RipProgressRole, IsRippedRole});
}

void CdTrackListModel::resetRipProgress() {
    if (m_ripProgress.isEmpty()) return;
    m_ripProgress.fill(0.0);
    emit dataChanged(index(0), index(static_cast<int>(m_ripProgress.size()) - 1), {RipProgressRole, IsRippedRole});
}

QString CdTrackListModel::formatDuration(std::int64_t ms) {
    const std::int64_t totalSec = std::max<std::int64_t>(0, ms) / 1000;
    const std::int64_t mins = totalSec / 60;
    const std::int64_t secs = totalSec % 60;
    return QStringLiteral("%1:%2").arg(mins).arg(secs, 2, 10, QLatin1Char('0'));
}

} // namespace ui
