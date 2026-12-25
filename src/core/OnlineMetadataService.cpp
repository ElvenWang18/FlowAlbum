#include "OnlineMetadataService.h"

#include "ColorExtractor.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSet>
#include <QTimeZone>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>

namespace core {

namespace {

constexpr const char* kAppUa = "FlowAlbum/1.0.0 (https://github.com/flowalbum)";
constexpr const char* kBrowserUa = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36";
constexpr const char* kNetEaseCookie = "appver=1.5.0.75771; os=pc";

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

QString sanitizeCacheSegment(const QString& raw) {
    QString out;
    out.reserve(raw.size());
    for (const QChar ch : raw) {
        if (ch.isLetterOrNumber() || ch == QLatin1Char('_') || ch == QLatin1Char('-')) {
            out.append(ch);
        } else {
            out.append(QLatin1Char('_'));
        }
    }
    out = out.trimmed();
    return out.isEmpty() ? QStringLiteral("cover") : out.left(80);
}

QString extractMbArtistCredit(const QJsonArray& credits) {
    QString out;
    for (const auto& v : credits) {
        const QJsonObject obj = v.toObject();
        QString name = obj.value(QStringLiteral("name")).toString();
        if (name.isEmpty()) {
            name = obj.value(QStringLiteral("artist")).toObject().value(QStringLiteral("name")).toString();
        }
        out += name;
        out += obj.value(QStringLiteral("joinphrase")).toString();
    }
    return out.trimmed();
}

int parseYearFromDateString(const QString& dateStr) {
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
    const QString trimmed = s.trimmed();
    if (trimmed.isEmpty()) return 1;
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

QString upgradeHttpsUrl(QString url) {
    url = url.trimmed();
    if (url.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive)) {
        url.replace(0, 7, QStringLiteral("https://"));
    }
    return url;
}

QString upgradeItunesArtworkUrl(const QString& url100) {
    if (url100.isEmpty()) return {};
    QString upgraded = upgradeHttpsUrl(url100);
    upgraded.replace(QStringLiteral("100x100bb"), QStringLiteral("1200x1200bb"));
    upgraded.replace(QStringLiteral("60x60bb"), QStringLiteral("1200x1200bb"));
    return upgraded;
}

int scoreAlbumHit(const OnlineAlbumHit& hit, const QString& query, int expectedTrackCount) {
    int score = 0;
    if (hit.sourceName == QStringLiteral("网易云")) score += 26;
    else if (hit.sourceName == QStringLiteral("Apple Music")) score += 24;
    else score += 14;

    if (containsCjk(hit.title)) score += 14;
    if (containsCjk(hit.artist)) score += 6;
    if (hit.year > 0) score += 6;
    if (!hit.coverUrl.isEmpty()) score += 8;

    const QString qLower = query.trimmed().toLower();
    const QString tLower = hit.title.toLower();
    const QString aLower = hit.artist.toLower();
    if (!qLower.isEmpty()) {
        if (tLower == qLower) score += 40;
        else if (tLower.contains(qLower) || qLower.contains(tLower)) score += 22;
        if (!aLower.isEmpty() && qLower.contains(aLower)) score += 14;
    }

    if (expectedTrackCount > 0 && hit.totalTrackCount > 0) {
        if (hit.totalTrackCount == expectedTrackCount) {
            score += 30;
        } else {
            const int diff = std::abs(hit.totalTrackCount - expectedTrackCount);
            score += std::max(0, 18 - diff * 3);
        }
    }
    return score;
}

QNetworkRequest makeNetEaseRequest(const QUrl& url) {
    QNetworkRequest req(url);
    req.setRawHeader("Cookie", kNetEaseCookie);
    req.setRawHeader("Referer", "https://music.163.com/");
    req.setRawHeader("User-Agent", kBrowserUa);
    req.setRawHeader("Accept", "application/json");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(12000);
    return req;
}

QNetworkRequest makeItunesRequest(const QUrl& url) {
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", kAppUa);
    req.setRawHeader("Accept", "application/json");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(12000);
    return req;
}

QNetworkRequest makeMusicBrainzRequest(const QUrl& url) {
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", kAppUa);
    req.setRawHeader("Accept", "application/json");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(12000);
    return req;
}

void finalizeAlbumDetailTrackList(OnlineAlbumDetail& detail) {
    std::stable_sort(detail.discs.begin(), detail.discs.end(),
                     [](const OnlineDiscTracklist& a, const OnlineDiscTracklist& b) {
                         return a.discNumber < b.discNumber;
                     });
    detail.allTracks.clear();
    for (auto& d : detail.discs) {
        std::stable_sort(d.tracks.begin(), d.tracks.end(),
                         [](const OnlineTrackItem& a, const OnlineTrackItem& b) {
                             return a.trackNumber < b.trackNumber;
                         });
        for (const auto& t : d.tracks) {
            detail.allTracks.push_back(t);
        }
    }
}

} // namespace

OnlineMetadataService::OnlineMetadataService(QString coversDir, QObject* parent)
    : QObject(parent)
    , m_coversDir(std::move(coversDir)) {
    if (!m_coversDir.isEmpty()) {
        QDir().mkpath(m_coversDir);
    }
}

OnlineMetadataService::~OnlineMetadataService() {
    cancelAll();
}

void OnlineMetadataService::setCoversDir(const QString& coversDir) {
    m_coversDir = coversDir;
    if (!m_coversDir.isEmpty()) {
        QDir().mkpath(m_coversDir);
    }
}

QString OnlineMetadataService::coverCachePathForKey(const QString& cacheKey) const {
    return QDir(m_coversDir).filePath(sanitizeCacheSegment(cacheKey) + QStringLiteral(".jpg"));
}

void OnlineMetadataService::cancelAlbumSearch() {
    ++m_albumSearchToken;
    m_pendingAlbumProviders = 0;
    for (auto& r : m_activeAlbumSearchReplies) {
        if (r) {
            r->abort();
            r->deleteLater();
        }
    }
    m_activeAlbumSearchReplies.clear();
    m_albumSearchResults.clear();
}

void OnlineMetadataService::cancelDetailFetch() {
    ++m_detailToken;
    if (m_activeDetailReply) {
        m_activeDetailReply->abort();
        m_activeDetailReply->deleteLater();
        m_activeDetailReply = nullptr;
    }
}

void OnlineMetadataService::cancelCoverSearch() {
    ++m_coverSearchToken;
    m_pendingCoverProviders = 0;
    for (auto& r : m_activeCoverSearchReplies) {
        if (r) {
            r->abort();
            r->deleteLater();
        }
    }
    m_activeCoverSearchReplies.clear();
    m_coverSearchResults.clear();
}

void OnlineMetadataService::cancelAll() {
    cancelAlbumSearch();
    cancelDetailFetch();
    cancelCoverSearch();
    for (auto it = m_activeCoverDownloads.begin(); it != m_activeCoverDownloads.end(); ++it) {
        if (it.value()) {
            it.value()->abort();
            it.value()->deleteLater();
        }
    }
    m_activeCoverDownloads.clear();
}

// =============================================================================
// MULTI-SOURCE ALBUM SEARCH
// =============================================================================

void OnlineMetadataService::searchAlbums(const QString& query,
                                         const QString& sourceFilter,
                                         int expectedTrackCount) {
    cancelAlbumSearch();
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        emit albumSearchUpdated({}, true, QStringLiteral("请输入专辑名或歌手关键词"));
        return;
    }

