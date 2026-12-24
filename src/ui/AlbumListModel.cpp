#include "AlbumListModel.h"

#include <QHash>
#include <QSet>
#include <QUrl>
#include <QVariantMap>
#include <algorithm>

namespace ui {

AlbumListModel::AlbumListModel(QObject* parent)
    : QAbstractListModel(parent) {}

int AlbumListModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(m_filtered.size());
}

QVariant AlbumListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_filtered.size()) {
        return {};
    }

    const auto& a = m_filtered[index.row()];
    switch (role) {
    case IdRole: return static_cast<qint64>(a.id);
    case TitleRole: return a.title;
    case ArtistRole: return a.artist;
    case YearRole: return a.year;
    case CoverUrlRole: return a.coverPath.isEmpty() ? QString() : QUrl::fromLocalFile(a.coverPath).toString();
    case AccentColorRole: return a.accentColor;
    case AmbientColorRole: return a.ambientColor;
    case IsFavoriteRole: return a.isFavorite;
    case TrackCountRole: return a.trackCount;
    case TotalDurationTextRole: return formatTotalDuration(a.totalDurationMs);
    case SourceTypeRole: return a.sourceType;
    default: return {};
    }
}

QHash<int, QByteArray> AlbumListModel::roleNames() const {
    return {
        {IdRole, "albumId"},
        {TitleRole, "title"},
        {ArtistRole, "artist"},
        {YearRole, "year"},
        {CoverUrlRole, "coverUrl"},
        {AccentColorRole, "accentColor"},
        {AmbientColorRole, "ambientColor"},
        {IsFavoriteRole, "isFavorite"},
        {TrackCountRole, "trackCount"},
        {TotalDurationTextRole, "totalDurationText"},
        {SourceTypeRole, "sourceType"}
    };
}

void AlbumListModel::setAlbums(const QVector<core::AlbumInfo>& albums) {
    m_allAlbums = albums;

    QSet<QString> artistSet;
    for (const auto& a : m_allAlbums) {
        if (!a.artist.isEmpty()) {
            artistSet.insert(a.artist);
        }
    }
    QStringList sortedArtists = artistSet.values();
    sortedArtists.sort(Qt::CaseInsensitive);
    m_artists = sortedArtists;
    emit artistsChanged();

    rebuildFiltered();
}

void AlbumListModel::updateAlbumFavorite(std::int64_t albumId, bool isFavorite) {
    for (auto& a : m_allAlbums) {
        if (a.id == albumId) {
            a.isFavorite = isFavorite;
            break;
        }
    }
    rebuildFiltered();
}

void AlbumListModel::setSortMode(int mode) {
    const auto next = static_cast<core::AlbumSortMode>(std::clamp(mode, 0, 4));
    if (m_sortMode == next) {
        return;
    }
    m_sortMode = next;
    rebuildFiltered();
    emit filterOrSortChanged();
}

void AlbumListModel::setFavoritesOnly(bool only) {
    if (m_favoritesOnly == only) {
        return;
    }
    m_favoritesOnly = only;
    rebuildFiltered();
    emit filterOrSortChanged();
}

void AlbumListModel::setArtistFilter(const QString& artist) {
    if (m_artistFilter == artist) {
        return;
    }
    m_artistFilter = artist;
    rebuildFiltered();
    emit filterOrSortChanged();
}

void AlbumListModel::setSearchQuery(const QString& query) {
    const QString trimmed = query.trimmed();
    if (m_searchQuery == trimmed) {
        return;
    }
    m_searchQuery = trimmed;
    rebuildFiltered();
    emit filterOrSortChanged();
}

