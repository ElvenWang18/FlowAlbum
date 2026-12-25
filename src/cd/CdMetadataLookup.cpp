#include "CdMetadataLookup.h"

#include "core/ColorExtractor.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimeZone>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>

namespace cd {

namespace {

constexpr const char* kUserAgent = "FlowAlbum/0.4.5 (https://github.com/flowalbum)";
constexpr const char* kBrowserUa = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36";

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

int parseYearFromEpochMs(qint64 epochMs) {
    if (epochMs <= 0) return 0;
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(epochMs, QTimeZone::utc());
    const int y = dt.date().year();
    return (y >= 1900 && y <= 2100) ? y : 0;
}

int parseDiscNumberString(const QString& s) {
    QString trimmed = s.trimmed();
    if (trimmed.isEmpty()) return 1;
    // Strip leading zeros ("01" -> 1, "02" -> 2) or "CD2"
    int num = 0;
    bool foundDigit = false;
    for (const QChar ch : trimmed) {
        if (ch.isDigit()) {
            num = num * 10 + ch.digitValue();
            foundDigit = true;
        } else if (foundDigit) {
            break;
        }
    }
    return (foundDigit && num > 0) ? num : 1;
}

QString upgradeItunesArtworkUrl(const QString& url100) {
    if (url100.isEmpty()) return {};
    QString upgraded = url100;
    upgraded.replace(QStringLiteral("100x100bb"), QStringLiteral("1200x1200bb"));
    upgraded.replace(QStringLiteral("60x60bb"), QStringLiteral("1200x1200bb"));
    return upgraded;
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

int scoreFuzzySearchHit(const CdReleaseCandidate& cand, int tocTrackCount) {
    int score = 0;
    if (cand.sourceName == QStringLiteral("网易云")) score += 26;
    else if (cand.sourceName == QStringLiteral("Apple Music")) score += 22;
    else score += 14;

    if (containsCjk(cand.title)) score += 18;
    if (containsCjk(cand.artist)) score += 8;
    if (cand.year > 0) score += 5;

    if (tocTrackCount > 0 && cand.totalTrackCount > 0) {
        if (cand.totalTrackCount == tocTrackCount) {
            score += 34; // Exact single-disc track count match
        } else if (cand.totalTrackCount > tocTrackCount && cand.totalTrackCount <= tocTrackCount * 4) {
            // Very likely a multi-CD album containing our inserted disc!
            score += 26;
        } else {
            const int diff = std::abs(cand.totalTrackCount - tocTrackCount);
            score += std::max(0, 14 - diff * 2);
        }
    }
    if (cand.discTotal > 1) score += 8;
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

QJsonObject discToJson(const CdDiscTracklist& d) {
    QJsonObject o;
    o.insert(QStringLiteral("discNumber"), d.discNumber);
    o.insert(QStringLiteral("title"), d.title);
    QJsonArray arr;
    for (const auto& t : d.tracks) {
        arr.append(trackToJson(t));
    }
    o.insert(QStringLiteral("tracks"), arr);
    return o;
}

CdDiscTracklist discFromJson(const QJsonObject& o) {
    CdDiscTracklist d;
    d.discNumber = std::max(1, o.value(QStringLiteral("discNumber")).toInt(1));
    d.title = o.value(QStringLiteral("title")).toString();
    for (const auto& v : o.value(QStringLiteral("tracks")).toArray()) {
        d.tracks.push_back(trackFromJson(v.toObject()));
    }
    return d;
}

} // namespace

CdMetadataLookup::CdMetadataLookup(QString cacheDir, QObject* parent)
    : QObject(parent)
    , m_cacheDir(std::move(cacheDir)) {
    QDir().mkpath(m_cacheDir);
}

CdMetadataLookup::~CdMetadataLookup() {
    cancelPending();
    cancelSearch();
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
    meta.artist = QStringLiteral("未知艺术家");
    meta.year = 0;
    meta.discNumber = 1;
    meta.discTotal = 1;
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

int CdMetadataLookup::pickBestDiscIndexForToc(const CdToc& toc, const QVector<CdDiscTracklist>& discs) {
    if (discs.isEmpty()) return -1;
    if (discs.size() == 1) return 0;

    int bestIdx = 0;
    int bestScore = -100000;
    const int tocCount = static_cast<int>(toc.tracks.size());

    for (int dIdx = 0; dIdx < discs.size(); ++dIdx) {
        const auto& disc = discs[dIdx];
        const int discCount = static_cast<int>(disc.tracks.size());
        int score = 0;
        if (discCount == tocCount) {
            score += 120;
        } else {
            score += std::max(-60, 45 - std::abs(discCount - tocCount) * 14);
        }

        // Compare per-track durations when available (extremely reliable for multi-CD albums!)
        const int cmpCount = std::min(tocCount, discCount);
        for (int i = 0; i < cmpCount; ++i) {
            const std::int64_t apiMs = disc.tracks[i].durationMs;
            const std::int64_t tocMs = toc.tracks[i].durationMs;
            if (apiMs > 0 && tocMs > 0) {
                const std::int64_t diffMs = std::abs(apiMs - tocMs);
                if (diffMs <= 3000) score += 14;
                else if (diffMs <= 7000) score += 6;
                else if (diffMs >= 20000) score -= 5;
            }
        }

        if (score > bestScore) {
            bestScore = score;
            bestIdx = dIdx;
        }
    }
    return bestIdx;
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
    outMeta.discNumber = std::max(1, obj.value(QStringLiteral("discNumber")).toInt(1));
    outMeta.discTotal = std::max(outMeta.discNumber, obj.value(QStringLiteral("discTotal")).toInt(1));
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

    for (const auto& v : obj.value(QStringLiteral("tracks")).toArray()) {
        outMeta.tracks.push_back(trackFromJson(v.toObject()));
    }

    for (const auto& v : obj.value(QStringLiteral("availableDiscs")).toArray()) {
        outMeta.availableDiscs.push_back(discFromJson(v.toObject()));
    }

    for (const auto& v : obj.value(QStringLiteral("candidates")).toArray()) {
        const QJsonObject co = v.toObject();
        CdReleaseCandidate c;
        c.sourceName = co.value(QStringLiteral("sourceName")).toString(QStringLiteral("MusicBrainz"));
        c.sourceId = co.value(QStringLiteral("sourceId")).toString();
        c.releaseId = co.value(QStringLiteral("releaseId")).toString();
        c.releaseGroupId = co.value(QStringLiteral("releaseGroupId")).toString();
        c.title = co.value(QStringLiteral("title")).toString();
        c.artist = co.value(QStringLiteral("artist")).toString();
        c.year = co.value(QStringLiteral("year")).toInt(0);
        c.country = co.value(QStringLiteral("country")).toString();
        c.label = co.value(QStringLiteral("label")).toString();
        c.mediumFormat = co.value(QStringLiteral("mediumFormat")).toString();
        c.mediumPosition = std::max(1, co.value(QStringLiteral("mediumPosition")).toInt(1));
        c.discTotal = std::max(c.mediumPosition, co.value(QStringLiteral("discTotal")).toInt(1));
        c.totalTrackCount = co.value(QStringLiteral("totalTrackCount")).toInt(0);
        c.remoteCoverUrl = co.value(QStringLiteral("remoteCoverUrl")).toString();
        c.coverPath = co.value(QStringLiteral("coverPath")).toString();
        if (!c.coverPath.isEmpty() && !QFileInfo::exists(c.coverPath)) {
            c.coverPath.clear();
        }
        c.matchScore = co.value(QStringLiteral("matchScore")).toInt(0);
        for (const auto& tv : co.value(QStringLiteral("tracks")).toArray()) {
            c.tracks.push_back(trackFromJson(tv.toObject()));
        }
        for (const auto& dv : co.value(QStringLiteral("discs")).toArray()) {
            c.discs.push_back(discFromJson(dv.toObject()));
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
    obj.insert(QStringLiteral("discNumber"), std::max(1, meta.discNumber));
    obj.insert(QStringLiteral("discTotal"), std::max(std::max(1, meta.discNumber), meta.discTotal));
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

    QJsonArray discArr;
    for (const auto& d : meta.availableDiscs) {
        discArr.append(discToJson(d));
    }
    obj.insert(QStringLiteral("availableDiscs"), discArr);

    QJsonArray candArr;
    for (const auto& c : meta.candidates) {
        QJsonObject co;
        co.insert(QStringLiteral("sourceName"), c.sourceName);
        co.insert(QStringLiteral("sourceId"), c.sourceId);
        co.insert(QStringLiteral("releaseId"), c.releaseId);
        co.insert(QStringLiteral("releaseGroupId"), c.releaseGroupId);
        co.insert(QStringLiteral("title"), c.title);
        co.insert(QStringLiteral("artist"), c.artist);
        co.insert(QStringLiteral("year"), c.year);
        co.insert(QStringLiteral("country"), c.country);
        co.insert(QStringLiteral("label"), c.label);
        co.insert(QStringLiteral("mediumFormat"), c.mediumFormat);
        co.insert(QStringLiteral("mediumPosition"), c.mediumPosition);
        co.insert(QStringLiteral("discTotal"), c.discTotal);
        co.insert(QStringLiteral("totalTrackCount"), c.totalTrackCount);
        co.insert(QStringLiteral("remoteCoverUrl"), c.remoteCoverUrl);
        co.insert(QStringLiteral("coverPath"), c.coverPath);
        co.insert(QStringLiteral("matchScore"), c.matchScore);
        QJsonArray ct;
        for (const auto& t : c.tracks) {
            ct.append(trackToJson(t));
        }
        co.insert(QStringLiteral("tracks"), ct);
        QJsonArray cdArr;
        for (const auto& d : c.discs) {
            cdArr.append(discToJson(d));
        }
        co.insert(QStringLiteral("discs"), cdArr);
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
    if (m_activeDetailReply) {
        m_activeDetailReply->abort();
        m_activeDetailReply->deleteLater();
        m_activeDetailReply = nullptr;
    }
}

void CdMetadataLookup::cancelSearch() {
    ++m_searchToken;
    m_pendingSearchProviders = 0;
    for (auto& reply : m_activeSearchReplies) {
        if (reply) {
            reply->abort();
            reply->deleteLater();
        }
    }
    m_activeSearchReplies.clear();
    m_accumulatedSearchResults.clear();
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
                emit lookupFailed(toc.discId, QStringLiteral("DiscID 暂未收录，可点「版本与标签」多库模糊搜索"));
            } else {
                emit lookupFailed(toc.discId, QStringLiteral("唱片信息查询超时或离线，可手动模糊搜索或录入"));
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
        emit lookupFailed(toc.discId, QStringLiteral("未找到匹配的发行版本，可模糊搜索多曲库"));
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

        // Parse ALL media inside this release so multi-CD discs are preserved
        const QJsonArray media = rel.value(QStringLiteral("media")).toArray();
        QVector<CdDiscTracklist> allDiscs;
        int matchedDiscIdx = -1;
        bool exactDiscMatch = false;
        bool trackCountMatch = false;

        for (int mi = 0; mi < media.size(); ++mi) {
            const QJsonObject med = media[mi].toObject();
            CdDiscTracklist dt;
            dt.discNumber = std::max(1, med.value(QStringLiteral("position")).toInt(mi + 1));
            dt.title = med.value(QStringLiteral("title")).toString().trimmed();

            const QJsonArray discsArr = med.value(QStringLiteral("discs")).toArray();
            for (const auto& dv : discsArr) {
                if (dv.toObject().value(QStringLiteral("id")).toString() == toc.discId) {
                    matchedDiscIdx = mi;
                    exactDiscMatch = true;
                }
            }

            const QJsonArray mbTracks = med.value(QStringLiteral("tracks")).toArray();
            for (int ti = 0; ti < mbTracks.size(); ++ti) {
                const QJsonObject tObj = mbTracks[ti].toObject();
                CdReleaseTrack rt;
                rt.trackNumber = tObj.value(QStringLiteral("position")).toInt(ti + 1);
                rt.durationMs = static_cast<std::int64_t>(tObj.value(QStringLiteral("length")).toDouble(0));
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
                rt.artist = tArtist.isEmpty() ? artist : tArtist;
                dt.tracks.push_back(std::move(rt));
            }
            allDiscs.push_back(std::move(dt));
        }

        if (matchedDiscIdx < 0) {
            matchedDiscIdx = pickBestDiscIndexForToc(toc, allDiscs);
        }

        CdReleaseCandidate cand;
        cand.sourceName = QStringLiteral("MusicBrainz");
        cand.sourceId = releaseId;
        cand.releaseId = releaseId;
        cand.releaseGroupId = rgId;
        cand.title = title.isEmpty() ? QStringLiteral("未知专辑") : title;
        cand.artist = artist.isEmpty() ? QStringLiteral("未知艺术家") : artist;
        cand.year = year;
        cand.country = country;
        cand.label = labelName;
        cand.discTotal = std::max(1, static_cast<int>(allDiscs.size()));
        cand.discs = allDiscs;
        cand.tracksLoaded = true;

        int totalTracks = 0;
        for (const auto& d : allDiscs) totalTracks += static_cast<int>(d.tracks.size());
        cand.totalTrackCount = totalTracks;

        if (matchedDiscIdx >= 0 && matchedDiscIdx < allDiscs.size()) {
            const auto& chosenDisc = allDiscs[matchedDiscIdx];
            cand.mediumPosition = chosenDisc.discNumber;
            if (chosenDisc.tracks.size() == toc.tracks.size()) {
                trackCountMatch = true;
            }
            cand.tracks.reserve(toc.tracks.size());
            for (int i = 0; i < toc.tracks.size(); ++i) {
                CdReleaseTrack rt;
                rt.trackNumber = toc.tracks[i].trackNumber;
                rt.durationMs = toc.tracks[i].durationMs;
                if (i < chosenDisc.tracks.size()) {
                    rt.title = chosenDisc.tracks[i].title;
                    rt.artist = chosenDisc.tracks[i].artist.isEmpty() ? cand.artist : chosenDisc.tracks[i].artist;
                } else {
                    rt.title = QStringLiteral("曲目 %1").arg(rt.trackNumber, 2, 10, QLatin1Char('0'));
                    rt.artist = cand.artist;
                }
                cand.tracks.push_back(std::move(rt));
            }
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
    meta.discNumber = std::max(1, best.mediumPosition);
    meta.discTotal = std::max(meta.discNumber, best.discTotal);
    meta.tracks = best.tracks;
    meta.availableDiscs = best.discs;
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

// =============================================================================
// MULTI-SOURCE FUZZY ALBUM SEARCH (网易云音乐 + Apple Music/iTunes + MusicBrainz)
// =============================================================================

void CdMetadataLookup::searchAlbumsFuzzy(const CdToc& toc, const QString& query, const QString& sourceFilter) {
    cancelSearch();
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        emit searchResultsUpdated({}, true, QStringLiteral("请输入专辑名或歌手关键词"));
        return;
    }

    const std::uint64_t token = ++m_searchToken;
    m_accumulatedSearchResults.clear();

    const QString filter = sourceFilter.trimmed().toLower();
    const bool useNetEase = (filter.isEmpty() || filter == QStringLiteral("all") || filter == QStringLiteral("netease"));
    const bool useItunes = (filter.isEmpty() || filter == QStringLiteral("all") || filter == QStringLiteral("itunes"));
    const bool useMb = (filter.isEmpty() || filter == QStringLiteral("all") || filter == QStringLiteral("musicbrainz"));

    m_pendingSearchProviders = (useNetEase ? 1 : 0) + (useItunes ? 1 : 0) + (useMb ? 1 : 0);
    if (m_pendingSearchProviders == 0) {
        emit searchResultsUpdated({}, true, QStringLiteral("未选择检索来源"));
        return;
    }

    emit searchStarted(trimmed);

    if (useNetEase) dispatchNetEaseSearch(token, toc, trimmed);
    if (useItunes) dispatchItunesSearch(token, toc, trimmed);
    if (useMb) dispatchMusicBrainzFuzzySearch(token, toc, trimmed);
}

void CdMetadataLookup::dispatchNetEaseSearch(std::uint64_t searchToken, const CdToc& toc, const QString& query) {
    QUrl url(QStringLiteral("https://music.163.com/api/search/get"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("s"), query);
    q.addQueryItem(QStringLiteral("type"), QStringLiteral("10")); // Album search
    q.addQueryItem(QStringLiteral("limit"), QStringLiteral("8"));
    url.setQuery(q);

    QNetworkRequest req(url);
    req.setRawHeader("Referer", "https://music.163.com/");
    req.setRawHeader("User-Agent", kBrowserUa);
    req.setRawHeader("Accept", "application/json");
    req.setTransferTimeout(10000);

    QNetworkReply* reply = m_nam.get(req);
    m_activeSearchReplies.push_back(reply);
    const int tocTracks = static_cast<int>(toc.tracks.size());

    connect(reply, &QNetworkReply::finished, this, [this, searchToken, tocTracks, reply]() {
        if (!reply) return;
        const auto err = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        if (searchToken != m_searchToken) return;

        QVector<CdReleaseCandidate> hits;
        if (err == QNetworkReply::NoError && !body.isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(body);
            const QJsonArray albums = doc.object().value(QStringLiteral("result")).toObject()
                                          .value(QStringLiteral("albums")).toArray();
            for (const auto& v : albums) {
                const QJsonObject ao = v.toObject();
                const qint64 id = static_cast<qint64>(ao.value(QStringLiteral("id")).toDouble(0));
                if (id <= 0) continue;

                CdReleaseCandidate c;
                c.sourceName = QStringLiteral("网易云");
                c.sourceId = QString::number(id);
                c.releaseId = QStringLiteral("ne_%1").arg(id);
                c.title = ao.value(QStringLiteral("name")).toString().trimmed();
                c.artist = ao.value(QStringLiteral("artist")).toObject().value(QStringLiteral("name")).toString().trimmed();
                c.year = parseYearFromEpochMs(static_cast<qint64>(ao.value(QStringLiteral("publishTime")).toDouble(0)));
                c.totalTrackCount = ao.value(QStringLiteral("size")).toInt(0);
                c.label = ao.value(QStringLiteral("company")).toString().trimmed();
                c.remoteCoverUrl = ao.value(QStringLiteral("picUrl")).toString().trimmed();
                c.tracksLoaded = false;
                c.matchScore = scoreFuzzySearchHit(c, tocTracks);
                hits.push_back(std::move(c));
            }
        }
        onProviderSearchFinished(searchToken, QStringLiteral("网易云"), hits);
    });
}

void CdMetadataLookup::dispatchItunesSearch(std::uint64_t searchToken, const CdToc& toc, const QString& query) {
    QUrl url(QStringLiteral("https://itunes.apple.com/search"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("term"), query);
    q.addQueryItem(QStringLiteral("entity"), QStringLiteral("album"));
    q.addQueryItem(QStringLiteral("country"), QStringLiteral("tw"));
    q.addQueryItem(QStringLiteral("lang"), QStringLiteral("zh_tw"));
    q.addQueryItem(QStringLiteral("limit"), QStringLiteral("8"));
    url.setQuery(q);

    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", kUserAgent);
    req.setRawHeader("Accept", "application/json");
    req.setTransferTimeout(10000);

    QNetworkReply* reply = m_nam.get(req);
    m_activeSearchReplies.push_back(reply);
    const int tocTracks = static_cast<int>(toc.tracks.size());

    connect(reply, &QNetworkReply::finished, this, [this, searchToken, tocTracks, reply]() {
        if (!reply) return;
        const auto err = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        if (searchToken != m_searchToken) return;

        QVector<CdReleaseCandidate> hits;
        if (err == QNetworkReply::NoError && !body.isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(body);
            const QJsonArray results = doc.object().value(QStringLiteral("results")).toArray();
            for (const auto& v : results) {
                const QJsonObject ao = v.toObject();
                const qint64 cid = static_cast<qint64>(ao.value(QStringLiteral("collectionId")).toDouble(0));
                if (cid <= 0) continue;

                CdReleaseCandidate c;
                c.sourceName = QStringLiteral("Apple Music");
                c.sourceId = QString::number(cid);
                c.releaseId = QStringLiteral("it_%1").arg(cid);
                c.title = ao.value(QStringLiteral("collectionName")).toString().trimmed();
                c.artist = ao.value(QStringLiteral("artistName")).toString().trimmed();
                c.year = parseYearFromDate(ao.value(QStringLiteral("releaseDate")).toString());
                c.totalTrackCount = ao.value(QStringLiteral("trackCount")).toInt(0);
                c.country = ao.value(QStringLiteral("country")).toString();
                c.remoteCoverUrl = upgradeItunesArtworkUrl(ao.value(QStringLiteral("artworkUrl100")).toString());
                c.tracksLoaded = false;
                c.matchScore = scoreFuzzySearchHit(c, tocTracks);
                hits.push_back(std::move(c));
            }
        }
        onProviderSearchFinished(searchToken, QStringLiteral("Apple Music"), hits);
    });
}

void CdMetadataLookup::dispatchMusicBrainzFuzzySearch(std::uint64_t searchToken, const CdToc& toc, const QString& query) {
    QUrl url(QStringLiteral("https://musicbrainz.org/ws/2/release/"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("query"), query);
    q.addQueryItem(QStringLiteral("fmt"), QStringLiteral("json"));
    q.addQueryItem(QStringLiteral("limit"), QStringLiteral("8"));
    url.setQuery(q);

    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", kUserAgent);
    req.setRawHeader("Accept", "application/json");
    req.setTransferTimeout(12000);

    QNetworkReply* reply = m_nam.get(req);
    m_activeSearchReplies.push_back(reply);
    const int tocTracks = static_cast<int>(toc.tracks.size());

    connect(reply, &QNetworkReply::finished, this, [this, searchToken, tocTracks, reply]() {
        if (!reply) return;
        const auto err = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        if (searchToken != m_searchToken) return;

        QVector<CdReleaseCandidate> hits;
        if (err == QNetworkReply::NoError && !body.isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(body);
            const QJsonArray releases = doc.object().value(QStringLiteral("releases")).toArray();
            for (const auto& v : releases) {
                const QJsonObject rel = v.toObject();
                const QString rid = rel.value(QStringLiteral("id")).toString();
                if (rid.isEmpty()) continue;

                CdReleaseCandidate c;
                c.sourceName = QStringLiteral("MusicBrainz");
                c.sourceId = rid;
                c.releaseId = rid;
                c.releaseGroupId = rel.value(QStringLiteral("release-group")).toObject().value(QStringLiteral("id")).toString();
                c.title = rel.value(QStringLiteral("title")).toString().trimmed();
                c.artist = extractArtistCredit(rel.value(QStringLiteral("artist-credit")).toArray());
                c.year = parseYearFromDate(rel.value(QStringLiteral("date")).toString());
                c.country = rel.value(QStringLiteral("country")).toString();
                const QJsonArray media = rel.value(QStringLiteral("media")).toArray();
                c.discTotal = std::max(1, static_cast<int>(media.size()));
                int totalTracks = 0;
                for (const auto& mv : media) {
                    totalTracks += mv.toObject().value(QStringLiteral("track-count")).toInt(0);
                }
                c.totalTrackCount = totalTracks;
                c.tracksLoaded = false;
                c.matchScore = scoreFuzzySearchHit(c, tocTracks);
                hits.push_back(std::move(c));
            }
        }
        onProviderSearchFinished(searchToken, QStringLiteral("MusicBrainz"), hits);
    });
}

void CdMetadataLookup::onProviderSearchFinished(std::uint64_t searchToken,
                                                const QString&,
                                                const QVector<CdReleaseCandidate>& providerResults) {
    if (searchToken != m_searchToken) return;

    for (const auto& r : providerResults) {
        m_accumulatedSearchResults.push_back(r);
    }
    std::stable_sort(m_accumulatedSearchResults.begin(), m_accumulatedSearchResults.end(),
                     [](const CdReleaseCandidate& a, const CdReleaseCandidate& b) {
                         return a.matchScore > b.matchScore;
                     });

    m_pendingSearchProviders = std::max(0, m_pendingSearchProviders - 1);
    const bool done = (m_pendingSearchProviders == 0);
    const QString msg = done
                            ? (m_accumulatedSearchResults.isEmpty()
                                   ? QStringLiteral("未找到匹配专辑，可尝试更换关键词")
                                   : QStringLiteral("共找到 %1 个候选专辑，点击自动匹配当前光盘音轨")
                                         .arg(m_accumulatedSearchResults.size()))
                            : QStringLiteral("已找到 %1 个候选，继续检索其余曲库...")
                                  .arg(m_accumulatedSearchResults.size());
    emit searchResultsUpdated(m_accumulatedSearchResults, done, msg);
}

// =============================================================================
// MULTI-DISC FULL DETAIL RESOLUTION FOR A CHOSEN FUZZY SEARCH CANDIDATE
// =============================================================================

void CdMetadataLookup::resolveSearchCandidate(const CdToc& toc, const CdReleaseCandidate& candidate) {
    if (m_activeDetailReply) {
        m_activeDetailReply->abort();
        m_activeDetailReply->deleteLater();
        m_activeDetailReply = nullptr;
    }
    const std::uint64_t token = ++m_requestToken;

    if (candidate.sourceName == QStringLiteral("网易云")) {
        const QUrl url(QStringLiteral("https://music.163.com/api/v1/album/%1").arg(candidate.sourceId));
        QNetworkRequest req(url);
        req.setRawHeader("Referer", "https://music.163.com/");
        req.setRawHeader("User-Agent", kBrowserUa);
        req.setRawHeader("Accept", "application/json");
        req.setTransferTimeout(12000);

        m_activeDetailReply = m_nam.get(req);
        connect(m_activeDetailReply, &QNetworkReply::finished, this,
                [this, token, toc, candidate, reply = m_activeDetailReply]() {
            if (!reply) return;
            const auto err = reply->error();
            const QByteArray body = reply->readAll();
            reply->deleteLater();
            if (m_activeDetailReply == reply) m_activeDetailReply = nullptr;
            if (token != m_requestToken) return;

            if (err != QNetworkReply::NoError || body.isEmpty()) {
                emit searchDetailFailed(QStringLiteral("获取网易云专辑曲目失败，请重试或切换其他来源"));
                return;
            }

            const QJsonDocument doc = QJsonDocument::fromJson(body);
            const QJsonObject rootObj = doc.object();
            const QJsonObject albObj = rootObj.value(QStringLiteral("album")).toObject();
            const QJsonArray songs = rootObj.value(QStringLiteral("songs")).toArray();

            CdReleaseCandidate enriched = candidate;
            const QString fullName = albObj.value(QStringLiteral("name")).toString().trimmed();
            if (!fullName.isEmpty()) enriched.title = fullName;
            const QString fullArtist = albObj.value(QStringLiteral("artist")).toObject().value(QStringLiteral("name")).toString().trimmed();
            if (!fullArtist.isEmpty()) enriched.artist = fullArtist;
            const int yr = parseYearFromEpochMs(static_cast<qint64>(albObj.value(QStringLiteral("publishTime")).toDouble(0)));
            if (yr > 0) enriched.year = yr;
            QString coverUrl = albObj.value(QStringLiteral("picUrl")).toString().trimmed();
            if (coverUrl.isEmpty()) coverUrl = candidate.remoteCoverUrl;

            QMap<int, QVector<CdReleaseTrack>> discMap;
            for (int i = 0; i < songs.size(); ++i) {
                const QJsonObject so = songs[i].toObject();
                const int dn = parseDiscNumberString(so.value(QStringLiteral("cd")).toString());
                CdReleaseTrack rt;
                rt.trackNumber = so.value(QStringLiteral("no")).toInt(discMap[dn].size() + 1);
                rt.title = so.value(QStringLiteral("name")).toString().trimmed();
                rt.durationMs = static_cast<std::int64_t>(so.value(QStringLiteral("dt")).toDouble(0));

                QStringList artists;
                for (const auto& av : so.value(QStringLiteral("ar")).toArray()) {
                    const QString an = av.toObject().value(QStringLiteral("name")).toString().trimmed();
                    if (!an.isEmpty()) artists << an;
                }
                rt.artist = artists.isEmpty() ? enriched.artist : artists.join(QStringLiteral(" / "));
                discMap[dn].push_back(std::move(rt));
            }

            QVector<CdDiscTracklist> discs;
            for (auto it = discMap.cbegin(); it != discMap.cend(); ++it) {
                CdDiscTracklist dt;
                dt.discNumber = it.key();
                dt.tracks = it.value();
                std::stable_sort(dt.tracks.begin(), dt.tracks.end(),
                                 [](const CdReleaseTrack& a, const CdReleaseTrack& b) {
                                     return a.trackNumber < b.trackNumber;
                                 });
                discs.push_back(std::move(dt));
            }
            applyResolvedMultiDisc(token, toc, enriched, discs, coverUrl);
        });
        return;
    }

    if (candidate.sourceName == QStringLiteral("Apple Music")) {
        QUrl url(QStringLiteral("https://itunes.apple.com/lookup"));
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("id"), candidate.sourceId);
        q.addQueryItem(QStringLiteral("entity"), QStringLiteral("song"));
        q.addQueryItem(QStringLiteral("country"), QStringLiteral("tw"));
        q.addQueryItem(QStringLiteral("lang"), QStringLiteral("zh_tw"));
        url.setQuery(q);

        QNetworkRequest req(url);
        req.setRawHeader("User-Agent", kUserAgent);
        req.setRawHeader("Accept", "application/json");
        req.setTransferTimeout(12000);

        m_activeDetailReply = m_nam.get(req);
        connect(m_activeDetailReply, &QNetworkReply::finished, this,
                [this, token, toc, candidate, reply = m_activeDetailReply]() {
            if (!reply) return;
            const auto err = reply->error();
            const QByteArray body = reply->readAll();
            reply->deleteLater();
            if (m_activeDetailReply == reply) m_activeDetailReply = nullptr;
            if (token != m_requestToken) return;

            if (err != QNetworkReply::NoError || body.isEmpty()) {
                emit searchDetailFailed(QStringLiteral("获取 Apple Music 曲目详情失败，请重试"));
                return;
            }

            const QJsonDocument doc = QJsonDocument::fromJson(body);
            const QJsonArray results = doc.object().value(QStringLiteral("results")).toArray();

            CdReleaseCandidate enriched = candidate;
            QString coverUrl = candidate.remoteCoverUrl;
            QMap<int, QVector<CdReleaseTrack>> discMap;

            for (const auto& v : results) {
                const QJsonObject obj = v.toObject();
                const QString wt = obj.value(QStringLiteral("wrapperType")).toString();
                if (wt == QStringLiteral("collection")) {
                    const QString cn = obj.value(QStringLiteral("collectionName")).toString().trimmed();
                    if (!cn.isEmpty()) enriched.title = cn;
                    const QString an = obj.value(QStringLiteral("artistName")).toString().trimmed();
                    if (!an.isEmpty()) enriched.artist = an;
                    const int yr = parseYearFromDate(obj.value(QStringLiteral("releaseDate")).toString());
                    if (yr > 0) enriched.year = yr;
                    const QString art = upgradeItunesArtworkUrl(obj.value(QStringLiteral("artworkUrl100")).toString());
                    if (!art.isEmpty()) coverUrl = art;
                } else if (wt == QStringLiteral("track")) {
                    const int dn = std::max(1, obj.value(QStringLiteral("discNumber")).toInt(1));
                    CdReleaseTrack rt;
                    rt.trackNumber = obj.value(QStringLiteral("trackNumber")).toInt(discMap[dn].size() + 1);
                    rt.title = obj.value(QStringLiteral("trackName")).toString().trimmed();
                    rt.artist = obj.value(QStringLiteral("artistName")).toString().trimmed();
                    if (rt.artist.isEmpty()) rt.artist = enriched.artist;
                    rt.durationMs = static_cast<std::int64_t>(obj.value(QStringLiteral("trackTimeMillis")).toDouble(0));
                    discMap[dn].push_back(std::move(rt));
                }
            }

            QVector<CdDiscTracklist> discs;
            for (auto it = discMap.cbegin(); it != discMap.cend(); ++it) {
                CdDiscTracklist dt;
                dt.discNumber = it.key();
                dt.tracks = it.value();
                std::stable_sort(dt.tracks.begin(), dt.tracks.end(),
                                 [](const CdReleaseTrack& a, const CdReleaseTrack& b) {
                                     return a.trackNumber < b.trackNumber;
                                 });
                discs.push_back(std::move(dt));
            }
            applyResolvedMultiDisc(token, toc, enriched, discs, coverUrl);
        });
        return;
    }

    // MusicBrainz release detail
    const QUrl url(QStringLiteral("https://musicbrainz.org/ws/2/release/%1?inc=recordings+artists+release-groups+labels&fmt=json")
                       .arg(candidate.sourceId));
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", kUserAgent);
    req.setRawHeader("Accept", "application/json");
    req.setTransferTimeout(12000);

    m_activeDetailReply = m_nam.get(req);
    connect(m_activeDetailReply, &QNetworkReply::finished, this,
            [this, token, toc, candidate, reply = m_activeDetailReply]() {
        if (!reply) return;
        const auto err = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        if (m_activeDetailReply == reply) m_activeDetailReply = nullptr;
        if (token != m_requestToken) return;

        if (err != QNetworkReply::NoError || body.isEmpty()) {
            emit searchDetailFailed(QStringLiteral("获取 MusicBrainz 专辑详情失败，请重试"));
            return;
        }

        const QJsonObject rel = QJsonDocument::fromJson(body).object();
        CdReleaseCandidate enriched = candidate;
        const QString title = rel.value(QStringLiteral("title")).toString().trimmed();
        if (!title.isEmpty()) enriched.title = title;
        const QString artist = extractArtistCredit(rel.value(QStringLiteral("artist-credit")).toArray());
        if (!artist.isEmpty()) enriched.artist = artist;
        const QJsonObject rg = rel.value(QStringLiteral("release-group")).toObject();
        enriched.releaseGroupId = rg.value(QStringLiteral("id")).toString(candidate.releaseGroupId);
        int yr = parseYearFromDate(rel.value(QStringLiteral("date")).toString());
        if (yr == 0) yr = parseYearFromDate(rg.value(QStringLiteral("first-release-date")).toString());
        if (yr > 0) enriched.year = yr;

        QVector<CdDiscTracklist> discs;
        const QJsonArray media = rel.value(QStringLiteral("media")).toArray();
        for (int mi = 0; mi < media.size(); ++mi) {
            const QJsonObject med = media[mi].toObject();
            CdDiscTracklist dt;
            dt.discNumber = std::max(1, med.value(QStringLiteral("position")).toInt(mi + 1));
            dt.title = med.value(QStringLiteral("title")).toString().trimmed();
            const QJsonArray mbTracks = med.value(QStringLiteral("tracks")).toArray();
            for (int ti = 0; ti < mbTracks.size(); ++ti) {
                const QJsonObject tObj = mbTracks[ti].toObject();
                CdReleaseTrack rt;
                rt.trackNumber = tObj.value(QStringLiteral("position")).toInt(ti + 1);
                rt.durationMs = static_cast<std::int64_t>(tObj.value(QStringLiteral("length")).toDouble(0));
                QString tTitle = tObj.value(QStringLiteral("title")).toString().trimmed();
                if (tTitle.isEmpty()) {
                    tTitle = tObj.value(QStringLiteral("recording")).toObject().value(QStringLiteral("title")).toString().trimmed();
                }
                QString tArtist = extractArtistCredit(tObj.value(QStringLiteral("artist-credit")).toArray());
                rt.title = tTitle.isEmpty()
                               ? QStringLiteral("曲目 %1").arg(rt.trackNumber, 2, 10, QLatin1Char('0'))
                               : tTitle;
                rt.artist = tArtist.isEmpty() ? enriched.artist : tArtist;
                dt.tracks.push_back(std::move(rt));
            }
            discs.push_back(std::move(dt));
        }

        applyResolvedMultiDisc(token, toc, enriched, discs, {});
    });
}

void CdMetadataLookup::applyResolvedMultiDisc(std::uint64_t token,
                                              const CdToc& toc,
                                              const CdReleaseCandidate& baseCand,
                                              const QVector<CdDiscTracklist>& discs,
                                              const QString& remoteCoverUrl) {
    if (discs.isEmpty()) {
        emit searchDetailFailed(QStringLiteral("该专辑条目未包含曲目列表，请尝试其他候选版本"));
        return;
    }

    const int bestDiscIdx = std::max(0, pickBestDiscIndexForToc(toc, discs));
    const auto& chosenDisc = discs[bestDiscIdx];

    CdMetadata meta;
    meta.discId = toc.discId;
    meta.releaseId = baseCand.releaseId;
    meta.releaseGroupId = baseCand.releaseGroupId;
    meta.title = baseCand.title.isEmpty() ? QStringLiteral("实体音频 CD") : baseCand.title;
    meta.artist = baseCand.artist.isEmpty() ? QStringLiteral("未知艺术家") : baseCand.artist;
    meta.year = baseCand.year;
    meta.discNumber = std::max(1, chosenDisc.discNumber);
    meta.discTotal = std::max(meta.discNumber, static_cast<int>(discs.size()));
    meta.availableDiscs = discs;
    meta.userEdited = true;

    meta.tracks.reserve(toc.tracks.size());
    for (int i = 0; i < toc.tracks.size(); ++i) {
        CdReleaseTrack rt;
        rt.trackNumber = toc.tracks[i].trackNumber;
        rt.durationMs = toc.tracks[i].durationMs;
        if (i < chosenDisc.tracks.size()) {
            rt.title = chosenDisc.tracks[i].title;
            rt.artist = chosenDisc.tracks[i].artist.isEmpty() ? meta.artist : chosenDisc.tracks[i].artist;
        } else {
            rt.title = QStringLiteral("曲目 %1").arg(rt.trackNumber, 2, 10, QLatin1Char('0'));
            rt.artist = meta.artist;
        }
        meta.tracks.push_back(std::move(rt));
    }

    const QString existingCover = coverCachePath(toc.discId, meta.releaseId);
    if (QFileInfo::exists(existingCover)) {
        meta.coverPath = existingCover;
        meta.palette = core::ColorExtractor::extractFromImage(existingCover);
    }

    saveCachedMetadata(meta);

    QString statusMsg = QStringLiteral("已从 %1 匹配：%2").arg(baseCand.sourceName, meta.title);
    if (meta.discTotal > 1) {
        statusMsg += QStringLiteral(" · 自动选定 DISC %1/%2（%3 首）")
                         .arg(meta.discNumber)
                         .arg(meta.discTotal)
                         .arg(chosenDisc.tracks.size());
    }
    emit searchDetailResolved(meta, statusMsg);

    if (meta.coverPath.isEmpty()) {
        if (!remoteCoverUrl.isEmpty()) {
            startDirectCoverDownload(token, meta.discId, meta.releaseId, remoteCoverUrl);
        } else if (!meta.releaseId.isEmpty() && baseCand.sourceName == QStringLiteral("MusicBrainz")) {
            startCoverDownloadChain(token, meta.discId, meta.releaseId, meta.releaseGroupId, 0);
        }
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

void CdMetadataLookup::fetchCoverFromUrl(const QString& discId,
                                         const QString& releaseKey,
                                         const QString& remoteCoverUrl) {
    if (discId.isEmpty() || remoteCoverUrl.isEmpty()) return;
    const QString existing = coverCachePath(discId, releaseKey);
    if (QFileInfo::exists(existing)) {
        emit coverResolved(discId, releaseKey, existing, core::ColorExtractor::extractFromImage(existing));
        return;
    }
    if (m_activeCoverReply) {
        m_activeCoverReply->abort();
        m_activeCoverReply->deleteLater();
        m_activeCoverReply = nullptr;
    }
    startDirectCoverDownload(m_requestToken, discId, releaseKey, remoteCoverUrl);
}

void CdMetadataLookup::startDirectCoverDownload(std::uint64_t token,
                                                const QString& discId,
                                                const QString& releaseKey,
                                                const QString& remoteUrl) {
    QNetworkRequest req{QUrl(remoteUrl)};
    req.setRawHeader("User-Agent", kBrowserUa);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(14000);

    m_activeCoverReply = m_nam.get(req);
    connect(m_activeCoverReply, &QNetworkReply::finished, this,
            [this, token, discId, releaseKey, reply = m_activeCoverReply]() {
        if (!reply) return;
        const auto err = reply->error();
        const QByteArray imgBytes = reply->readAll();
        reply->deleteLater();
        if (m_activeCoverReply == reply) m_activeCoverReply = nullptr;
        if (token != m_requestToken) return;

        if (err == QNetworkReply::NoError && !imgBytes.isEmpty()) {
            QImage img;
            if (img.loadFromData(imgBytes)) {
                if (img.width() > 1200 || img.height() > 1200) {
                    img = img.scaled(1200, 1200, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                }
                QDir().mkpath(m_cacheDir);
                const QString dst = coverCachePath(discId, releaseKey);
                if (img.save(dst, "JPEG", 92)) {
                    const auto palette = core::ColorExtractor::extractFromImage(dst);
                    emit coverResolved(discId, releaseKey, dst, palette);
                }
            }
        }
    });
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

        if (tier < 2) {
            startCoverDownloadChain(token, discId, releaseId, releaseGroupId, tier + 1);
        }
    });
}

} // namespace cd
