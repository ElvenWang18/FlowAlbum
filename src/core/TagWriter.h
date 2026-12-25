#pragma once

#include <QByteArray>
#include <QHash>
#include <QMutex>
#include <QString>
#include <QStringList>

namespace core {

struct TagWritePayload {
    QString title;
    QString artist;
    QString album;
    QString albumArtist;
    int year = 0;
    int trackNumber = 0;
    int discNumber = 1;
    int discTotal = 1;
    QByteArray coverImageBytes;
    QString coverMime;
    QString lyrics;
    bool writeCover = false;
    bool writeLyrics = false;
};

class TagWriter {
public:
    static bool isAvailable();
    static bool isWritableFormat(const QString& filePath);

    // Atomically writes metadata, optional cover art, and optional lyrics to an audio file.
    // Never corrupts the original file: copies to a sibling temp file, writes via TagLib 2.0,
    // validates the output, then atomically replaces the destination.
    // Returns false and populates outError if the track is a virtual CUE track, locked, or unsupported.
    static bool writeTagsAtomic(const QString& filePath,
                                const TagWritePayload& payload,
                                QString* outError = nullptr,
                                bool* outFileLocked = nullptr);
};

// Thread-safe queue for audio files that could not be written immediately because they were
// currently open by the audio playback engine. Flush on track change or playback stop.
class DeferredTagWriteQueue {
public:
    static DeferredTagWriteQueue& instance();

    void enqueue(const QString& filePath, const TagWritePayload& payload);
    bool hasPending(const QString& filePath) const;
    int pendingCount() const;

    // Flushes a single deferred file (if queued). Returns true if written or not queued.
    bool flushFile(const QString& filePath, QString* outError = nullptr);

    // Attempts to flush all queued files. Returns the number of files successfully written.
    int flushAll(QStringList* outErrors = nullptr);

    void clear();

private:
    DeferredTagWriteQueue() = default;
    static QString normalizeKey(const QString& filePath);

    mutable QMutex m_mutex;
    QHash<QString, TagWritePayload> m_pending;
};

} // namespace core
