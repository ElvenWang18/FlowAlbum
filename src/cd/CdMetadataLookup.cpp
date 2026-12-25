#include "CdMetadataLookup.h"

#include "core/ColorExtractor.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

#include <algorithm>

namespace cd {

namespace {

constexpr const char* kUserAgent = "FlowAlbum/0.4.0 (https://github.com/flowalbum)";

bool containsCjk(const QString& text) {
    for (const QChar ch : text) {
        const ushort u = ch.unicode();
        if ((u >= 0x4E00 && u <= 0x9FFF) ||
            (u >= 0x3400 && u <= 0x4DBF) ||
            (u >= 0x3040 && u <= 0x30FF) ||
            (u >= 0xAC00 && u <= 0xD7AF)) {
            return true;
        }
    }
    return false;
}

QString extractArtistCredit(const QJsonArray& credits) {
    QString out;
    for (const auto& v : credits) {
        const auto obj = v.toObject();
        QString name = obj.value(QStringLiteral("name")).toString();
        if (name.isEmpty()) {
            name = obj.value(QStringLiteral("artist")).toObject().value(QStringLiteral("name")).toString();
        }
        out += name;
        out += obj.value(QStringLiteral("joinphrase")).toString();
    }
    return out.trimmed();
}

int parseYearFromDate(const QString& dateStr) {
    if (dateStr.size() >= 4) {
        bool ok = false;
        const int y = dateStr.left(4).toInt(&ok);
        if (ok && y >= 1900 && y <= 2100) {
            return y;
        }
    }
    return 0;
}

int scoreCandidate(const CdReleaseCandidate& cand, bool exactDiscMatch, bool trackCountMatch, bool isOfficial) {
    int score = 0;
    if (exactDiscMatch) score += 32;
    if (trackCountMatch) score += 26;
    if (isOfficial) score += 12;

    if (containsCjk(cand.title) || containsCjk(cand.artist)) {
        score += 22;
    }

    const QString c = cand.country.toUpper();
    if (c == QStringLiteral("CN") || c == QStringLiteral("TW") || c == QStringLiteral("HK")) {
        score += 18;
    } else if (c == QStringLiteral("JP")) {
        score += 7;
    } else if (c == QStringLiteral("XW")) {
        score += 4;
    }

    if (cand.year > 0) score += 6;
    if (!cand.label.isEmpty()) score += 3;
    return score;
}

QJsonObject trackToJson(const CdReleaseTrack& t) {
    QJsonObject o;
    o.insert(QStringLiteral("trackNumber"), t.trackNumber);
    o.insert(QStringLiteral("title"), t.title);
    o.insert(QStringLiteral("artist"), t.artist);
    o.insert(QStringLiteral("durationMs"), static_cast<double>(t.durationMs));
    return o;
}

CdReleaseTrack trackFromJson(const QJsonObject& o) {
    CdReleaseTrack t;
    t.trackNumber = o.value(QStringLiteral("trackNumber")).toInt();
    t.title = o.value(QStringLiteral("title")).toString();
    t.artist = o.value(QStringLiteral("artist")).toString();
    t.durationMs = static_cast<std::int64_t>(o.value(QStringLiteral("durationMs")).toDouble(0));
    return t;
}

} // namespace

CdMetadataLookup::CdMetadataLookup(QString cacheDir, QObject* parent)
    : QObject(parent)
    , m_cacheDir(std::move(cacheDir)) {
    QDir().mkpath(m_cacheDir);
}

CdMetadataLookup::~CdMetadataLookup() {
    cancelPending();
}

QString CdMetadataLookup::jsonCachePath(const QString& discId) const {
    return QDir(m_cacheDir).filePath(sanitizeWindowsPathSegment(discId, QStringLiteral("disc")) + QStringLiteral(".json"));
}

QString CdMetadataLookup::coverCachePath(const QString& discId, const QString& suffix) const {
    const QString safeId = sanitizeWindowsPathSegment(discId, QStringLiteral("disc"));
    if (suffix.isEmpty()) {
        return QDir(m_cacheDir).filePath(safeId + QStringLiteral("_cover.jpg"));
    }
    const QString safeSuffix = sanitizeWindowsPathSegment(suffix, QStringLiteral("rel"));
    return QDir(m_cacheDir).filePath(QStringLiteral("%1_%2.jpg").arg(safeId, safeSuffix));
}

CdMetadata CdMetadataLookup::buildFallbackMetadata(const CdToc& toc) {
    CdMetadata meta;
    meta.discId = toc.discId;
    meta.title = QStringLiteral("实体音频 CD");
    meta.artist = toc.modelName.isEmpty() ? QStringLiteral("未知艺术家") : QStringLiteral("未知艺术家");
    meta.year = 0;
    meta.tracks.reserve(toc.tracks.size());
    for (const auto& t : toc.tracks) {
        CdReleaseTrack rt;
        rt.trackNumber = t.trackNumber;
        rt.title = QStringLiteral("曲目 %1").arg(t.trackNumber, 2, 10, QLatin1Char('0'));
        rt.artist = meta.artist;
        rt.durationMs = t.durationMs;
        meta.tracks.push_back(std::move(rt));
    }
    return meta;
}

bool CdMetadataLookup::loadCachedMetadata(const QString& discId, CdMetadata& outMeta) const {
    QFile f(jsonCachePath(discId));
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) {
        return false;
    }
    const QJsonObject obj = doc.object();
    outMeta = {};
    outMeta.discId = obj.value(QStringLiteral("discId")).toString(discId);
    outMeta.releaseId = obj.value(QStringLiteral("releaseId")).toString();
    outMeta.releaseGroupId = obj.value(QStringLiteral("releaseGroupId")).toString();
    outMeta.title = obj.value(QStringLiteral("title")).toString();
    outMeta.artist = obj.value(QStringLiteral("artist")).toString();
    outMeta.year = obj.value(QStringLiteral("year")).toInt(0);
    outMeta.coverPath = obj.value(QStringLiteral("coverPath")).toString();
    if (!outMeta.coverPath.isEmpty() && !QFileInfo::exists(outMeta.coverPath)) {
        outMeta.coverPath.clear();
    }
    outMeta.userEdited = obj.value(QStringLiteral("userEdited")).toBool(false);
    outMeta.selectedCandidateIndex = obj.value(QStringLiteral("selectedCandidateIndex")).toInt(-1);

