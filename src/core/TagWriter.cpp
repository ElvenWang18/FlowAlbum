#include "TagWriter.h"

#include "Types.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMutexLocker>
#include <QSet>
#include <QUuid>

#include <algorithm>
#include <mutex>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#ifdef FLOWALBUM_HAS_TAGLIB
#include <aifffile.h>
#include <apefile.h>
#include <apetag.h>
#include <asfattribute.h>
#include <asffile.h>
#include <asftag.h>
#include <attachedpictureframe.h>
#include <dsffile.h>
#include <fileref.h>
#include <flacfile.h>
#include <flacpicture.h>
#include <id3v2.h>
#include <id3v2framefactory.h>
#include <id3v2tag.h>
#include <mp4coverart.h>
#include <mp4file.h>
#include <mp4item.h>
#include <mp4tag.h>
#include <mpegfile.h>
#include <opusfile.h>
#include <tag.h>
#include <tbytevector.h>
#include <tpropertymap.h>
#include <tstring.h>
#include <tstringlist.h>
#include <tvariant.h>
#include <unsynchronizedlyricsframe.h>
#include <vorbisfile.h>
#include <wavfile.h>
#include <wavpackfile.h>
#include <xiphcomment.h>
#endif

namespace core {

namespace {

bool isVirtualCueTrackPath(const QString& filePath) {
    return filePath.contains(QStringLiteral("|cue:"), Qt::CaseInsensitive);
}

QString detectImageMime(const QByteArray& bytes, const QString& hintedMime) {
    if (!hintedMime.trimmed().isEmpty()) {
        return hintedMime.trimmed();
    }
    if (bytes.size() >= 8 &&
        static_cast<unsigned char>(bytes[0]) == 0x89 &&
        bytes[1] == 'P' && bytes[2] == 'N' && bytes[3] == 'G') {
        return QStringLiteral("image/png");
    }
    if (bytes.size() >= 12 && bytes.left(4) == "RIFF" && bytes.mid(8, 4) == "WEBP") {
        return QStringLiteral("image/webp");
    }
    return QStringLiteral("image/jpeg");
}

#ifdef _WIN32
bool testFileWritableUnlocked(const QString& filePath, QString* outError, bool* outLocked) {
    const std::wstring wpath = QDir::toNativeSeparators(filePath).toStdWString();
    HANDLE h = CreateFileW(
        wpath.c_str(),
        GENERIC_READ | GENERIC_WRITE,
        0, // Exclusive check to ensure audio engine / another process does not hold it open
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        const bool locked = (err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION);
        if (outLocked) *outLocked = locked;
        if (outError) {
            if (locked) {
                *outError = QStringLiteral("文件正被播放器或其他程序占用，已暂停写入");
            } else if (err == ERROR_ACCESS_DENIED) {
                *outError = QStringLiteral("没有权限写入该文件（可能为只读）");
            } else {
                *outError = QStringLiteral("无法打开目标音频文件（错误码 %1）").arg(static_cast<qulonglong>(err));
            }
        }
        return false;
    }
    CloseHandle(h);
    return true;
}

bool atomicReplaceFile(const QString& tmpPath, const QString& dstPath, QString* outError, bool* outLocked) {
    const std::wstring wTmp = QDir::toNativeSeparators(tmpPath).toStdWString();
    const std::wstring wDst = QDir::toNativeSeparators(dstPath).toStdWString();
    if (MoveFileExW(wTmp.c_str(), wDst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return true;
    }
    const DWORD err = GetLastError();
    const bool locked = (err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION);
    if (outLocked) *outLocked = locked;
    if (outError) {
        if (locked) {
            *outError = QStringLiteral("替换目标文件失败：文件正被占用");
        } else {
            *outError = QStringLiteral("原子替换音频文件失败（错误码 %1）").arg(static_cast<qulonglong>(err));
        }
    }
    return false;
}
#else
bool testFileWritableUnlocked(const QString& filePath, QString* outError, bool* outLocked) {
    QFile f(filePath);
    if (!f.open(QIODevice::ReadWrite)) {
        if (outLocked) *outLocked = false;
        if (outError) *outError = QStringLiteral("无法以读写模式打开文件");
        return false;
    }
    f.close();
    return true;
}

bool atomicReplaceFile(const QString& tmpPath, const QString& dstPath, QString* outError, bool* outLocked) {
    QFile::remove(dstPath);
    if (QFile::rename(tmpPath, dstPath)) {
        return true;
    }
    if (outLocked) *outLocked = false;
    if (outError) *outError = QStringLiteral("替换目标音频文件失败");
    return false;
}
#endif

#ifdef FLOWALBUM_HAS_TAGLIB

void ensureTagLibUtf8Defaults() {
    static std::once_flag once;
    std::call_once(once, []() {
        TagLib::ID3v2::FrameFactory::instance()->setDefaultTextEncoding(TagLib::String::UTF8);
    });
}

TagLib::String toTagString(const QString& s) {
    const QByteArray utf8 = s.toUtf8();
    return TagLib::String(utf8.constData(), TagLib::String::UTF8);
}

TagLib::FileName toTagFileName(const QString& path) {
#ifdef _WIN32
    return TagLib::FileName(QDir::toNativeSeparators(path).toStdWString().c_str());
#else
    return QFile::encodeName(path).constData();
#endif
}

TagLib::ByteVector toByteVector(const QByteArray& bytes) {
    return TagLib::ByteVector(bytes.constData(), static_cast<unsigned int>(bytes.size()));
}

TagLib::VariantMap buildComplexPictureMap(const QByteArray& imageBytes, const QString& mime) {
    TagLib::VariantMap pic;
    pic.insert("data", toByteVector(imageBytes));
    pic.insert("mimeType", toTagString(mime));
    pic.insert("description", TagLib::String("Cover", TagLib::String::UTF8));
    pic.insert("pictureType", TagLib::String("Front Cover", TagLib::String::UTF8));
    return pic;
}

TagLib::FLAC::Picture* buildFlacPicture(const QByteArray& imageBytes, const QString& mime) {
    auto* pic = new TagLib::FLAC::Picture();
    pic->setType(TagLib::FLAC::Picture::FrontCover);
    pic->setMimeType(toTagString(mime));
    pic->setDescription(TagLib::String("Cover", TagLib::String::UTF8));
    pic->setData(toByteVector(imageBytes));

    QImage img;
    if (img.loadFromData(imageBytes)) {
        pic->setWidth(img.width());
        pic->setHeight(img.height());
        pic->setColorDepth(img.depth());
    }
    return pic;
}

void writeId3v2CoverAndLyrics(TagLib::ID3v2::Tag* id3,
                              const TagWritePayload& payload,
                              const QString& resolvedMime) {
    if (!id3) return;

    if (payload.writeCover && !payload.coverImageBytes.isEmpty()) {
        id3->removeFrames("APIC");
        auto* apic = new TagLib::ID3v2::AttachedPictureFrame();
        apic->setTextEncoding(TagLib::String::UTF8);
        apic->setMimeType(toTagString(resolvedMime));
        apic->setType(TagLib::ID3v2::AttachedPictureFrame::FrontCover);
        apic->setDescription(TagLib::String());
        apic->setPicture(toByteVector(payload.coverImageBytes));
        id3->addFrame(apic);
    }

    if (payload.writeLyrics) {
        id3->removeFrames("USLT");
        if (!payload.lyrics.trimmed().isEmpty()) {
            auto* uslt = new TagLib::ID3v2::UnsynchronizedLyricsFrame(TagLib::String::UTF8);
            uslt->setLanguage("zho");
            uslt->setDescription(TagLib::String());
            uslt->setText(toTagString(payload.lyrics));
            id3->addFrame(uslt);
        }
    }
}

void writeXiphLyrics(TagLib::Ogg::XiphComment* xiph, const TagWritePayload& payload) {
    if (!xiph || !payload.writeLyrics) return;
    xiph->removeFields("LYRICS");
    xiph->removeFields("UNSYNCEDLYRICS");
    if (!payload.lyrics.trimmed().isEmpty()) {
        xiph->addField("LYRICS", toTagString(payload.lyrics), true);
    }
}

void applyCommonProperties(TagLib::File* file, const TagWritePayload& payload) {
    if (!file) return;

    TagLib::PropertyMap props = file->properties();

    if (!payload.title.isEmpty()) {
        props.replace("TITLE", TagLib::StringList(toTagString(payload.title)));
    }
    if (!payload.artist.isEmpty()) {
        props.replace("ARTIST", TagLib::StringList(toTagString(payload.artist)));
    }
    if (!payload.album.isEmpty()) {
        props.replace("ALBUM", TagLib::StringList(toTagString(payload.album)));
    }
    if (!payload.albumArtist.isEmpty()) {
        props.replace("ALBUMARTIST", TagLib::StringList(toTagString(payload.albumArtist)));
    }
    if (payload.year > 0) {
        props.replace("DATE", TagLib::StringList(toTagString(QString::number(payload.year))));
    }
    if (payload.trackNumber > 0) {
        props.replace("TRACKNUMBER", TagLib::StringList(toTagString(QString::number(payload.trackNumber))));
    }
    if (payload.discNumber > 0) {
        const QString discText = (payload.discTotal > 1)
                                     ? QStringLiteral("%1/%2").arg(payload.discNumber).arg(payload.discTotal)
                                     : QString::number(payload.discNumber);
        props.replace("DISCNUMBER", TagLib::StringList(toTagString(discText)));
    }

    file->setProperties(props);

    if (TagLib::Tag* basicTag = file->tag()) {
        if (!payload.title.isEmpty()) basicTag->setTitle(toTagString(payload.title));
        if (!payload.artist.isEmpty()) basicTag->setArtist(toTagString(payload.artist));
        if (!payload.album.isEmpty()) basicTag->setAlbum(toTagString(payload.album));
        if (payload.year > 0) basicTag->setYear(static_cast<unsigned int>(payload.year));
        if (payload.trackNumber > 0) basicTag->setTrack(static_cast<unsigned int>(payload.trackNumber));
    }
}

bool writeWithTagLib(const QString& tmpFilePath, const TagWritePayload& payload, QString* outError) {
    ensureTagLibUtf8Defaults();

    TagLib::FileRef ref(toTagFileName(tmpFilePath), false);
    if (ref.isNull() || !ref.file() || !ref.file()->isValid()) {
        if (outError) {
            *outError = QStringLiteral("TagLib 无法解析该音频容器格式");
        }
        return false;
    }

    TagLib::File* file = ref.file();
    const QString resolvedMime = detectImageMime(payload.coverImageBytes, payload.coverMime);

    applyCommonProperties(file, payload);

    bool saved = false;

    if (auto* flac = dynamic_cast<TagLib::FLAC::File*>(file)) {
        if (payload.writeCover && !payload.coverImageBytes.isEmpty()) {
            flac->removePictures();
            flac->addPicture(buildFlacPicture(payload.coverImageBytes, resolvedMime));
        }
        if (payload.writeLyrics) {
            writeXiphLyrics(flac->xiphComment(true), payload);
        }
        saved = flac->save();
    } else if (auto* mpeg = dynamic_cast<TagLib::MPEG::File*>(file)) {
        TagLib::ID3v2::Tag* id3 = mpeg->ID3v2Tag(true);
        writeId3v2CoverAndLyrics(id3, payload, resolvedMime);
        saved = mpeg->save(TagLib::MPEG::File::ID3v2, TagLib::File::StripNone, TagLib::ID3v2::v4);
    } else if (auto* mp4 = dynamic_cast<TagLib::MP4::File*>(file)) {
        if (TagLib::MP4::Tag* tag = mp4->tag()) {
            if (payload.discNumber > 0) {
                tag->setItem("disk", TagLib::MP4::Item(payload.discNumber, std::max(payload.discNumber, payload.discTotal)));
            }
            if (payload.writeCover && !payload.coverImageBytes.isEmpty()) {
                const TagLib::MP4::CoverArt::Format fmt =
                    resolvedMime.contains(QStringLiteral("png"), Qt::CaseInsensitive)
                        ? TagLib::MP4::CoverArt::PNG
                        : TagLib::MP4::CoverArt::JPEG;
                TagLib::MP4::CoverArtList covers;
                covers.append(TagLib::MP4::CoverArt(fmt, toByteVector(payload.coverImageBytes)));
                tag->setItem("covr", TagLib::MP4::Item(covers));
            }
            if (payload.writeLyrics) {
                if (payload.lyrics.trimmed().isEmpty()) {
                    tag->removeItem("\251lyr");
                } else {
                    tag->setItem("\251lyr", TagLib::StringList(toTagString(payload.lyrics)));
                }
            }
        }
        saved = mp4->save();
    } else if (auto* vorbis = dynamic_cast<TagLib::Ogg::Vorbis::File*>(file)) {
        if (TagLib::Ogg::XiphComment* xiph = vorbis->tag()) {
            if (payload.writeCover && !payload.coverImageBytes.isEmpty()) {
                xiph->removeAllPictures();
                xiph->addPicture(buildFlacPicture(payload.coverImageBytes, resolvedMime));
            }
            writeXiphLyrics(xiph, payload);
        }
        saved = vorbis->save();
    } else if (auto* opus = dynamic_cast<TagLib::Ogg::Opus::File*>(file)) {
        if (TagLib::Ogg::XiphComment* xiph = opus->tag()) {
            if (payload.writeCover && !payload.coverImageBytes.isEmpty()) {
                xiph->removeAllPictures();
                xiph->addPicture(buildFlacPicture(payload.coverImageBytes, resolvedMime));
            }
            writeXiphLyrics(xiph, payload);
        }
        saved = opus->save();
    } else if (auto* ape = dynamic_cast<TagLib::APE::File*>(file)) {
        if (TagLib::APE::Tag* apeTag = ape->APETag(true)) {
            if (payload.writeCover && !payload.coverImageBytes.isEmpty()) {
                TagLib::List<TagLib::VariantMap> pics;
                pics.append(buildComplexPictureMap(payload.coverImageBytes, resolvedMime));
                apeTag->setComplexProperties("PICTURE", pics);
            }
            if (payload.writeLyrics) {
                apeTag->removeItem("Lyrics");
                apeTag->removeItem("LYRICS");
                if (!payload.lyrics.trimmed().isEmpty()) {
                    apeTag->addValue("Lyrics", toTagString(payload.lyrics), true);
                }
            }
        }
        saved = ape->save();
    } else if (auto* wv = dynamic_cast<TagLib::WavPack::File*>(file)) {
        if (TagLib::APE::Tag* apeTag = wv->APETag(true)) {
            if (payload.writeCover && !payload.coverImageBytes.isEmpty()) {
                TagLib::List<TagLib::VariantMap> pics;
                pics.append(buildComplexPictureMap(payload.coverImageBytes, resolvedMime));
                apeTag->setComplexProperties("PICTURE", pics);
            }
            if (payload.writeLyrics) {
                apeTag->removeItem("Lyrics");
                apeTag->removeItem("LYRICS");
                if (!payload.lyrics.trimmed().isEmpty()) {
                    apeTag->addValue("Lyrics", toTagString(payload.lyrics), true);
                }
            }
        }
        saved = wv->save();
    } else if (auto* aiff = dynamic_cast<TagLib::RIFF::AIFF::File*>(file)) {
        writeId3v2CoverAndLyrics(aiff->tag(), payload, resolvedMime);
        saved = aiff->save(TagLib::ID3v2::v4);
    } else if (auto* wav = dynamic_cast<TagLib::RIFF::WAV::File*>(file)) {
        writeId3v2CoverAndLyrics(wav->ID3v2Tag(), payload, resolvedMime);
        saved = wav->save(TagLib::RIFF::WAV::File::AllTags, TagLib::File::StripNone, TagLib::ID3v2::v4);
    } else if (auto* asf = dynamic_cast<TagLib::ASF::File*>(file)) {
        if (TagLib::ASF::Tag* asfTag = asf->tag()) {
            if (payload.writeCover && !payload.coverImageBytes.isEmpty()) {
                TagLib::List<TagLib::VariantMap> pics;
                pics.append(buildComplexPictureMap(payload.coverImageBytes, resolvedMime));
                asfTag->setComplexProperties("PICTURE", pics);
            }
            if (payload.writeLyrics) {
                asfTag->removeItem("WM/Lyrics");
                if (!payload.lyrics.trimmed().isEmpty()) {
                    asfTag->setAttribute("WM/Lyrics", toTagString(payload.lyrics));
                }
            }
        }
        saved = asf->save();
    } else if (auto* dsf = dynamic_cast<TagLib::DSF::File*>(file)) {
        writeId3v2CoverAndLyrics(dsf->tag(), payload, resolvedMime);
        saved = dsf->save(TagLib::ID3v2::v4);
    } else {
        if (payload.writeCover && !payload.coverImageBytes.isEmpty()) {
            TagLib::List<TagLib::VariantMap> pics;
            pics.append(buildComplexPictureMap(payload.coverImageBytes, resolvedMime));
            file->setComplexProperties("PICTURE", pics);
        }
        if (payload.writeLyrics) {
            TagLib::PropertyMap props = file->properties();
            if (payload.lyrics.trimmed().isEmpty()) {
                props.erase("LYRICS");
            } else {
                props.replace("LYRICS", TagLib::StringList(toTagString(payload.lyrics)));
            }
            file->setProperties(props);
        }
        saved = file->save();
    }

    if (!saved && outError) {
        *outError = QStringLiteral("TagLib 保存标签失败");
    }
    return saved;
}

#endif // FLOWALBUM_HAS_TAGLIB

} // namespace

bool TagWriter::isAvailable() {
#ifdef FLOWALBUM_HAS_TAGLIB
    return true;
#else
    return false;
#endif
}

bool TagWriter::isWritableFormat(const QString& filePath) {
    if (filePath.isEmpty() || isVirtualCueTrackPath(filePath)) {
        return false;
    }
    static const QSet<QString> kWritableExts = {
        QStringLiteral("flac"), QStringLiteral("mp3"),  QStringLiteral("m4a"),
        QStringLiteral("mp4"),  QStringLiteral("m4b"),  QStringLiteral("alac"),
        QStringLiteral("ogg"),  QStringLiteral("oga"),  QStringLiteral("opus"),
        QStringLiteral("spx"),  QStringLiteral("ape"),  QStringLiteral("wv"),
        QStringLiteral("aiff"), QStringLiteral("aif"),  QStringLiteral("aifc"),
        QStringLiteral("wav"),  QStringLiteral("wma"),  QStringLiteral("dsf"),
        QStringLiteral("mpc"),  QStringLiteral("tta")
    };
    return kWritableExts.contains(QFileInfo(filePath).suffix().toLower());
}

bool TagWriter::writeTagsAtomic(const QString& filePath,
                                const TagWritePayload& payload,
                                QString* outError,
                                bool* outFileLocked) {
    if (outFileLocked) *outFileLocked = false;

    if (filePath.isEmpty()) {
        if (outError) *outError = QStringLiteral("音频文件路径为空");
        return false;
    }

    if (isVirtualCueTrackPath(filePath)) {
        if (outError) *outError = QStringLiteral("虚拟 CUE 分轨不支持直接写入音频文件标签");
        return false;
    }

#ifndef FLOWALBUM_HAS_TAGLIB
    Q_UNUSED(payload);
    if (outError) *outError = QStringLiteral("当前构建未启用 TagLib 2.0 写入支持");
    return false;
#else
    const QFileInfo fi(filePath);
    if (!fi.exists() || !fi.isFile()) {
        if (outError) *outError = QStringLiteral("目标音频文件不存在");
        return false;
    }

    if (!isWritableFormat(filePath)) {
        if (outError) *outError = QStringLiteral("当前音频封装格式（.%1）暂不支持标签写回").arg(fi.suffix());
        return false;
    }

    if (!testFileWritableUnlocked(filePath, outError, outFileLocked)) {
        return false;
    }

    // Preserve the original file extension on the temp sibling so TagLib::FileRef detects
    // the container format accurately while guaranteeing same-volume atomic replacement.
    const QString ext = fi.suffix();
    const QString uniqueTag = QUuid::createUuid().toString(QUuid::Id128).left(8);
    const QString tmpPath = fi.dir().filePath(
        QStringLiteral("%1.%2.flowtmp.%3").arg(fi.completeBaseName(), uniqueTag, ext));

    QFile::remove(tmpPath);
    if (!QFile::copy(filePath, tmpPath)) {
        if (outError) *outError = QStringLiteral("创建临时副本失败，请检查磁盘空间与目录写入权限");
        return false;
    }

    const bool writeOk = writeWithTagLib(tmpPath, payload, outError);
    if (!writeOk) {
        QFile::remove(tmpPath);
        return false;
    }

    const QFileInfo tmpInfo(tmpPath);
    if (!tmpInfo.exists() || tmpInfo.size() <= 0) {
        QFile::remove(tmpPath);
        if (outError) *outError = QStringLiteral("写入后临时文件校验失败，已保留原始音频文件");
        return false;
    }

    if (!atomicReplaceFile(tmpPath, filePath, outError, outFileLocked)) {
        QFile::remove(tmpPath);
        return false;
    }

    return true;
#endif
}

// =============================================================================
// DeferredTagWriteQueue
// =============================================================================

DeferredTagWriteQueue& DeferredTagWriteQueue::instance() {
    static DeferredTagWriteQueue queue;
    return queue;
}

QString DeferredTagWriteQueue::normalizeKey(const QString& filePath) {
    return QDir::cleanPath(filePath).toLower();
}

void DeferredTagWriteQueue::enqueue(const QString& filePath, const TagWritePayload& payload) {
    if (filePath.isEmpty() || isVirtualCueTrackPath(filePath)) return;
    const QString norm = normalizeKey(filePath);
    QMutexLocker locker(&m_mutex);
    for (auto it = m_pending.begin(); it != m_pending.end(); ) {
        if (normalizeKey(it.key()) == norm) {
            it = m_pending.erase(it);
        } else {
            ++it;
        }
    }
    m_pending.insert(QDir::cleanPath(filePath), payload);
}

bool DeferredTagWriteQueue::hasPending(const QString& filePath) const {
    const QString norm = normalizeKey(filePath);
    QMutexLocker locker(&m_mutex);
    for (auto it = m_pending.cbegin(); it != m_pending.cend(); ++it) {
        if (normalizeKey(it.key()) == norm) {
            return true;
        }
    }
    return false;
}

int DeferredTagWriteQueue::pendingCount() const {
    QMutexLocker locker(&m_mutex);
    return static_cast<int>(m_pending.size());
}

bool DeferredTagWriteQueue::flushFile(const QString& filePath, QString* outError) {
    const QString norm = normalizeKey(filePath);
    QString actualPath;
    TagWritePayload payload;
    {
        QMutexLocker locker(&m_mutex);
        bool found = false;
        for (auto it = m_pending.begin(); it != m_pending.end(); ++it) {
            if (normalizeKey(it.key()) == norm) {
                actualPath = it.key();
                payload = it.value();
                m_pending.erase(it);
                found = true;
                break;
            }
        }
        if (!found) {
            return true;
        }
    }

    bool locked = false;
    QString err;
    const bool ok = TagWriter::writeTagsAtomic(actualPath, payload, &err, &locked);
    if (!ok) {
        if (locked) {
            // Re-queue if still locked by audio engine
            QMutexLocker locker(&m_mutex);
            if (!m_pending.contains(actualPath)) {
                m_pending.insert(actualPath, payload);
            }
        }
        if (outError) *outError = err;
        return false;
    }
    return true;
}

int DeferredTagWriteQueue::flushAll(QStringList* outErrors) {
    QHash<QString, TagWritePayload> snapshot;
    {
        QMutexLocker locker(&m_mutex);
        snapshot = m_pending;
        m_pending.clear();
    }

    int writtenCount = 0;
    QHash<QString, TagWritePayload> stillLocked;

    for (auto it = snapshot.cbegin(); it != snapshot.cend(); ++it) {
        bool locked = false;
        QString err;
        if (TagWriter::writeTagsAtomic(it.key(), it.value(), &err, &locked)) {
            ++writtenCount;
        } else {
            if (locked) {
                stillLocked.insert(it.key(), it.value());
            }
            if (outErrors && !err.isEmpty()) {
                outErrors->append(QStringLiteral("%1: %2").arg(QFileInfo(it.key()).fileName(), err));
            }
        }
    }

    if (!stillLocked.isEmpty()) {
        QMutexLocker locker(&m_mutex);
        for (auto it = stillLocked.cbegin(); it != stillLocked.cend(); ++it) {
            if (!m_pending.contains(it.key())) {
                m_pending.insert(it.key(), it.value());
            }
        }
    }
    return writtenCount;
}

void DeferredTagWriteQueue::clear() {
    QMutexLocker locker(&m_mutex);
    m_pending.clear();
}

} // namespace core
