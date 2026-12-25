#pragma once

#include "cd/CdTypes.h"
#include "core/Types.h"

#include <QAbstractListModel>
#include <QVariantMap>
#include <QVector>

#include <cstdint>

namespace ui {

// Track list model for an active physical Audio CD, sharing identical role names with TrackListModel
// so AlbumDetailView renders local albums and physical CDs through one unified arc/flat UI.
class CdTrackListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        DiscNumberRole,
        TrackNumberRole,
        TitleRole,
        ArtistRole,
        DurationMsRole,
        DurationTextRole,
        QualityBadgeRole,
        IsLovedRole,
        IsPlayingTrackRole,
        RipProgressRole,
        IsRippedRole
    };

    explicit CdTrackListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE QVariantMap get(int row) const;

    void setTracks(const QVector<core::TrackInfo>& tracks);
    void setActiveTrackId(std::int64_t trackId);
    void setTrackRipProgress(int row, double progress);
    void resetRipProgress();

    const QVector<core::TrackInfo>& tracks() const { return m_tracks; }

signals:
    void countChanged();

private:
    static QString formatDuration(std::int64_t ms);

    QVector<core::TrackInfo> m_tracks;
    QVector<double> m_ripProgress;
    std::int64_t m_activeTrackId = 0;
};

} // namespace ui
