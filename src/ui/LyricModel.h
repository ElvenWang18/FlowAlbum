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

    // Chinese display script mode: "original" | "simplified" | "traditional"
    Q_PROPERTY(QString chineseMode READ chineseMode WRITE setChineseMode NOTIFY chineseModeChanged)

    // Manual multi-source candidate search state & results
    Q_PROPERTY(bool isSearching READ isSearchingCandidates NOTIFY candidatesChanged)
    Q_PROPERTY(bool isSearchingCandidates READ isSearchingCandidates NOTIFY candidatesChanged)
    Q_PROPERTY(QString candidateStatusText READ candidateStatusText NOTIFY candidatesChanged)
    Q_PROPERTY(QVariantList candidateResults READ candidateResults NOTIFY candidatesChanged)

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

    QString chineseMode() const { return m_chineseMode; }
    void setChineseMode(const QString& mode);

    bool isSearchingCandidates() const { return m_isSearchingCandidates; }
    QString candidateStatusText() const { return m_candidateStatusText; }
    QVariantList candidateResults() const { return m_candidateResults; }

    void setCandidateSearching(bool searching, const QString& statusText = {});
    void setCandidateResults(const QVector<lyrics::LyricCandidate>& candidates,
                             const QString& statusText = {});
    void clearCandidates();
    lyrics::LyricCandidate candidateAt(int index) const;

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
    QString sourcePath() const { return m_doc.sourcePath; }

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
    void chineseModeChanged();
    void candidatesChanged();

private:
    int findLineIndexForPosition(qint64 effectiveMs) const;
    double computeLineProgress(int idx, qint64 effectiveMs) const;
    QString applyChineseMode(const QString& text) const;
    void rebuildDisplayCache();

    lyrics::LyricDocument m_doc;
    QVector<QString> m_displayTexts;
    QVector<QString> m_displayTranslations;
    QVector<QVariantList> m_cachedWordLists;

    QString m_chineseMode = QStringLiteral("original");

    bool m_isSearchingCandidates = false;
    QString m_candidateStatusText;
    QVector<lyrics::LyricCandidate> m_candidates;
    QVariantList m_candidateResults;

    bool m_isLoading = false;
    int m_userOffsetMs = 0;
    int m_activeLineIndex = -1;
    qint64 m_lastRawPositionMs = 0;
    qint64 m_effectivePositionMs = 0;
    double m_activeLineProgress = 0.0;
};

} // namespace ui
