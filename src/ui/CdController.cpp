#include "CdController.h"

#include "cd/CdTrackSource.h"

#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QTimer>
#include <QVariantMap>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>

namespace ui {

CdController::CdController(audio::GaplessAudioEngine& audioEngine, QObject* parent)
    : QObject(parent)
    , m_audioEngine(audioEngine)
    , m_scheduler(std::make_shared<cd::CdDriveScheduler>())
    , m_ffmpegAvailable(cd::CdRipper::isFfmpegAvailable()) {
    if (!m_ffmpegAvailable) {
        m_ripFormat = QStringLiteral("wav");
    }
}

CdController::~CdController() {
    shutdown();
}

void CdController::initialize(core::LibraryDatabase* db, const QString& dataDir) {
    m_db = db;

    if (m_db) {
        const QString savedRoot = m_db->loadRawState(QStringLiteral("cd_rip_output_root"));
        if (!savedRoot.isEmpty() && QDir(savedRoot).exists()) {
            m_ripOutputRoot = savedRoot;
        }
        const QString savedFmt = m_db->loadRawState(QStringLiteral("cd_rip_format"));
        if (savedFmt == QStringLiteral("flac") || savedFmt == QStringLiteral("alac") ||
            savedFmt == QStringLiteral("wav")) {
            if (savedFmt == QStringLiteral("wav") || m_ffmpegAvailable) {
                m_ripFormat = savedFmt;
            }
        }
        const QString savedListen = m_db->loadRawState(QStringLiteral("cd_listen_and_rip"));
        m_listenAndRipEnabled = (savedListen == QStringLiteral("1"));
    }

    m_lookup = std::make_unique<cd::CdMetadataLookup>(QDir(dataDir).filePath(QStringLiteral("cd_cache")), this);
    m_ripper = std::make_unique<cd::CdRipper>(m_scheduler, QDir(dataDir).filePath(QStringLiteral("cd_temp")), this);
    m_monitor = std::make_unique<cd::CdDriveMonitor>(m_scheduler, this);

    // Wire custom cdda:// source factory into GaplessAudioEngine
    m_audioEngine.setCustomSourceFactory(
        [this](const core::TrackInfo& track, bool startImmediately) -> std::unique_ptr<audio::IAudioTrackSource> {
            QString drive;
            QString discId;
            int trackNum = 0;
            if (!cd::parseCddaUri(track.filePath, drive, discId, trackNum)) {
                return nullptr;
            }
            if (!m_hasDisc || m_toc.discId != discId) {
                return nullptr;
            }
            for (const auto& t : m_toc.tracks) {
                if (t.trackNumber == trackNum) {
                    if (!m_scheduler->openDrive(m_toc.driveLetter)) {
                        return nullptr;
                    }
                    return std::make_unique<cd::CdTrackSource>(m_scheduler, t, startImmediately);
                }
            }
            return nullptr;
        }
    );

    connect(m_monitor.get(), &cd::CdDriveMonitor::discInserted, this, &CdController::onDiscInserted);
    connect(m_monitor.get(), &cd::CdDriveMonitor::discRemoved, this, &CdController::onDiscRemoved);

    connect(m_lookup.get(), &cd::CdMetadataLookup::lookupStarted, this, [this](const QString& discId) {
        if (discId != m_toc.discId) return;
        m_isLoadingMetadata = true;
        m_metadataStatusText = QStringLiteral("正在匹配 MusicBrainz 唱片信息...");
        emit metadataChanged();
    });

    connect(m_lookup.get(), &cd::CdMetadataLookup::metadataResolved, this,
            [this](const cd::CdMetadata& meta, const QString& status) {
        if (!m_hasDisc || meta.discId != m_toc.discId) return;
        m_isLoadingMetadata = false;
        m_metadata = meta;
        m_metadataStatusText = status;
        ++m_coverRev;
        rebuildTrackModel();
        emit metadataChanged();
        emit cdMetadataUpdated();
    });

    connect(m_lookup.get(), &cd::CdMetadataLookup::coverResolved, this,
            [this](const QString& discId, const QString& releaseId, const QString& coverPath, const core::AlbumPalette& pal) {
        if (!m_hasDisc || discId != m_toc.discId) return;
        if (releaseId.isEmpty() || releaseId == m_metadata.releaseId) {
            m_metadata.coverPath = coverPath;
            m_metadata.palette = pal;
            for (auto& c : m_metadata.candidates) {
                if (c.releaseId == releaseId) {
                    c.coverPath = coverPath;
                }
            }
            ++m_coverRev;
            if (m_lookup) {
                m_lookup->saveCachedMetadata(m_metadata);
            }
            emit metadataChanged();
            emit cdMetadataUpdated();
        }
    });

    connect(m_lookup.get(), &cd::CdMetadataLookup::lookupFailed, this,
            [this](const QString& discId, const QString& reason) {
        if (!m_hasDisc || discId != m_toc.discId) return;
        m_isLoadingMetadata = false;
        m_metadataStatusText = reason;
        emit metadataChanged();
    });

    connect(m_lookup.get(), &cd::CdMetadataLookup::searchStarted, this, [this](const QString& query) {
        m_isSearchingOnline = true;
        m_searchResults.clear();
        m_searchStatusText = QStringLiteral("正在多曲库检索「%1」...").arg(query);
        emit searchStateChanged();
    });

    connect(m_lookup.get(), &cd::CdMetadataLookup::searchResultsUpdated, this,
            [this](const QVector<cd::CdReleaseCandidate>& results, bool finished, const QString& status) {
        m_searchResults = results;
        m_isSearchingOnline = !finished;
        m_searchStatusText = status;
        emit searchStateChanged();
    });

    connect(m_lookup.get(), &cd::CdMetadataLookup::searchDetailResolved, this,
            [this](const cd::CdMetadata& resolved, const QString& status) {
        if (!m_hasDisc || resolved.discId != m_toc.discId) return;
        m_isSearchingOnline = false;
        m_isLoadingMetadata = false;
        // Preserve existing MusicBrainz candidates while updating metadata & availableDiscs
        const auto prevCandidates = m_metadata.candidates;
        m_metadata = resolved;
        m_metadata.candidates = prevCandidates;
        m_metadata.selectedCandidateIndex = -1;
        m_metadataStatusText = status;
        m_searchStatusText = status;
        ++m_coverRev;
        rebuildTrackModel();
        emit metadataChanged();
        emit searchStateChanged();
        emit cdMetadataUpdated();
    });

    connect(m_lookup.get(), &cd::CdMetadataLookup::searchDetailFailed, this, [this](const QString& reason) {
        m_isSearchingOnline = false;
        m_searchStatusText = reason;
        emit searchStateChanged();
    });

    connect(m_ripper.get(), &cd::CdRipper::ripStarted, this, [this]() {
        m_isRipping = true;
        m_ripProgress = 0.0;
        m_ripStatusText = QStringLiteral("准备无损抓轨...");
        m_trackModel.resetRipProgress();
        emit ripStateChanged();
    });

    connect(m_ripper.get(), &cd::CdRipper::ripProgressChanged, this,
            [this](double overall, int trackIdx, double trackProg, const QString& status) {
        m_ripProgress = overall;
        m_ripStatusText = status;
        m_trackModel.setTrackRipProgress(trackIdx, trackProg);
        emit ripStateChanged();
    });

    connect(m_ripper.get(), &cd::CdRipper::ripFinished, this,
            [this](bool success, const QString& albumFolder, const QString& summary) {
        m_isRipping = false;
        m_ripProgress = success ? 1.0 : 0.0;
        m_ripStatusText = summary;
        emit ripStateChanged();
        if (success && !albumFolder.isEmpty()) {
            emit cdRipCompleted(albumFolder);
        }
    });

    emit ripStateChanged();
    m_monitor->start();
}

void CdController::shutdown() {
    m_audioEngine.setCustomSourceFactory({});
    if (m_monitor) {
        m_monitor->stop();
    }
    if (m_lookup) {
        m_lookup->cancelPending();
    }
    if (m_ripper) {
        m_ripper->cancelRip();
        m_ripper->clearTapBuffer();
    }
    if (m_scheduler) {
        m_scheduler->closeDrive();
    }
}

QString CdController::coverUrl() const {
    if (m_metadata.coverPath.isEmpty()) {
        return {};
    }
    return QUrl::fromLocalFile(m_metadata.coverPath).toString();
}

QString CdController::metaText() const {
    if (!m_hasDisc) {
        return {};
    }
    QStringList parts;
    if (m_metadata.year > 0) {
        parts << QString::number(m_metadata.year);
    }
    if (m_metadata.discTotal > 1 || m_metadata.discNumber > 1) {
        parts << QStringLiteral("DISC %1/%2")
                     .arg(std::max(1, m_metadata.discNumber))
                     .arg(std::max(std::max(1, m_metadata.discNumber), m_metadata.discTotal));
    }
    parts << QStringLiteral("%1 首音轨").arg(m_toc.tracks.size());
    const std::int64_t mins = (m_toc.totalDurationMs() + 30000) / 60000;
    if (mins > 0) {
        parts << QStringLiteral("%1 分钟").arg(mins);
    }
    parts << QStringLiteral("CDDA 16-bit / 44.1 kHz");
    return parts.join(QStringLiteral("  ·  "));
}

QVariantList CdController::candidates() const {
    QVariantList list;
    list.reserve(m_metadata.candidates.size());
    for (int i = 0; i < m_metadata.candidates.size(); ++i) {
        const auto& c = m_metadata.candidates[i];
        QVariantMap m;
        m.insert(QStringLiteral("index"), i);
        m.insert(QStringLiteral("releaseId"), c.releaseId);
        m.insert(QStringLiteral("title"), c.title);
        m.insert(QStringLiteral("artist"), c.artist);
        m.insert(QStringLiteral("year"), c.year);
        m.insert(QStringLiteral("country"), c.country);
        m.insert(QStringLiteral("label"), c.label);
        m.insert(QStringLiteral("mediumFormat"), c.mediumFormat);
        m.insert(QStringLiteral("discTotal"), std::max(1, c.discTotal));
        m.insert(QStringLiteral("selected"), i == m_metadata.selectedCandidateIndex);
        list.push_back(std::move(m));
    }
    return list;
}

QVariantList CdController::availableDiscs() const {
    QVariantList list;
    list.reserve(m_metadata.availableDiscs.size());
    const int tocCount = static_cast<int>(m_toc.tracks.size());
    for (int i = 0; i < m_metadata.availableDiscs.size(); ++i) {
        const auto& d = m_metadata.availableDiscs[i];
        QVariantMap m;
        m.insert(QStringLiteral("index"), i);
        m.insert(QStringLiteral("discNumber"), d.discNumber);
        m.insert(QStringLiteral("trackCount"), static_cast<int>(d.tracks.size()));
        m.insert(QStringLiteral("title"), d.title);
        m.insert(QStringLiteral("matchesToc"), static_cast<int>(d.tracks.size()) == tocCount);
        m.insert(QStringLiteral("selected"), d.discNumber == std::max(1, m_metadata.discNumber));
        list.push_back(std::move(m));
    }
    return list;
}

QVariantList CdController::searchResults() const {
    QVariantList list;
    list.reserve(m_searchResults.size());
    const int tocCount = static_cast<int>(m_toc.tracks.size());
    for (int i = 0; i < m_searchResults.size(); ++i) {
        const auto& c = m_searchResults[i];
        QVariantMap m;
        m.insert(QStringLiteral("index"), i);
        m.insert(QStringLiteral("sourceName"), c.sourceName);
        m.insert(QStringLiteral("title"), c.title);
        m.insert(QStringLiteral("artist"), c.artist);
        m.insert(QStringLiteral("year"), c.year);
        m.insert(QStringLiteral("totalTrackCount"), c.totalTrackCount);
        m.insert(QStringLiteral("discTotal"), std::max(1, c.discTotal));
        m.insert(QStringLiteral("country"), c.country);
        m.insert(QStringLiteral("label"), c.label);
        m.insert(QStringLiteral("exactCountMatch"), c.totalTrackCount > 0 && c.totalTrackCount == tocCount);
        m.insert(QStringLiteral("likelyMultiDisc"), c.discTotal > 1 || (tocCount > 0 && c.totalTrackCount > tocCount));
        list.push_back(std::move(m));
    }
    return list;
}

QVariantList CdController::editableTracks() const {
    QVariantList list;
    list.reserve(m_toc.tracks.size());
    for (int i = 0; i < m_toc.tracks.size(); ++i) {
        QVariantMap m;
        m.insert(QStringLiteral("trackNumber"), m_toc.tracks[i].trackNumber);
        const QString title = (i < m_metadata.tracks.size() && !m_metadata.tracks[i].title.isEmpty())
                                  ? m_metadata.tracks[i].title
                                  : QStringLiteral("曲目 %1").arg(m_toc.tracks[i].trackNumber, 2, 10, QLatin1Char('0'));
        const QString artist = (i < m_metadata.tracks.size() && !m_metadata.tracks[i].artist.isEmpty())
                                   ? m_metadata.tracks[i].artist
                                   : m_metadata.artist;
        m.insert(QStringLiteral("title"), title);
        m.insert(QStringLiteral("artist"), artist);
        const std::int64_t totalSec = m_toc.tracks[i].durationMs / 1000;
        m.insert(QStringLiteral("durationText"),
                 QStringLiteral("%1:%2").arg(totalSec / 60).arg(totalSec % 60, 2, 10, QLatin1Char('0')));
        list.push_back(std::move(m));
    }
    return list;
}

core::AlbumInfo CdController::buildVirtualAlbumInfo() const {
    core::AlbumInfo a;
    a.id = kVirtualCdAlbumId;
    a.title = m_metadata.title.isEmpty() ? QStringLiteral("实体音频 CD") : m_metadata.title;
    a.artist = m_metadata.artist.isEmpty() ? QStringLiteral("未知艺术家") : m_metadata.artist;
    a.year = m_metadata.year;
    a.coverPath = m_metadata.coverPath;
    a.accentColor = m_metadata.palette.accentHex;
    a.secondaryColor = m_metadata.palette.secondaryHex;
    a.highlightColor = m_metadata.palette.highlightHex;
    a.ambientColor = m_metadata.palette.ambientHex;
    a.sourceType = QStringLiteral("cd");
    a.trackCount = static_cast<int>(m_toc.tracks.size());
    a.totalDurationMs = m_toc.totalDurationMs();
    return a;
}

QVector<core::TrackInfo> CdController::buildVirtualTracks() const {
    QVector<core::TrackInfo> out;
    out.reserve(m_toc.tracks.size());
    for (int i = 0; i < m_toc.tracks.size(); ++i) {
        const auto& tocTrack = m_toc.tracks[i];
        core::TrackInfo t;
        t.id = virtualTrackIdForNumber(tocTrack.trackNumber);
        t.albumId = kVirtualCdAlbumId;
        t.discNumber = std::max(1, m_metadata.discNumber);
        t.trackNumber = tocTrack.trackNumber;
        if (i < m_metadata.tracks.size() && !m_metadata.tracks[i].title.trimmed().isEmpty()) {
            t.title = m_metadata.tracks[i].title.trimmed();
            t.artist = m_metadata.tracks[i].artist.trimmed().isEmpty()
                           ? m_metadata.artist
                           : m_metadata.tracks[i].artist.trimmed();
        } else {
            t.title = QStringLiteral("曲目 %1").arg(tocTrack.trackNumber, 2, 10, QLatin1Char('0'));
            t.artist = m_metadata.artist.isEmpty() ? QStringLiteral("未知艺术家") : m_metadata.artist;
        }
        t.filePath = cd::makeCddaUri(m_toc.driveLetter, m_toc.discId, tocTrack.trackNumber);
        t.durationMs = tocTrack.durationMs;
        t.sampleRate = 44100;
        t.bitDepth = 16;
        t.codec = QStringLiteral("CDDA");
        out.push_back(std::move(t));
    }
    return out;
}

void CdController::setActivePlayingTrackId(std::int64_t trackId) {
    m_trackModel.setActiveTrackId(trackId);
}

void CdController::handleHardwareLost() {
    if (m_hasDisc) {
        onDiscRemoved(m_toc.driveLetter);
    }
}

void CdController::onDiscInserted(const cd::CdToc& toc) {
    if (!toc.isValid()) {
        return;
    }

    m_isEjecting = false;
    m_hasDisc = true;
    m_toc = toc;
    ++m_insertSequence;
    m_metadata = cd::CdMetadataLookup::buildFallbackMetadata(toc);
    m_metadataStatusText = QStringLiteral("已识别光盘 · %1 首音轨").arg(toc.tracks.size());
    m_ripProgress = 0.0;
    m_ripStatusText.clear();

    rebuildTrackModel();

    if (m_ripper) {
        m_ripper->configureListenAndRip(m_listenAndRipEnabled, m_toc);
    }

    emit discStateChanged();
    emit metadataChanged();
    emit ripStateChanged();
    emit cdDiscInserted();

    if (m_lookup) {
        m_lookup->lookupDisc(m_toc, false);
    }
}

void CdController::onDiscRemoved(const QString&) {
    if (!m_hasDisc && !m_isEjecting) {
        return;
    }
    if (m_lookup) {
        m_lookup->cancelPending();
        m_lookup->cancelSearch();
    }
    if (m_ripper) {
        m_ripper->cancelRip();
        m_ripper->clearTapBuffer();
    }

    m_hasDisc = false;
    m_isEjecting = false;
    m_isLoadingMetadata = false;
    m_isSearchingOnline = false;
    m_searchStatusText.clear();
    m_searchResults.clear();
    m_isRipping = false;
    m_ripProgress = 0.0;
    m_ripStatusText.clear();
    m_metadataStatusText.clear();
    m_toc = {};
    m_metadata = {};
    m_trackModel.setTracks({});

    emit discStateChanged();
    emit metadataChanged();
    emit searchStateChanged();
    emit ripStateChanged();
    emit cdDiscRemoved();
}

void CdController::rebuildTrackModel() {
    m_trackModel.setTracks(buildVirtualTracks());
}

void CdController::setRipFormat(const QString& fmt) {
    QString norm = fmt.trimmed().toLower();
    if (norm != QStringLiteral("flac") && norm != QStringLiteral("alac") && norm != QStringLiteral("wav")) {
        return;
    }
    if (norm != QStringLiteral("wav") && !m_ffmpegAvailable) {
        m_ripStatusText = QStringLiteral("未检测到 ffmpeg，当前仅支持 WAV 无损直写");
        emit ripStateChanged();
        return;
    }
    if (m_ripFormat == norm) return;
    m_ripFormat = norm;
    saveRipPrefs();
    emit ripStateChanged();
}

void CdController::setListenAndRipEnabled(bool enabled) {
    if (m_listenAndRipEnabled == enabled) {
        return;
    }
    m_listenAndRipEnabled = enabled;
    if (m_ripper && m_hasDisc) {
        m_ripper->configureListenAndRip(enabled, m_toc);
    }
    saveRipPrefs();
    emit ripStateChanged();
}

void CdController::setRipOutputRoot(const QUrl& folderUrl) {
    const QString path = folderUrl.isLocalFile() ? folderUrl.toLocalFile() : folderUrl.toString();
    if (path.isEmpty()) {
        return;
    }
    m_ripOutputRoot = QDir::cleanPath(path);
    saveRipPrefs();
    emit ripStateChanged();
}

void CdController::saveRipPrefs() {
    if (!m_db) return;
    m_db->saveRawState(QStringLiteral("cd_rip_output_root"), m_ripOutputRoot);
    m_db->saveRawState(QStringLiteral("cd_rip_format"), m_ripFormat);
    m_db->saveRawState(QStringLiteral("cd_listen_and_rip"),
                       m_listenAndRipEnabled ? QStringLiteral("1") : QStringLiteral("0"));
}

cd::RipFormat CdController::currentRipFormatEnum() const {
    if (m_ripFormat == QStringLiteral("alac")) return cd::RipFormat::Alac;
    if (m_ripFormat == QStringLiteral("wav")) return cd::RipFormat::Wav;
    return cd::RipFormat::Flac;
}

void CdController::startRip() {
    if (!m_hasDisc || !m_ripper || m_isRipping) {
        return;
    }
    if (m_ripOutputRoot.isEmpty() || !QDir(m_ripOutputRoot).exists()) {
        emit ripFolderSelectionRequired();
        return;
    }
    if (m_listenAndRipEnabled) {
        m_ripper->configureListenAndRip(true, m_toc);
    }
    m_ripper->startFullRip(m_toc, m_metadata, m_ripOutputRoot, currentRipFormatEnum());
}

void CdController::startRipToFolder(const QUrl& folderUrl) {
    setRipOutputRoot(folderUrl);
    if (!m_ripOutputRoot.isEmpty()) {
        startRip();
    }
}

void CdController::cancelRip() {
    if (m_ripper && m_isRipping) {
        m_ripper->cancelRip();
        m_ripStatusText = QStringLiteral("正在取消抓轨...");
        emit ripStateChanged();
    }
}

void CdController::ejectDisc() {
    if (!m_hasDisc || m_isEjecting) {
        return;
    }
    m_isEjecting = true;
    emit discStateChanged();

    // Stop ripping & playback immediately so the optical drive handle is clean before tray eject
    if (m_ripper) {
        m_ripper->cancelRip();
        m_ripper->clearTapBuffer();
    }

    // Give the QML reverse-eject animation 360 ms to glide gracefully, then send IOCTL_STORAGE_EJECT_MEDIA
    QTimer::singleShot(360, this, &CdController::executePhysicalEject);
}

void CdController::executePhysicalEject() {
    const QString drive = m_toc.driveLetter;
    auto scheduler = m_scheduler;

    // Emit removal right before hardware eject so AppController stops any CD playback & closes detail view
    emit cdDiscRemoved();

    (void)QtConcurrent::run([this, scheduler, drive]() {
        if (scheduler) {
            if (!drive.isEmpty()) {
                scheduler->openDrive(drive);
            }
            scheduler->ejectMedia();
        }
        QMetaObject::invokeMethod(this, [this, drive]() {
            onDiscRemoved(drive);
        }, Qt::QueuedConnection);
    });
}

void CdController::selectReleaseCandidate(int index) {
    if (!m_hasDisc || index < 0 || index >= m_metadata.candidates.size()) {
        return;
    }
    const auto& cand = m_metadata.candidates[index];
    m_metadata.selectedCandidateIndex = index;
    m_metadata.releaseId = cand.releaseId;
    m_metadata.releaseGroupId = cand.releaseGroupId;
    m_metadata.title = cand.title;
    m_metadata.artist = cand.artist;
    m_metadata.year = cand.year;
    m_metadata.discNumber = std::max(1, cand.mediumPosition);
    m_metadata.discTotal = std::max(m_metadata.discNumber, cand.discTotal);
    m_metadata.tracks = cand.tracks;
    m_metadata.availableDiscs = cand.discs;
    m_metadata.userEdited = false;

    if (!cand.coverPath.isEmpty() && QFileInfo::exists(cand.coverPath)) {
        m_metadata.coverPath = cand.coverPath;
        ++m_coverRev;
    } else if (m_lookup) {
        m_lookup->fetchCoverForRelease(m_metadata.discId, cand.releaseId, cand.releaseGroupId);
    }

    if (m_lookup) {
        m_lookup->saveCachedMetadata(m_metadata);
    }
    m_metadataStatusText = QStringLiteral("已切换至发行版本：%1").arg(cand.title);
    rebuildTrackModel();
    emit metadataChanged();
    emit cdMetadataUpdated();
}

void CdController::selectAvailableDisc(int discIndex) {
    if (!m_hasDisc || discIndex < 0 || discIndex >= m_metadata.availableDiscs.size()) {
        return;
    }
    const auto& chosen = m_metadata.availableDiscs[discIndex];
    m_metadata.discNumber = std::max(1, chosen.discNumber);
    m_metadata.discTotal = std::max(m_metadata.discNumber, static_cast<int>(m_metadata.availableDiscs.size()));
    m_metadata.userEdited = true;

    m_metadata.tracks.clear();
    m_metadata.tracks.reserve(m_toc.tracks.size());
    for (int i = 0; i < m_toc.tracks.size(); ++i) {
        cd::CdReleaseTrack rt;
        rt.trackNumber = m_toc.tracks[i].trackNumber;
        rt.durationMs = m_toc.tracks[i].durationMs;
        if (i < chosen.tracks.size()) {
            rt.title = chosen.tracks[i].title;
            rt.artist = chosen.tracks[i].artist.isEmpty() ? m_metadata.artist : chosen.tracks[i].artist;
        } else {
            rt.title = QStringLiteral("曲目 %1").arg(rt.trackNumber, 2, 10, QLatin1Char('0'));
            rt.artist = m_metadata.artist;
        }
        m_metadata.tracks.push_back(std::move(rt));
    }

    if (m_lookup) {
        m_lookup->saveCachedMetadata(m_metadata);
    }
    m_metadataStatusText = QStringLiteral("已切换至 DISC %1/%2（%3 首）")
                               .arg(m_metadata.discNumber)
                               .arg(m_metadata.discTotal)
                               .arg(chosen.tracks.size());
    rebuildTrackModel();
    emit metadataChanged();
    emit cdMetadataUpdated();
}

void CdController::searchOnline(const QString& query, const QString& sourceFilter) {
    if (!m_hasDisc || !m_lookup) {
        return;
    }
    m_lookup->searchAlbumsFuzzy(m_toc, query, sourceFilter);
}

void CdController::applySearchResult(int index) {
    if (!m_hasDisc || !m_lookup || index < 0 || index >= m_searchResults.size()) {
        return;
    }
    m_isSearchingOnline = true;
    m_searchStatusText = QStringLiteral("正在拉取完整多碟曲目与高清封面...");
    emit searchStateChanged();
    m_lookup->resolveSearchCandidate(m_toc, m_searchResults[index]);
}

void CdController::applyMetadataEdits(const QString& title,
                                      const QString& artist,
                                      int year,
                                      int discNumber,
                                      int discTotal,
                                      const QVariantList& trackTitles,
                                      const QUrl& customCoverUrl) {
    if (!m_hasDisc) {
        return;
    }
    const QString cleanTitle = title.trimmed();
    const QString cleanArtist = artist.trimmed();
    m_metadata.title = cleanTitle.isEmpty() ? QStringLiteral("实体音频 CD") : cleanTitle;
    m_metadata.artist = cleanArtist.isEmpty() ? QStringLiteral("未知艺术家") : cleanArtist;
    m_metadata.year = (year >= 1900 && year <= 2100) ? year : 0;
    m_metadata.discNumber = std::max(1, discNumber);
    m_metadata.discTotal = std::max(m_metadata.discNumber, discTotal);
    m_metadata.userEdited = true;

    if (m_metadata.tracks.size() != m_toc.tracks.size()) {
        m_metadata.tracks.resize(m_toc.tracks.size());
    }
    for (int i = 0; i < m_toc.tracks.size(); ++i) {
        m_metadata.tracks[i].trackNumber = m_toc.tracks[i].trackNumber;
        m_metadata.tracks[i].durationMs = m_toc.tracks[i].durationMs;
        if (i < trackTitles.size()) {
            const QString t = trackTitles[i].toString().trimmed();
            m_metadata.tracks[i].title = t.isEmpty()
                                             ? QStringLiteral("曲目 %1").arg(m_toc.tracks[i].trackNumber, 2, 10, QLatin1Char('0'))
                                             : t;
        }
        m_metadata.tracks[i].artist = m_metadata.artist;
    }

    if (!customCoverUrl.isEmpty() && m_lookup) {
        const QString localPath = customCoverUrl.isLocalFile() ? customCoverUrl.toLocalFile() : customCoverUrl.toString();
        if (!localPath.isEmpty() && QFileInfo::exists(localPath)) {
            QString cachedPath;
            core::AlbumPalette pal;
            if (m_lookup->installCustomCover(m_metadata.discId, localPath, cachedPath, pal)) {
                m_metadata.coverPath = cachedPath;
                m_metadata.palette = pal;
                ++m_coverRev;
            }
        }
    }

    if (m_lookup) {
        m_lookup->saveCachedMetadata(m_metadata);
    }
    m_metadataStatusText = QStringLiteral("已保存自定义唱片标签");
    rebuildTrackModel();
    emit metadataChanged();
    emit cdMetadataUpdated();
}

void CdController::refreshMetadataOnline() {
    if (!m_hasDisc || !m_lookup) {
        return;
    }
    m_lookup->lookupDisc(m_toc, true);
}

void CdController::refreshDriveNow() {
    if (m_monitor) {
        m_monitor->probeNow();
    }
}

} // namespace ui