void AlbumListModel::rebuildFiltered() {
    beginResetModel();
    m_filtered.clear();
    m_filtered.reserve(m_allAlbums.size());

    for (const auto& a : m_allAlbums) {
        if (m_favoritesOnly && !a.isFavorite) {
            continue;
        }
        if (!m_artistFilter.isEmpty() && a.artist != m_artistFilter) {
            continue;
        }
        if (!m_searchQuery.isEmpty()) {
            const bool hitTitle = a.title.contains(m_searchQuery, Qt::CaseInsensitive);
            const bool hitArtist = a.artist.contains(m_searchQuery, Qt::CaseInsensitive);
            const bool hitYear = (a.year > 0 && QString::number(a.year).contains(m_searchQuery));
            if (!hitTitle && !hitArtist && !hitYear) {
                continue;
            }
        }
        m_filtered.push_back(a);
    }

    std::stable_sort(m_filtered.begin(), m_filtered.end(), [this](const core::AlbumInfo& lhs, const core::AlbumInfo& rhs) {
        switch (m_sortMode) {
        case core::AlbumSortMode::FavoriteFirst:
            if (lhs.isFavorite != rhs.isFavorite) return lhs.isFavorite > rhs.isFavorite;
            if (lhs.year != rhs.year) return lhs.year > rhs.year;
            return lhs.title.compare(rhs.title, Qt::CaseInsensitive) < 0;
        case core::AlbumSortMode::YearDesc:
            if (lhs.year != rhs.year) return lhs.year > rhs.year;
            return lhs.title.compare(rhs.title, Qt::CaseInsensitive) < 0;
        case core::AlbumSortMode::YearAsc: {
            const int ly = lhs.year > 0 ? lhs.year : 9999;
            const int ry = rhs.year > 0 ? rhs.year : 9999;
            if (ly != ry) return ly < ry;
            return lhs.title.compare(rhs.title, Qt::CaseInsensitive) < 0;
        }
        case core::AlbumSortMode::ArtistAsc: {
            const int cmp = lhs.artist.compare(rhs.artist, Qt::CaseInsensitive);
            if (cmp != 0) return cmp < 0;
            if (lhs.year != rhs.year) return lhs.year < rhs.year;
            return lhs.title.compare(rhs.title, Qt::CaseInsensitive) < 0;
        }
        case core::AlbumSortMode::TitleAsc:
            return lhs.title.compare(rhs.title, Qt::CaseInsensitive) < 0;
        }
        return false;
    });

    endResetModel();
    rebuildGrouped();
    emit countChanged();
}

void AlbumListModel::rebuildGrouped() {
    QVariantList groups;
    QHash<QString, int> groupIndexByTitle;
    QVector<QString> groupTitles;
    QVector<QVariantList> groupBuckets;

    auto groupKeyFor = [this](const core::AlbumInfo& a) -> QString {
        switch (m_sortMode) {
        case core::AlbumSortMode::FavoriteFirst:
            if (a.isFavorite) return QStringLiteral("偏爱");
            return a.year > 0 ? QString::number(a.year) : QStringLiteral("未标注年份");
        case core::AlbumSortMode::YearDesc:
        case core::AlbumSortMode::YearAsc:
            return a.year > 0 ? QString::number(a.year) : QStringLiteral("未标注年份");
        case core::AlbumSortMode::ArtistAsc:
            return a.artist.isEmpty() ? QStringLiteral("未知歌手") : a.artist;
        case core::AlbumSortMode::TitleAsc: {
            const QString t = a.title.trimmed();
            if (t.isEmpty()) return QStringLiteral("#");
            const QChar ch = t.at(0).toUpper();
            if (ch >= QLatin1Char('A') && ch <= QLatin1Char('Z')) {
                return QString(ch);
            }
            if (ch.isDigit()) {
                return QStringLiteral("0–9");
            }
            return QStringLiteral("中文及其他");
        }
        }
        return QStringLiteral("全部");
    };

    for (const auto& a : m_filtered) {
        const QString key = groupKeyFor(a);
        int idx = groupIndexByTitle.value(key, -1);
        if (idx < 0) {
            idx = static_cast<int>(groupTitles.size());
            groupIndexByTitle.insert(key, idx);
            groupTitles.push_back(key);
            groupBuckets.push_back(QVariantList{});
        }

        QVariantMap item;
        item.insert(QStringLiteral("albumId"), static_cast<qint64>(a.id));
        item.insert(QStringLiteral("title"), a.title);
        item.insert(QStringLiteral("artist"), a.artist);
        item.insert(QStringLiteral("year"), a.year);
        item.insert(QStringLiteral("coverUrl"), a.coverPath.isEmpty() ? QString() : QUrl::fromLocalFile(a.coverPath).toString());
        item.insert(QStringLiteral("accentColor"), a.accentColor);
        item.insert(QStringLiteral("isFavorite"), a.isFavorite);
        item.insert(QStringLiteral("trackCount"), a.trackCount);
        groupBuckets[idx].push_back(std::move(item));
    }

    groups.reserve(groupTitles.size());
    for (int i = 0; i < groupTitles.size(); ++i) {
        QVariantMap g;
        g.insert(QStringLiteral("title"), groupTitles[i]);
        g.insert(QStringLiteral("albums"), groupBuckets[i]);
        groups.push_back(std::move(g));
    }

    m_groupedAlbums = std::move(groups);
    emit groupedAlbumsChanged();
}

QString AlbumListModel::formatTotalDuration(std::int64_t ms) {
    const std::int64_t totalMinutes = (ms + 30000) / 60000;
    if (totalMinutes < 60) {
        return QStringLiteral("%1 分钟").arg(totalMinutes);
    }
    return QStringLiteral("%1 小时 %2 分钟").arg(totalMinutes / 60).arg(totalMinutes % 60);
}

} // namespace ui
