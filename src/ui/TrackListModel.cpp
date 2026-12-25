#include "TrackListModel.h"

namespace ui {

TrackListModel::TrackListModel(QObject* parent)
    : QAbstractListModel(parent) {}

int TrackListModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(m_tracks.size());
}

QVariant TrackListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_tracks.size()) {
        return {};
    }

    const auto& t = m_tracks[index.row()];
    switch (role) {
    case IdRole: return static_cast<qint64>(t.id);
    case DiscNumberRole: return t.discNumber;
    case TrackNumberRole: return t.trackNumber;
    case TitleRole: return t.title;
    case ArtistRole: return t.artist;
    case DurationMsRole: return static_cast<qint64>(t.durationMs);
    case DurationTextRole: return formatDuration(t.durationMs);
    case QualityBadgeRole: return formatQuality(t);
    case IsLovedRole: return t.isLoved;
    case IsPlayingTrackRole: return t.id == m_activeTrackId;
    default: return {};
    }
}

QHash<int, QByteArray> TrackListModel::roleNames() const {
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
        {IsPlayingTrackRole, "isPlayingTrack"}
    };
}

QVariantMap TrackListModel::get(int row) const {
    QVariantMap m;
    if (row < 0 || row >= m_tracks.size()) {
        return m;
    }
    const auto& t = m_tracks[row];
    m.insert(QStringLiteral("trackId"), static_cast<qint64>(t.id));
    m.insert(QStringLiteral("discNumber"), t.discNumber);
    m.insert(QStringLiteral("trackNumber"), t.trackNumber);
    m.insert(QStringLiteral("title"), t.title);
    m.insert(QStringLiteral("artist"), t.artist);
    m.insert(QStringLiteral("durationMs"), static_cast<qint64>(t.durationMs));
    m.insert(QStringLiteral("durationText"), formatDuration(t.durationMs));
    m.insert(QStringLiteral("qualityBadge"), formatQuality(t));
    m.insert(QStringLiteral("isLoved"), t.isLoved);
    m.insert(QStringLiteral("isPlayingTrack"), t.id == m_activeTrackId);
    return m;
}

void TrackListModel::setTracks(const QVector<core::TrackInfo>& tracks) {
    beginResetModel();
    m_tracks = tracks;
    endResetModel();
    emit countChanged();
}

void TrackListModel::setActiveTrackId(std::int64_t trackId) {
    if (m_activeTrackId == trackId) {
        return;
    }
    m_activeTrackId = trackId;
    if (!m_tracks.isEmpty()) {
        emit dataChanged(index(0), index(static_cast<int>(m_tracks.size()) - 1), {IsPlayingTrackRole});
    }
}

void TrackListModel::updateTrackLoved(std::int64_t trackId, bool isLoved) {
    for (int i = 0; i < m_tracks.size(); ++i) {
        if (m_tracks[i].id == trackId) {
            m_tracks[i].isLoved = isLoved;
            emit dataChanged(index(i), index(i), {IsLovedRole});
            return;
        }
    }
}

QString TrackListModel::formatDuration(std::int64_t ms) {
    const std::int64_t totalSec = ms / 1000;
    const std::int64_t mins = totalSec / 60;
    const std::int64_t secs = totalSec % 60;
    return QStringLiteral("%1:%2").arg(mins).arg(secs, 2, 10, QLatin1Char('0'));
}

QString TrackListModel::formatQuality(const core::TrackInfo& t) {
    if (t.sampleRate > 0 && t.bitDepth > 0 && t.codec != QStringLiteral("MP3")) {
        const double khz = static_cast<double>(t.sampleRate) / 1000.0;
        return QStringLiteral("%1 · %2-bit / %3 kHz")
            .arg(t.codec)
            .arg(t.bitDepth)
            .arg(khz, 0, 'f', (t.sampleRate % 1000 == 0) ? 0 : 1);
    }
    return t.codec;
}

} // namespace ui