    const QJsonObject palObj = obj.value(QStringLiteral("palette")).toObject();
    if (!palObj.isEmpty()) {
        outMeta.palette.accentHex = palObj.value(QStringLiteral("accent")).toString(outMeta.palette.accentHex);
        outMeta.palette.secondaryHex = palObj.value(QStringLiteral("secondary")).toString(outMeta.palette.secondaryHex);
        outMeta.palette.highlightHex = palObj.value(QStringLiteral("highlight")).toString(outMeta.palette.highlightHex);
        outMeta.palette.ambientHex = palObj.value(QStringLiteral("ambient")).toString(outMeta.palette.ambientHex);
    }

    const QJsonArray trackArr = obj.value(QStringLiteral("tracks")).toArray();
    for (const auto& v : trackArr) {
        outMeta.tracks.push_back(trackFromJson(v.toObject()));
    }

    const QJsonArray candArr = obj.value(QStringLiteral("candidates")).toArray();
    for (const auto& v : candArr) {
        const QJsonObject co = v.toObject();
        CdReleaseCandidate c;
        c.releaseId = co.value(QStringLiteral("releaseId")).toString();
        c.releaseGroupId = co.value(QStringLiteral("releaseGroupId")).toString();
        c.title = co.value(QStringLiteral("title")).toString();
        c.artist = co.value(QStringLiteral("artist")).toString();
        c.year = co.value(QStringLiteral("year")).toInt(0);
        c.country = co.value(QStringLiteral("country")).toString();
        c.label = co.value(QStringLiteral("label")).toString();
        c.mediumFormat = co.value(QStringLiteral("mediumFormat")).toString();
        c.mediumPosition = co.value(QStringLiteral("mediumPosition")).toInt(1);
        c.coverPath = co.value(QStringLiteral("coverPath")).toString();
        if (!c.coverPath.isEmpty() && !QFileInfo::exists(c.coverPath)) {
            c.coverPath.clear();
        }
        c.matchScore = co.value(QStringLiteral("matchScore")).toInt(0);
        for (const auto& tv : co.value(QStringLiteral("tracks")).toArray()) {
            c.tracks.push_back(trackFromJson(tv.toObject()));
        }
        outMeta.candidates.push_back(std::move(c));
    }
    return !outMeta.tracks.isEmpty();
}

