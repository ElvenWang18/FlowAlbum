#pragma once

#include "lyrics/LyricTypes.h"

#include <QAbstractListModel>
#include <QString>
#include <QVariantList>
#include <QVector>

namespace ui {

class LyricModel : public QAbstractListModel {
    Q_OBJECT

    Q_PROPERTY(int count READ rowCount NOTIFY documentChanged)
    Q_PROPERTY(int activeLineIndex READ activeLineIndex NOTIFY activeLineChanged)
    Q_PROPERTY(qint64 currentPositionMs READ currentPositionMs NOTIFY playbackTickChanged)
    Q_PROPERTY(double activeLineProgress READ activeLineProgress NOTIFY playbackTickChanged)

    Q_PROPERTY(bool isLoading READ isLoading NOTIFY loadingChanged)
    Q_PROPERTY(bool hasLyrics READ hasLyrics NOTIFY documentChanged)
    Q_PROPERTY(bool isSynced READ isSynced NOTIFY documentChanged)
    Q_PROPERTY(bool isWordByWord READ isWordByWord NOTIFY documentChanged)
    Q_PROPERTY(bool hasTranslation READ hasTranslation NOTIFY documentChanged)
    Q_PROPERTY(bool hasRomaji READ hasRomaji NOTIFY documentChanged)
    Q_PROPERTY(bool isInstrumental READ isInstrumental NOTIFY documentChanged)
    Q_PROPERTY(int offsetMs READ offsetMs NOTIFY offsetChanged)
    Q_PROPERTY(QString sourceLabel READ sourceLabel NOTIFY documentChanged)

    // Fast pre-bound active & next line properties for DesktopLyricWindow (O(1), zero JS lookup)
    Q_PROPERTY(QString activeLineText READ activeLineText NOTIFY activeLineChanged)
    Q_PROPERTY(QString activeLineTranslation READ activeLineTranslation NOTIFY activeLineChanged)
    Q_PROPERTY(QString activeLineRomaji READ activeLineRomaji NOTIFY activeLineChanged)
    Q_PROPERTY(bool activeLineIsInterlude READ activeLineIsInterlude NOTIFY activeLineChanged)
    Q_PROPERTY(QVariantList activeLineWords READ activeLineWords NOTIFY activeLineChanged)
    Q_PROPERTY(QString nextLineText READ nextLineText NOTIFY activeLineChanged)
    Q_PROPERTY(QString nextLineTranslation READ nextLineTranslation NOTIFY activeLineChanged)
    Q_PROPERTY(QString nextLineRomaji READ nextLineRomaji NOTIFY activeLineChanged)

public:
    enum Roles {
        StartMsRole = Qt::UserRole + 1,
        EndMsRole,
        TextRole,
        TranslationRole,
        RomajiRole,
        IsInterludeRole,
        HasWordsRole,
        WordsRole
    };

    explicit LyricModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setLoading(bool loading);
    void setDocument(const lyrics::LyricDocument& doc);
    void clear();
    void setUserOffsetMs(int offsetMs);
    void updatePlaybackPosition(qint64 rawPositionMs);

    int activeLineIndex() const { return m_activeLineIndex; }
    qint64 currentPositionMs() const { return m_effectivePositionMs; }
    double activeLineProgress() const { return m_activeLineProgress; }

    bool isLoading() const { return m_isLoading; }
    bool hasLyrics() const { return !m_doc.lines.isEmpty(); }
    bool isSynced() const { return m_doc.isSynced; }
    bool isWordByWord() const { return m_doc.isWordByWord; }
    bool hasTranslation() const { return m_doc.hasTranslation; }
    bool hasRomaji() const { return m_doc.hasRomaji; }
    bool isInstrumental() const { return m_doc.isInstrumental; }
    int offsetMs() const { return m_userOffsetMs; }
    QString sourceLabel() const;

    QString activeLineText() const;
    QString activeLineTranslation() const;
    QString activeLineRomaji() const;
    bool activeLineIsInterlude() const;
    QVariantList activeLineWords() const;
    QString nextLineText() const;
    QString nextLineTranslation() const;
    QString nextLineRomaji() const;

    Q_INVOKABLE qint64 seekTargetForLine(int row) const;

signals:
    void loadingChanged();
    void documentChanged();
    void activeLineChanged();
    void playbackTickChanged();
    void offsetChanged();

private:
    int findLineIndexForPosition(qint64 effectiveMs) const;
    double computeLineProgress(int idx, qint64 effectiveMs) const;

    lyrics::LyricDocument m_doc;
    QVector<QVariantList> m_cachedWordLists;

    bool m_isLoading = false;
    int m_userOffsetMs = 0;
    int m_activeLineIndex = -1;
    qint64 m_lastRawPositionMs = 0;
    qint64 m_effectivePositionMs = 0;
    double m_activeLineProgress = 0.0;
};

} // namespace ui
