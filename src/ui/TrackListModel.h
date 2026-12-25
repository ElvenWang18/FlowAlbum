#pragma once

#include "core/Types.h"

#include <QAbstractListModel>
#include <QVector>

namespace ui {

class TrackListModel : public QAbstractListModel {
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
        IsPlayingTrackRole
    };

    explicit TrackListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE QVariantMap get(int row) const;

    void setTracks(const QVector<core::TrackInfo>& tracks);
    void setActiveTrackId(std::int64_t trackId);
    void updateTrackLoved(std::int64_t trackId, bool isLoved);
    const QVector<core::TrackInfo>& tracks() const { return m_tracks; }

signals:
    void countChanged();

private:
    static QString formatDuration(std::int64_t ms);
    static QString formatQuality(const core::TrackInfo& t);

    QVector<core::TrackInfo> m_tracks;
    std::int64_t m_activeTrackId = 0;
};

} // namespace ui