bool CdMetadataLookup::saveCachedMetadata(const CdMetadata& meta) const {
    if (meta.discId.isEmpty()) {
        return false;
    }
    QDir().mkpath(m_cacheDir);

    QJsonObject obj;
    obj.insert(QStringLiteral("discId"), meta.discId);
    obj.insert(QStringLiteral("releaseId"), meta.releaseId);
    obj.insert(QStringLiteral("releaseGroupId"), meta.releaseGroupId);
    obj.insert(QStringLiteral("title"), meta.title);
    obj.insert(QStringLiteral("artist"), meta.artist);
    obj.insert(QStringLiteral("year"), meta.year);
    obj.insert(QStringLiteral("coverPath"), meta.coverPath);
    obj.insert(QStringLiteral("userEdited"), meta.userEdited);
    obj.insert(QStringLiteral("selectedCandidateIndex"), meta.selectedCandidateIndex);

    QJsonObject palObj;
    palObj.insert(QStringLiteral("accent"), meta.palette.accentHex);
    palObj.insert(QStringLiteral("secondary"), meta.palette.secondaryHex);
    palObj.insert(QStringLiteral("highlight"), meta.palette.highlightHex);
    palObj.insert(QStringLiteral("ambient"), meta.palette.ambientHex);
    obj.insert(QStringLiteral("palette"), palObj);

    QJsonArray trackArr;
    for (const auto& t : meta.tracks) {
        trackArr.append(trackToJson(t));
    }
    obj.insert(QStringLiteral("tracks"), trackArr);

    QJsonArray candArr;
    for (const auto& c : meta.candidates) {
        QJsonObject co;
        co.insert(QStringLiteral("releaseId"), c.releaseId);
        co.insert(QStringLiteral("releaseGroupId"), c.releaseGroupId);
        co.insert(QStringLiteral("title"), c.title);
        co.insert(QStringLiteral("artist"), c.artist);
        co.insert(QStringLiteral("year"), c.year);
        co.insert(QStringLiteral("country"), c.country);
        co.insert(QStringLiteral("label"), c.label);
        co.insert(QStringLiteral("mediumFormat"), c.mediumFormat);
        co.insert(QStringLiteral("mediumPosition"), c.mediumPosition);
        co.insert(QStringLiteral("coverPath"), c.coverPath);
        co.insert(QStringLiteral("matchScore"), c.matchScore);
        QJsonArray ct;
        for (const auto& t : c.tracks) {
            ct.append(trackToJson(t));
        }
        co.insert(QStringLiteral("tracks"), ct);
        candArr.append(co);
    }
    obj.insert(QStringLiteral("candidates"), candArr);

    QFile f(jsonCachePath(meta.discId));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    return f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented)) > 0;
}

