#pragma once

#include "core/Types.h"

#include <QAbstractListModel>
#include <QStringList>
#include <QVariantList>
#include <QVector>

namespace ui {

class AlbumListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(int sortMode READ sortMode WRITE setSortMode NOTIFY filterOrSortChanged)
    Q_PROPERTY(bool favoritesOnly READ favoritesOnly WRITE setFavoritesOnly NOTIFY filterOrSortChanged)
    Q_PROPERTY(QString artistFilter READ artistFilter WRITE setArtistFilter NOTIFY filterOrSortChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY filterOrSortChanged)
    Q_PROPERTY(QStringList artists READ artists NOTIFY artistsChanged)
    Q_PROPERTY(QVariantList groupedAlbums READ groupedAlbums NOTIFY groupedAlbumsChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        TitleRole,
        ArtistRole,
        YearRole,
        CoverUrlRole,
        AccentColorRole,
        AmbientColorRole,
        IsFavoriteRole,
        TrackCountRole,
        TotalDurationTextRole,
        SourceTypeRole
    };

    explicit AlbumListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setAlbums(const QVector<core::AlbumInfo>& albums);
    void updateAlbumFavorite(std::int64_t albumId, bool isFavorite);

    int sortMode() const { return static_cast<int>(m_sortMode); }
    void setSortMode(int mode);

    bool favoritesOnly() const { return m_favoritesOnly; }
    void setFavoritesOnly(bool only);

    QString artistFilter() const { return m_artistFilter; }
    void setArtistFilter(const QString& artist);

    QString searchQuery() const { return m_searchQuery; }
    void setSearchQuery(const QString& query);

    QStringList artists() const { return m_artists; }
    QVariantList groupedAlbums() const { return m_groupedAlbums; }

signals:
    void countChanged();
    void filterOrSortChanged();
    void artistsChanged();
    void groupedAlbumsChanged();

private:
    void rebuildFiltered();
    void rebuildGrouped();
    static QString formatTotalDuration(std::int64_t ms);

    QVector<core::AlbumInfo> m_allAlbums;
    QVector<core::AlbumInfo> m_filtered;
    QVariantList m_groupedAlbums;
    QStringList m_artists;
    core::AlbumSortMode m_sortMode = core::AlbumSortMode::FavoriteFirst;
    bool m_favoritesOnly = false;
    QString m_artistFilter;
    QString m_searchQuery;
};

} // namespace ui