    const std::uint64_t token = ++m_albumSearchToken;
    m_albumSearchResults.clear();

    const QString filter = sourceFilter.trimmed().toLower();
    const bool useNetEase = (filter.isEmpty() || filter == QStringLiteral("all") || filter == QStringLiteral("netease"));
    const bool useItunes = (filter.isEmpty() || filter == QStringLiteral("all") || filter == QStringLiteral("itunes"));
    const bool useMb = (filter.isEmpty() || filter == QStringLiteral("all") || filter == QStringLiteral("musicbrainz"));

    m_pendingAlbumProviders = (useNetEase ? 1 : 0) + (useItunes ? 1 : 0) + (useMb ? 1 : 0);
    if (m_pendingAlbumProviders == 0) {
        emit albumSearchUpdated({}, true, QStringLiteral("未选择检索来源"));
        return;
    }

    if (useNetEase) dispatchNetEaseAlbumSearch(token, trimmed, expectedTrackCount);
    if (useItunes) dispatchItunesAlbumSearch(token, trimmed, expectedTrackCount);
    if (useMb) dispatchMusicBrainzAlbumSearch(token, trimmed, expectedTrackCount);
}

void OnlineMetadataService::dispatchNetEaseAlbumSearch(std::uint64_t token,
                                                       const QString& query,
                                                       int expectedTrackCount) {
    QUrl url(QStringLiteral("https://music.163.com/api/search/get"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("s"), query);
    q.addQueryItem(QStringLiteral("type"), QStringLiteral("10")); // Album search
    q.addQueryItem(QStringLiteral("limit"), QStringLiteral("10"));
    url.setQuery(q);

    QNetworkReply* reply = m_nam.get(makeNetEaseRequest(url));
    m_activeAlbumSearchReplies.push_back(reply);

    connect(reply, &QNetworkReply::finished, this, [this, token, query, expectedTrackCount, reply]() {
        if (!reply) return;
        const auto err = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        if (token != m_albumSearchToken) return;

        QVector<OnlineAlbumHit> hits;
        if (err == QNetworkReply::NoError && !body.isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(body);
            const QJsonArray albums = doc.object().value(QStringLiteral("result")).toObject()
                                          .value(QStringLiteral("albums")).toArray();
            for (const auto& v : albums) {
                const QJsonObject ao = v.toObject();
                const qint64 id = static_cast<qint64>(ao.value(QStringLiteral("id")).toDouble(0));
                if (id <= 0) continue;

                OnlineAlbumHit h;
                h.sourceName = QStringLiteral("网易云");
                h.sourceId = QString::number(id);
                h.title = ao.value(QStringLiteral("name")).toString().trimmed();
                h.artist = ao.value(QStringLiteral("artist")).toObject().value(QStringLiteral("name")).toString().trimmed();
                h.year = parseYearFromEpochMs(static_cast<qint64>(ao.value(QStringLiteral("publishTime")).toDouble(0)));
                h.totalTrackCount = ao.value(QStringLiteral("size")).toInt(0);
                h.label = ao.value(QStringLiteral("company")).toString().trimmed();
                h.coverUrl = upgradeHttpsUrl(ao.value(QStringLiteral("picUrl")).toString());
                h.resolutionText = h.coverUrl.isEmpty() ? QString() : QStringLiteral("原图 HD");
                h.matchScore = scoreAlbumHit(h, query, expectedTrackCount);
                hits.push_back(std::move(h));
            }
        }
        onAlbumProviderFinished(token, hits);
    });
}

void OnlineMetadataService::dispatchItunesAlbumSearch(std::uint64_t token,
                                                      const QString& query,
                                                      int expectedTrackCount) {
    QUrl url(QStringLiteral("https://itunes.apple.com/search"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("term"), query);
    q.addQueryItem(QStringLiteral("entity"), QStringLiteral("album"));
    q.addQueryItem(QStringLiteral("country"), QStringLiteral("tw"));
    q.addQueryItem(QStringLiteral("lang"), QStringLiteral("zh_tw"));
    q.addQueryItem(QStringLiteral("limit"), QStringLiteral("10"));
    url.setQuery(q);

    QNetworkReply* reply = m_nam.get(makeItunesRequest(url));
    m_activeAlbumSearchReplies.push_back(reply);

    connect(reply, &QNetworkReply::finished, this, [this, token, query, expectedTrackCount, reply]() {
        if (!reply) return;
        const auto err = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        if (token != m_albumSearchToken) return;

        QVector<OnlineAlbumHit> hits;
        if (err == QNetworkReply::NoError && !body.isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(body);
            const QJsonArray results = doc.object().value(QStringLiteral("results")).toArray();
            for (const auto& v : results) {
                const QJsonObject ao = v.toObject();
                const qint64 cid = static_cast<qint64>(ao.value(QStringLiteral("collectionId")).toDouble(0));
                if (cid <= 0) continue;

                OnlineAlbumHit h;
                h.sourceName = QStringLiteral("Apple Music");
                h.sourceId = QString::number(cid);
                h.title = ao.value(QStringLiteral("collectionName")).toString().trimmed();
                h.artist = ao.value(QStringLiteral("artistName")).toString().trimmed();
                h.year = parseYearFromDateString(ao.value(QStringLiteral("releaseDate")).toString());
                h.totalTrackCount = ao.value(QStringLiteral("trackCount")).toInt(0);
                h.country = ao.value(QStringLiteral("country")).toString();
                h.coverUrl = upgradeItunesArtworkUrl(ao.value(QStringLiteral("artworkUrl100")).toString());
                h.resolutionText = h.coverUrl.isEmpty() ? QString() : QStringLiteral("1200×1200");
                h.matchScore = scoreAlbumHit(h, query, expectedTrackCount);
                hits.push_back(std::move(h));
            }
        }
        onAlbumProviderFinished(token, hits);
    });
}

void OnlineMetadataService::dispatchMusicBrainzAlbumSearch(std::uint64_t token,
                                                           const QString& query,
                                                           int expectedTrackCount) {
    QUrl url(QStringLiteral("https://musicbrainz.org/ws/2/release/"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("query"), query);
    q.addQueryItem(QStringLiteral("fmt"), QStringLiteral("json"));
    q.addQueryItem(QStringLiteral("limit"), QStringLiteral("8"));
    url.setQuery(q);

    QNetworkReply* reply = m_nam.get(makeMusicBrainzRequest(url));
    m_activeAlbumSearchReplies.push_back(reply);

    connect(reply, &QNetworkReply::finished, this, [this, token, query, expectedTrackCount, reply]() {
        if (!reply) return;
        const auto err = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        if (token != m_albumSearchToken) return;

        QVector<OnlineAlbumHit> hits;
        if (err == QNetworkReply::NoError && !body.isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(body);
            const QJsonArray releases = doc.object().value(QStringLiteral("releases")).toArray();
            for (const auto& v : releases) {
                const QJsonObject rel = v.toObject();
                const QString rid = rel.value(QStringLiteral("id")).toString();
                if (rid.isEmpty()) continue;

                OnlineAlbumHit h;
                h.sourceName = QStringLiteral("MusicBrainz");
                h.sourceId = rid;
                h.releaseGroupId = rel.value(QStringLiteral("release-group")).toObject().value(QStringLiteral("id")).toString();
                h.title = rel.value(QStringLiteral("title")).toString().trimmed();
                h.artist = extractMbArtistCredit(rel.value(QStringLiteral("artist-credit")).toArray());
                h.year = parseYearFromDateString(rel.value(QStringLiteral("date")).toString());
                h.country = rel.value(QStringLiteral("country")).toString();
                const QJsonArray media = rel.value(QStringLiteral("media")).toArray();
                h.discTotal = std::max(1, static_cast<int>(media.size()));
                int totalTracks = 0;
                for (const auto& mv : media) {
                    totalTracks += mv.toObject().value(QStringLiteral("track-count")).toInt(0);
                }
                h.totalTrackCount = totalTracks;
                h.coverUrl = QStringLiteral("https://coverartarchive.org/release/%1/front-500").arg(rid);
                h.resolutionText = QStringLiteral("500×500+");
                h.matchScore = scoreAlbumHit(h, query, expectedTrackCount);
                hits.push_back(std::move(h));
            }
        }
        onAlbumProviderFinished(token, hits);
    });
}

void OnlineMetadataService::onAlbumProviderFinished(std::uint64_t token,
                                                    const QVector<OnlineAlbumHit>& hits) {
    if (token != m_albumSearchToken) return;

    for (const auto& h : hits) {
        m_albumSearchResults.push_back(h);
    }
    std::stable_sort(m_albumSearchResults.begin(), m_albumSearchResults.end(),
                     [](const OnlineAlbumHit& a, const OnlineAlbumHit& b) {
                         return a.matchScore > b.matchScore;
                     });

    m_pendingAlbumProviders = std::max(0, m_pendingAlbumProviders - 1);
    const bool done = (m_pendingAlbumProviders == 0);
    const QString msg = done
                            ? (m_albumSearchResults.isEmpty()
                                   ? QStringLiteral("未找到匹配专辑，可尝试更换关键词")
                                   : QStringLiteral("共找到 %1 个候选专辑").arg(m_albumSearchResults.size()))
                            : QStringLiteral("已找到 %1 个候选，继续检索其余曲库...").arg(m_albumSearchResults.size());
    emit albumSearchUpdated(m_albumSearchResults, done, msg);
}

// =============================================================================
// FULL MULTI-DISC ALBUM DETAIL FETCH
// =============================================================================

void OnlineMetadataService::fetchAlbumDetail(const OnlineAlbumHit& hit) {
    cancelDetailFetch();
    const std::uint64_t token = ++m_detailToken;

    if (hit.sourceName == QStringLiteral("网易云")) {
        const QUrl url(QStringLiteral("https://music.163.com/api/v1/album/%1").arg(hit.sourceId));
        m_activeDetailReply = m_nam.get(makeNetEaseRequest(url));
        connect(m_activeDetailReply, &QNetworkReply::finished, this,
                [this, token, hit, reply = m_activeDetailReply]() {
            if (!reply) return;
            const auto err = reply->error();
            const QByteArray body = reply->readAll();
            reply->deleteLater();
            if (m_activeDetailReply == reply) m_activeDetailReply = nullptr;
            if (token != m_detailToken) return;

            if (err != QNetworkReply::NoError || body.isEmpty()) {
                emit albumDetailFailed(QStringLiteral("获取网易云专辑详情失败，请重试"));
                return;
            }

            const QJsonObject rootObj = QJsonDocument::fromJson(body).object();
            const QJsonObject albObj = rootObj.value(QStringLiteral("album")).toObject();
            const QJsonArray songs = rootObj.value(QStringLiteral("songs")).toArray();

            OnlineAlbumDetail detail;
            detail.sourceName = hit.sourceName;
            detail.sourceId = hit.sourceId;
            detail.title = albObj.value(QStringLiteral("name")).toString().trimmed();
            if (detail.title.isEmpty()) detail.title = hit.title;
            detail.artist = albObj.value(QStringLiteral("artist")).toObject().value(QStringLiteral("name")).toString().trimmed();
            if (detail.artist.isEmpty()) detail.artist = hit.artist;
            detail.year = parseYearFromEpochMs(static_cast<qint64>(albObj.value(QStringLiteral("publishTime")).toDouble(0)));
            if (detail.year <= 0) detail.year = hit.year;
            detail.label = albObj.value(QStringLiteral("company")).toString().trimmed();
            detail.coverUrl = upgradeHttpsUrl(albObj.value(QStringLiteral("picUrl")).toString());
            if (detail.coverUrl.isEmpty()) detail.coverUrl = hit.coverUrl;

            QMap<int, QVector<OnlineTrackItem>> discMap;
            for (const auto& sv : songs) {
                const QJsonObject so = sv.toObject();
                const int dn = parseDiscNumberString(so.value(QStringLiteral("cd")).toString());
                OnlineTrackItem item;
                item.discNumber = dn;
                item.trackNumber = so.value(QStringLiteral("no")).toInt(static_cast<int>(discMap[dn].size()) + 1);
                item.title = so.value(QStringLiteral("name")).toString().trimmed();
                item.durationMs = static_cast<std::int64_t>(so.value(QStringLiteral("dt")).toDouble(0));

                QStringList artists;
                for (const auto& av : so.value(QStringLiteral("ar")).toArray()) {
                    const QString an = av.toObject().value(QStringLiteral("name")).toString().trimmed();
                    if (!an.isEmpty()) artists << an;
                }
                item.artist = artists.isEmpty() ? detail.artist : artists.join(QStringLiteral(" / "));
                discMap[dn].push_back(std::move(item));
            }

            for (auto it = discMap.cbegin(); it != discMap.cend(); ++it) {
                OnlineDiscTracklist dl;
                dl.discNumber = it.key();
                dl.tracks = it.value();
                detail.discs.push_back(std::move(dl));
            }
            finalizeAlbumDetailTrackList(detail);
            emit albumDetailReady(detail);
        });
        return;
    }

    if (hit.sourceName == QStringLiteral("Apple Music")) {
        QUrl url(QStringLiteral("https://itunes.apple.com/lookup"));
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("id"), hit.sourceId);
        q.addQueryItem(QStringLiteral("entity"), QStringLiteral("song"));
        q.addQueryItem(QStringLiteral("country"), QStringLiteral("tw"));
        q.addQueryItem(QStringLiteral("lang"), QStringLiteral("zh_tw"));
        url.setQuery(q);

        m_activeDetailReply = m_nam.get(makeItunesRequest(url));
        connect(m_activeDetailReply, &QNetworkReply::finished, this,
                [this, token, hit, reply = m_activeDetailReply]() {
            if (!reply) return;
            const auto err = reply->error();
            const QByteArray body = reply->readAll();
            reply->deleteLater();
            if (m_activeDetailReply == reply) m_activeDetailReply = nullptr;
            if (token != m_detailToken) return;

            if (err != QNetworkReply::NoError || body.isEmpty()) {
                emit albumDetailFailed(QStringLiteral("获取 Apple Music 专辑详情失败，请重试"));
                return;
            }

            const QJsonArray results = QJsonDocument::fromJson(body).object().value(QStringLiteral("results")).toArray();

            OnlineAlbumDetail detail;
            detail.sourceName = hit.sourceName;
            detail.sourceId = hit.sourceId;
            detail.title = hit.title;
            detail.artist = hit.artist;
            detail.year = hit.year;
            detail.country = hit.country;
            detail.coverUrl = hit.coverUrl;

            QMap<int, QVector<OnlineTrackItem>> discMap;
            for (const auto& v : results) {
                const QJsonObject obj = v.toObject();
                const QString wt = obj.value(QStringLiteral("wrapperType")).toString();
                if (wt == QStringLiteral("collection")) {
                    const QString cn = obj.value(QStringLiteral("collectionName")).toString().trimmed();
                    if (!cn.isEmpty()) detail.title = cn;
                    const QString an = obj.value(QStringLiteral("artistName")).toString().trimmed();
                    if (!an.isEmpty()) detail.artist = an;
                    const int yr = parseYearFromDateString(obj.value(QStringLiteral("releaseDate")).toString());
                    if (yr > 0) detail.year = yr;
                    const QString art = upgradeItunesArtworkUrl(obj.value(QStringLiteral("artworkUrl100")).toString());
                    if (!art.isEmpty()) detail.coverUrl = art;
                } else if (wt == QStringLiteral("track")) {
                    const int dn = std::max(1, obj.value(QStringLiteral("discNumber")).toInt(1));
                    OnlineTrackItem item;
                    item.discNumber = dn;
                    item.trackNumber = obj.value(QStringLiteral("trackNumber")).toInt(static_cast<int>(discMap[dn].size()) + 1);
                    item.title = obj.value(QStringLiteral("trackName")).toString().trimmed();
                    item.artist = obj.value(QStringLiteral("artistName")).toString().trimmed();
                    if (item.artist.isEmpty()) item.artist = detail.artist;
                    item.durationMs = static_cast<std::int64_t>(obj.value(QStringLiteral("trackTimeMillis")).toDouble(0));
                    discMap[dn].push_back(std::move(item));
                }
            }

            for (auto it = discMap.cbegin(); it != discMap.cend(); ++it) {
                OnlineDiscTracklist dl;
                dl.discNumber = it.key();
                dl.tracks = it.value();
                detail.discs.push_back(std::move(dl));
            }
            finalizeAlbumDetailTrackList(detail);
            emit albumDetailReady(detail);
        });
        return;
    }

    // MusicBrainz release detail
    const QUrl url(QStringLiteral("https://musicbrainz.org/ws/2/release/%1?inc=recordings+artists+release-groups+labels&fmt=json")
                       .arg(hit.sourceId));
    m_activeDetailReply = m_nam.get(makeMusicBrainzRequest(url));
    connect(m_activeDetailReply, &QNetworkReply::finished, this,
            [this, token, hit, reply = m_activeDetailReply]() {
        if (!reply) return;
        const auto err = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        if (m_activeDetailReply == reply) m_activeDetailReply = nullptr;
        if (token != m_detailToken) return;

        if (err != QNetworkReply::NoError || body.isEmpty()) {
            emit albumDetailFailed(QStringLiteral("获取 MusicBrainz 专辑详情失败，请重试"));
            return;
        }

        const QJsonObject rel = QJsonDocument::fromJson(body).object();
        OnlineAlbumDetail detail;
        detail.sourceName = hit.sourceName;
        detail.sourceId = hit.sourceId;
        detail.title = rel.value(QStringLiteral("title")).toString().trimmed();
        if (detail.title.isEmpty()) detail.title = hit.title;
        detail.artist = extractMbArtistCredit(rel.value(QStringLiteral("artist-credit")).toArray());
        if (detail.artist.isEmpty()) detail.artist = hit.artist;

        const QJsonObject rg = rel.value(QStringLiteral("release-group")).toObject();
        detail.releaseGroupId = rg.value(QStringLiteral("id")).toString(hit.releaseGroupId);
        detail.year = parseYearFromDateString(rel.value(QStringLiteral("date")).toString());
        if (detail.year <= 0) detail.year = parseYearFromDateString(rg.value(QStringLiteral("first-release-date")).toString());
        if (detail.year <= 0) detail.year = hit.year;
        detail.country = rel.value(QStringLiteral("country")).toString(hit.country);
        detail.coverUrl = QStringLiteral("https://coverartarchive.org/release/%1/front-500").arg(hit.sourceId);

        const QJsonArray media = rel.value(QStringLiteral("media")).toArray();
        for (int mi = 0; mi < media.size(); ++mi) {
            const QJsonObject med = media[mi].toObject();
            OnlineDiscTracklist dl;
            dl.discNumber = std::max(1, med.value(QStringLiteral("position")).toInt(mi + 1));
            dl.title = med.value(QStringLiteral("title")).toString().trimmed();

            const QJsonArray mbTracks = med.value(QStringLiteral("tracks")).toArray();
            for (int ti = 0; ti < mbTracks.size(); ++ti) {
                const QJsonObject tObj = mbTracks[ti].toObject();
                OnlineTrackItem item;
                item.discNumber = dl.discNumber;
                item.trackNumber = tObj.value(QStringLiteral("position")).toInt(ti + 1);
                item.durationMs = static_cast<std::int64_t>(tObj.value(QStringLiteral("length")).toDouble(0));
                QString tTitle = tObj.value(QStringLiteral("title")).toString().trimmed();
                if (tTitle.isEmpty()) {
                    tTitle = tObj.value(QStringLiteral("recording")).toObject().value(QStringLiteral("title")).toString().trimmed();
                }
                QString tArtist = extractMbArtistCredit(tObj.value(QStringLiteral("artist-credit")).toArray());
                if (tArtist.isEmpty()) {
                    tArtist = extractMbArtistCredit(tObj.value(QStringLiteral("recording")).toObject().value(QStringLiteral("artist-credit")).toArray());
                }
                item.title = tTitle;
                item.artist = tArtist.isEmpty() ? detail.artist : tArtist;
                dl.tracks.push_back(std::move(item));
            }
            detail.discs.push_back(std::move(dl));
        }

        finalizeAlbumDetailTrackList(detail);
        emit albumDetailReady(detail);
    });
}

// =============================================================================
// HD COVER ART SEARCH
// =============================================================================

void OnlineMetadataService::searchCovers(const QString& query) {
    cancelCoverSearch();
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        emit coverSearchReady({}, QStringLiteral("请输入专辑或歌手关键词搜索高清封面"));
        return;
    }

    const std::uint64_t token = ++m_coverSearchToken;
    m_coverSearchResults.clear();
    m_pendingCoverProviders = 3;

    dispatchItunesCoverSearch(token, trimmed);
    dispatchNetEaseCoverSearch(token, trimmed);
    dispatchMusicBrainzCoverSearch(token, trimmed);
}

void OnlineMetadataService::dispatchItunesCoverSearch(std::uint64_t token, const QString& query) {
    QUrl url(QStringLiteral("https://itunes.apple.com/search"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("term"), query);
    q.addQueryItem(QStringLiteral("entity"), QStringLiteral("album"));
    q.addQueryItem(QStringLiteral("country"), QStringLiteral("tw"));
    q.addQueryItem(QStringLiteral("lang"), QStringLiteral("zh_tw"));
    q.addQueryItem(QStringLiteral("limit"), QStringLiteral("8"));
    url.setQuery(q);

    QNetworkReply* reply = m_nam.get(makeItunesRequest(url));
    m_activeCoverSearchReplies.push_back(reply);

    connect(reply, &QNetworkReply::finished, this, [this, token, reply]() {
        if (!reply) return;
        const auto err = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        if (token != m_coverSearchToken) return;

        QVector<OnlineCoverHit> covers;
        if (err == QNetworkReply::NoError && !body.isEmpty()) {
            const QJsonArray results = QJsonDocument::fromJson(body).object().value(QStringLiteral("results")).toArray();
            for (const auto& v : results) {
                const QJsonObject ao = v.toObject();
                const QString coverUrl = upgradeItunesArtworkUrl(ao.value(QStringLiteral("artworkUrl100")).toString());
                if (coverUrl.isEmpty()) continue;

                OnlineCoverHit c;
                c.sourceName = QStringLiteral("Apple Music");
                c.title = ao.value(QStringLiteral("collectionName")).toString().trimmed();
                c.artist = ao.value(QStringLiteral("artistName")).toString().trimmed();
                c.coverUrl = coverUrl;
                c.resolutionText = QStringLiteral("1200×1200");
                covers.push_back(std::move(c));
            }
        }
        onCoverProviderFinished(token, covers);
    });
}

void OnlineMetadataService::dispatchNetEaseCoverSearch(std::uint64_t token, const QString& query) {
    QUrl url(QStringLiteral("https://music.163.com/api/search/get"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("s"), query);
    q.addQueryItem(QStringLiteral("type"), QStringLiteral("10"));
    q.addQueryItem(QStringLiteral("limit"), QStringLiteral("8"));
    url.setQuery(q);

    QNetworkReply* reply = m_nam.get(makeNetEaseRequest(url));
    m_activeCoverSearchReplies.push_back(reply);

    connect(reply, &QNetworkReply::finished, this, [this, token, reply]() {
        if (!reply) return;
        const auto err = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        if (token != m_coverSearchToken) return;

        QVector<OnlineCoverHit> covers;
        if (err == QNetworkReply::NoError && !body.isEmpty()) {
            const QJsonArray albums = QJsonDocument::fromJson(body).object()
                                          .value(QStringLiteral("result")).toObject()
                                          .value(QStringLiteral("albums")).toArray();
            for (const auto& v : albums) {
                const QJsonObject ao = v.toObject();
                const QString coverUrl = upgradeHttpsUrl(ao.value(QStringLiteral("picUrl")).toString());
                if (coverUrl.isEmpty()) continue;

                OnlineCoverHit c;
                c.sourceName = QStringLiteral("网易云");
                c.title = ao.value(QStringLiteral("name")).toString().trimmed();
                c.artist = ao.value(QStringLiteral("artist")).toObject().value(QStringLiteral("name")).toString().trimmed();
                c.coverUrl = coverUrl;
                c.resolutionText = QStringLiteral("原图 HD");
                covers.push_back(std::move(c));
            }
        }
        onCoverProviderFinished(token, covers);
    });
}

void OnlineMetadataService::dispatchMusicBrainzCoverSearch(std::uint64_t token, const QString& query) {
    QUrl url(QStringLiteral("https://musicbrainz.org/ws/2/release/"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("query"), query);
    q.addQueryItem(QStringLiteral("fmt"), QStringLiteral("json"));
    q.addQueryItem(QStringLiteral("limit"), QStringLiteral("5"));
    url.setQuery(q);

    QNetworkReply* reply = m_nam.get(makeMusicBrainzRequest(url));
    m_activeCoverSearchReplies.push_back(reply);

    connect(reply, &QNetworkReply::finished, this, [this, token, reply]() {
        if (!reply) return;
        const auto err = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        if (token != m_coverSearchToken) return;

        QVector<OnlineCoverHit> covers;
        if (err == QNetworkReply::NoError && !body.isEmpty()) {
            const QJsonArray releases = QJsonDocument::fromJson(body).object().value(QStringLiteral("releases")).toArray();
            for (const auto& v : releases) {
                const QJsonObject rel = v.toObject();
                const QString rid = rel.value(QStringLiteral("id")).toString();
                if (rid.isEmpty()) continue;

                OnlineCoverHit c;
                c.sourceName = QStringLiteral("Cover Art Archive");
                c.title = rel.value(QStringLiteral("title")).toString().trimmed();
                c.artist = extractMbArtistCredit(rel.value(QStringLiteral("artist-credit")).toArray());
                c.coverUrl = QStringLiteral("https://coverartarchive.org/release/%1/front-500").arg(rid);
                c.resolutionText = QStringLiteral("500×500+");
                covers.push_back(std::move(c));
            }
        }
        onCoverProviderFinished(token, covers);
    });
}

void OnlineMetadataService::onCoverProviderFinished(std::uint64_t token,
                                                    const QVector<OnlineCoverHit>& covers) {
    if (token != m_coverSearchToken) return;

    QSet<QString> seen;
    for (const auto& existing : m_coverSearchResults) {
        seen.insert(existing.coverUrl);
    }
    for (const auto& c : covers) {
        if (!c.coverUrl.isEmpty() && !seen.contains(c.coverUrl)) {
            seen.insert(c.coverUrl);
            m_coverSearchResults.push_back(c);
        }
    }

    m_pendingCoverProviders = std::max(0, m_pendingCoverProviders - 1);
    if (m_pendingCoverProviders == 0) {
        // Order HD sources first (Apple Music & NetEase ahead of Cover Art Archive)
        auto sourceRank = [](const QString& src) -> int {
            if (src == QStringLiteral("Apple Music")) return 0;
            if (src == QStringLiteral("网易云")) return 1;
            return 2;
        };
        std::stable_sort(m_coverSearchResults.begin(), m_coverSearchResults.end(),
                         [&](const OnlineCoverHit& a, const OnlineCoverHit& b) {
                             return sourceRank(a.sourceName) < sourceRank(b.sourceName);
                         });

        const QString status = m_coverSearchResults.isEmpty()
                                   ? QStringLiteral("未找到在线封面，请更换关键词或选择本地图片")
                                   : QStringLiteral("找到 %1 张高清候选封面").arg(m_coverSearchResults.size());
        emit coverSearchReady(m_coverSearchResults, status);
    }
}

// =============================================================================
// COVER DOWNLOAD TO LOCAL CACHE + PALETTE EXTRACTION
// =============================================================================

void OnlineMetadataService::downloadCoverToCache(const QString& cacheKey,
                                                 const QString& remoteUrl,
                                                 const QString& fallbackUrl) {
    if (cacheKey.isEmpty() || remoteUrl.trimmed().isEmpty()) {
        emit coverDownloadFailed(cacheKey, QStringLiteral("封面地址为空"));
        return;
    }

    if (auto it = m_activeCoverDownloads.find(cacheKey); it != m_activeCoverDownloads.end()) {
        if (it.value()) {
            it.value()->abort();
            it.value()->deleteLater();
        }
        m_activeCoverDownloads.erase(it);
    }

    QString autoFallback = fallbackUrl;
    if (autoFallback.isEmpty() && remoteUrl.endsWith(QStringLiteral("/front-500"))) {
        autoFallback = remoteUrl;
        autoFallback.chop(4); // "/front-500" -> "/front"
    }

    startCoverDownloadInternal(cacheKey, upgradeHttpsUrl(remoteUrl), upgradeHttpsUrl(autoFallback));
}

void OnlineMetadataService::startCoverDownloadInternal(const QString& cacheKey,
                                                       const QString& remoteUrl,
                                                       const QString& fallbackUrl) {
    QNetworkRequest req{QUrl(remoteUrl)};
    req.setRawHeader("User-Agent", kBrowserUa);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(15000);

    QNetworkReply* reply = m_nam.get(req);
    m_activeCoverDownloads.insert(cacheKey, reply);

    connect(reply, &QNetworkReply::finished, this,
            [this, cacheKey, fallbackUrl, reply]() {
        if (!reply) return;
        const auto err = reply->error();
        const QByteArray bytes = reply->readAll();
        const bool isCurrent = (m_activeCoverDownloads.value(cacheKey) == reply);
        if (isCurrent) {
            m_activeCoverDownloads.remove(cacheKey);
        }
        reply->deleteLater();
        if (!isCurrent) {
            return;
        }

        if (err == QNetworkReply::NoError && !bytes.isEmpty()) {
            QImage img;
            if (img.loadFromData(bytes)) {
                if (img.width() > 1400 || img.height() > 1400) {
                    img = img.scaled(1400, 1400, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                }
                if (!m_coversDir.isEmpty()) {
                    QDir().mkpath(m_coversDir);
                }
                const QString dst = coverCachePathForKey(cacheKey);
                if (img.save(dst, "JPEG", 92)) {
                    const AlbumPalette palette = ColorExtractor::extractFromImage(dst);
                    emit coverDownloaded(cacheKey, dst, palette);
                    return;
                }
            }
        }

        if (!fallbackUrl.isEmpty()) {
            startCoverDownloadInternal(cacheKey, fallbackUrl, {});
            return;
        }

        emit coverDownloadFailed(cacheKey, QStringLiteral("封面下载失败或图片格式无效"));
    });
}

} // namespace core