bool CdMetadataLookup::installCustomCover(const QString& discId,
                                          const QString& sourceImagePath,
                                          QString& outCachedCoverPath,
                                          core::AlbumPalette& outPalette) const {
    QImage img(sourceImagePath);
    if (img.isNull()) {
        return false;
    }
    QDir().mkpath(m_cacheDir);
    const QString dst = coverCachePath(discId, QStringLiteral("custom"));
    if (img.width() > 1200 || img.height() > 1200) {
        img = img.scaled(1200, 1200, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    if (!img.save(dst, "JPEG", 92)) {
        return false;
    }
    outCachedCoverPath = dst;
    outPalette = core::ColorExtractor::extractFromImage(dst);
    return true;
}

void CdMetadataLookup::cancelPending() {
    ++m_requestToken;
    if (m_activeMetaReply) {
        m_activeMetaReply->abort();
        m_activeMetaReply->deleteLater();
        m_activeMetaReply = nullptr;
    }
    if (m_activeCoverReply) {
        m_activeCoverReply->abort();
        m_activeCoverReply->deleteLater();
        m_activeCoverReply = nullptr;
    }
}

void CdMetadataLookup::lookupDisc(const CdToc& toc, bool forceOnline) {
    cancelPending();
    if (!toc.isValid()) {
        return;
    }

    const std::uint64_t token = ++m_requestToken;

    if (!forceOnline) {
        CdMetadata cached;
        if (loadCachedMetadata(toc.discId, cached) &&
            cached.tracks.size() == toc.tracks.size()) {
            emit metadataResolved(cached, cached.userEdited
                                              ? QStringLiteral("已载入本地自定义标签")
                                              : QStringLiteral("已从本地缓存匹配唱片信息"));
            if (cached.coverPath.isEmpty() && !cached.releaseId.isEmpty()) {
                startCoverDownloadChain(token, cached.discId, cached.releaseId, cached.releaseGroupId, 0);
            }
            return;
        }
    }

    emit lookupStarted(toc.discId);

    const QUrl url(QStringLiteral("https://musicbrainz.org/ws/2/discid/%1?inc=recordings+artists+release-groups+labels&fmt=json")
                       .arg(toc.discId));
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", kUserAgent);
    req.setRawHeader("Accept", "application/json");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(12000);

    m_activeMetaReply = m_nam.get(req);
    connect(m_activeMetaReply, &QNetworkReply::finished, this, [this, token, toc, reply = m_activeMetaReply]() {
        if (!reply) return;
        const auto err = reply->error();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        if (m_activeMetaReply == reply) {
            m_activeMetaReply = nullptr;
        }

        if (token != m_requestToken) {
            return;
        }

        if (err != QNetworkReply::NoError) {
            if (httpStatus == 404) {
                emit lookupFailed(toc.discId, QStringLiteral("MusicBrainz 暂未收录此冷门版，可点击编辑标签手动录入"));
            } else {
                emit lookupFailed(toc.discId, QStringLiteral("唱片信息查询超时或离线，已显示光盘音轨"));
            }
            return;
        }

        parseMusicBrainzResponse(token, toc, body);
    });
}

void CdMetadataLookup::parseMusicBrainzResponse(std::uint64_t token,
                                                const CdToc& toc,
                                                const QByteArray& jsonBytes) {
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes);
    if (!doc.isObject()) {
        emit lookupFailed(toc.discId, QStringLiteral("MusicBrainz 响应格式无法解析"));
        return;
    }

    const QJsonArray releases = doc.object().value(QStringLiteral("releases")).toArray();
    if (releases.isEmpty()) {
        emit lookupFailed(toc.discId, QStringLiteral("未找到匹配的发行版本，可手动编辑标签"));
        return;
    }

    QVector<CdReleaseCandidate> candidates;
    candidates.reserve(releases.size());

    for (const auto& rv : releases) {
        const QJsonObject rel = rv.toObject();
        const QString releaseId = rel.value(QStringLiteral("id")).toString();
        const QString title = rel.value(QStringLiteral("title")).toString().trimmed();
        const QString artist = extractArtistCredit(rel.value(QStringLiteral("artist-credit")).toArray());
        const QString country = rel.value(QStringLiteral("country")).toString();
        const QString status = rel.value(QStringLiteral("status")).toString();
        const bool isOfficial = (status.compare(QStringLiteral("Official"), Qt::CaseInsensitive) == 0);

        const QJsonObject rg = rel.value(QStringLiteral("release-group")).toObject();
        const QString rgId = rg.value(QStringLiteral("id")).toString();

        int year = parseYearFromDate(rel.value(QStringLiteral("date")).toString());
        if (year == 0) {
            year = parseYearFromDate(rg.value(QStringLiteral("first-release-date")).toString());
        }

        QString labelName;
        const QJsonArray labelInfos = rel.value(QStringLiteral("label-info")).toArray();
        if (!labelInfos.isEmpty()) {
            labelName = labelInfos.first().toObject().value(QStringLiteral("label")).toObject().value(QStringLiteral("name")).toString();
        }

        // Select the exact Medium inside this release matching our DiscID
        const QJsonArray media = rel.value(QStringLiteral("media")).toArray();
        QJsonObject matchedMedium;
        bool exactDiscMatch = false;
        bool trackCountMatch = false;

        for (const auto& mv : media) {
            const QJsonObject med = mv.toObject();
            const QJsonArray discs = med.value(QStringLiteral("discs")).toArray();
            for (const auto& dv : discs) {
                if (dv.toObject().value(QStringLiteral("id")).toString() == toc.discId) {
                    matchedMedium = med;
                    exactDiscMatch = true;
                    break;
                }
            }
            if (exactDiscMatch) break;
        }

        if (matchedMedium.isEmpty()) {
            for (const auto& mv : media) {
                const QJsonObject med = mv.toObject();
                if (med.value(QStringLiteral("track-count")).toInt() == toc.tracks.size()) {
                    matchedMedium = med;
                    trackCountMatch = true;
                    break;
                }
            }
        }
        if (matchedMedium.isEmpty() && !media.isEmpty()) {
            matchedMedium = media.first().toObject();
        }

        const QJsonArray mbTracks = matchedMedium.value(QStringLiteral("tracks")).toArray();
        if (mbTracks.size() == toc.tracks.size()) {
            trackCountMatch = true;
        }

        CdReleaseCandidate cand;
        cand.releaseId = releaseId;
        cand.releaseGroupId = rgId;
        cand.title = title.isEmpty() ? QStringLiteral("未知专辑") : title;
        cand.artist = artist.isEmpty() ? QStringLiteral("未知艺术家") : artist;
        cand.year = year;
        cand.country = country;
        cand.label = labelName;
        cand.mediumFormat = matchedMedium.value(QStringLiteral("format")).toString(QStringLiteral("CD"));
        cand.mediumPosition = matchedMedium.value(QStringLiteral("position")).toInt(1);

        cand.tracks.reserve(toc.tracks.size());
        for (int i = 0; i < toc.tracks.size(); ++i) {
            CdReleaseTrack rt;
            rt.trackNumber = toc.tracks[i].trackNumber;
            rt.durationMs = toc.tracks[i].durationMs;
            if (i < mbTracks.size()) {
                const QJsonObject tObj = mbTracks[i].toObject();
                QString tTitle = tObj.value(QStringLiteral("title")).toString().trimmed();
                if (tTitle.isEmpty()) {
                    tTitle = tObj.value(QStringLiteral("recording")).toObject().value(QStringLiteral("title")).toString().trimmed();
                }
                QString tArtist = extractArtistCredit(tObj.value(QStringLiteral("artist-credit")).toArray());
                if (tArtist.isEmpty()) {
                    tArtist = extractArtistCredit(tObj.value(QStringLiteral("recording")).toObject().value(QStringLiteral("artist-credit")).toArray());
                }
                rt.title = tTitle.isEmpty()
                               ? QStringLiteral("曲目 %1").arg(rt.trackNumber, 2, 10, QLatin1Char('0'))
                               : tTitle;
                rt.artist = tArtist.isEmpty() ? cand.artist : tArtist;
            } else {
                rt.title = QStringLiteral("曲目 %1").arg(rt.trackNumber, 2, 10, QLatin1Char('0'));
                rt.artist = cand.artist;
            }
            cand.tracks.push_back(std::move(rt));
        }

        cand.matchScore = scoreCandidate(cand, exactDiscMatch, trackCountMatch, isOfficial);
        candidates.push_back(std::move(cand));
    }

    if (candidates.isEmpty()) {
        emit lookupFailed(toc.discId, QStringLiteral("未找到可用发行版本"));
        return;
    }

    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const CdReleaseCandidate& a, const CdReleaseCandidate& b) {
                         return a.matchScore > b.matchScore;
                     });

    CdMetadata meta;
    meta.discId = toc.discId;
    meta.candidates = candidates;
    meta.selectedCandidateIndex = 0;
    const auto& best = candidates.first();
    meta.releaseId = best.releaseId;
    meta.releaseGroupId = best.releaseGroupId;
    meta.title = best.title;
    meta.artist = best.artist;
    meta.year = best.year;
    meta.tracks = best.tracks;
    meta.userEdited = false;

    const QString existingCover = coverCachePath(toc.discId, best.releaseId);
    if (QFileInfo::exists(existingCover)) {
        meta.coverPath = existingCover;
        meta.palette = core::ColorExtractor::extractFromImage(existingCover);
    }

    saveCachedMetadata(meta);
    emit metadataResolved(meta, candidates.size() > 1
                                    ? QStringLiteral("已匹配唱片信息 · 共 %1 个发行版本").arg(candidates.size())
                                    : QStringLiteral("已匹配 MusicBrainz 唱片信息"));

    if (meta.coverPath.isEmpty() && !meta.releaseId.isEmpty()) {
        startCoverDownloadChain(token, meta.discId, meta.releaseId, meta.releaseGroupId, 0);
    }
}

void CdMetadataLookup::fetchCoverForRelease(const QString& discId,
                                            const QString& releaseId,
                                            const QString& releaseGroupId) {
    if (discId.isEmpty() || (releaseId.isEmpty() && releaseGroupId.isEmpty())) {
        return;
    }
    const QString existing = coverCachePath(discId, releaseId);
    if (QFileInfo::exists(existing)) {
        emit coverResolved(discId, releaseId, existing, core::ColorExtractor::extractFromImage(existing));
        return;
    }
    if (m_activeCoverReply) {
        m_activeCoverReply->abort();
        m_activeCoverReply->deleteLater();
        m_activeCoverReply = nullptr;
    }
    startCoverDownloadChain(m_requestToken, discId, releaseId, releaseGroupId, 0);
}

void CdMetadataLookup::startCoverDownloadChain(std::uint64_t token,
                                               const QString& discId,
                                               const QString& releaseId,
                                               const QString& releaseGroupId,
                                               int tier) {
    QString urlStr;
    if (tier == 0 && !releaseId.isEmpty()) {
        urlStr = QStringLiteral("https://coverartarchive.org/release/%1/front-500").arg(releaseId);
    } else if (tier == 1 && !releaseId.isEmpty()) {
        urlStr = QStringLiteral("https://coverartarchive.org/release/%1/front").arg(releaseId);
    } else if (tier == 2 && !releaseGroupId.isEmpty()) {
        urlStr = QStringLiteral("https://coverartarchive.org/release-group/%1/front-500").arg(releaseGroupId);
    } else {
        return;
    }

    QNetworkRequest req{QUrl(urlStr)};
    req.setRawHeader("User-Agent", kUserAgent);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(14000);

    m_activeCoverReply = m_nam.get(req);
    connect(m_activeCoverReply, &QNetworkReply::finished, this,
            [this, token, discId, releaseId, releaseGroupId, tier, reply = m_activeCoverReply]() {
        if (!reply) return;
        const auto err = reply->error();
        const QByteArray imgBytes = reply->readAll();
        reply->deleteLater();
        if (m_activeCoverReply == reply) {
            m_activeCoverReply = nullptr;
        }
        if (token != m_requestToken) {
            return;
        }

        if (err == QNetworkReply::NoError && !imgBytes.isEmpty()) {
            QImage img;
            if (img.loadFromData(imgBytes)) {
                QDir().mkpath(m_cacheDir);
                const QString dst = coverCachePath(discId, releaseId);
                if (img.save(dst, "JPEG", 92)) {
                    const auto palette = core::ColorExtractor::extractFromImage(dst);
                    emit coverResolved(discId, releaseId, dst, palette);
                    return;
                }
            }
        }

        // Fall back to next Cover Art Archive tier
        if (tier < 2) {
            startCoverDownloadChain(token, discId, releaseId, releaseGroupId, tier + 1);
        }
    });
}

} // namespace cd
