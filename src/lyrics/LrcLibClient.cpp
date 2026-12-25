#include "LrcLibClient.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>

namespace lyrics {
namespace {

QNetworkRequest makeLrcLibRequest(const QUrl& url, int timeoutMs) {
    QNetworkRequest req(url);
    req.setTransferTimeout(timeoutMs);
    req.setRawHeader("User-Agent", "FlowAlbum/0.5.0 (https://github.com/flowalbum)");
    req.setRawHeader("Accept", "application/json");
    return req;
}

QNetworkRequest makeNetEaseRequest(const QUrl& url, int timeoutMs) {
    QNetworkRequest req(url);
    req.setTransferTimeout(timeoutMs);
    req.setRawHeader("Referer", "https://music.163.com/");
    req.setRawHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    req.setRawHeader("Accept", "application/json");
    return req;
}

QString normalizeMatchString(const QString& raw) {
    QString s = raw.trimmed().toLower();
    // Remove common bracketed edition suffixes like "(苏打绿版)" / "[Live]" for fuzzy matching
    static const QRegularExpression parens(QStringLiteral(R"([\s]*[\(\[（【][^\)\]）】]*[\)\]）】])"));
    s.remove(parens);
    return s.simplified();
}

RemoteLyricResult parseJsonEntry(const QJsonObject& obj) {
    RemoteLyricResult res;
    res.providerName = QStringLiteral("lrclib");
    res.instrumental = obj.value(QStringLiteral("instrumental")).toBool(false);
    res.syncedLyrics = obj.value(QStringLiteral("syncedLyrics")).toString().trimmed();
    res.plainLyrics = obj.value(QStringLiteral("plainLyrics")).toString().trimmed();
    res.success = res.instrumental || !res.syncedLyrics.isEmpty() || !res.plainLyrics.isEmpty();
    return res;
}

} // namespace

LrcLibClient::LrcLibClient(QObject* parent)
    : QObject(parent) {}

void LrcLibClient::fetchAsync(const LyricQuery& query,
                              std::function<void(const RemoteLyricResult&)> callback) {
    if (query.title.trimmed().isEmpty()) {
        RemoteLyricResult res;
        res.notFound = true;
        if (callback) callback(res);
        return;
    }

    // Priority 1: NetEase Cloud Music (delivers true millisecond YRC word-by-word lyrics + translation/romaji!)
    fetchNetEaseFirst(query, std::move(callback));
}

void LrcLibClient::fetchNetEaseFirst(const LyricQuery& query,
                                     std::function<void(const RemoteLyricResult&)> callback) {
    QString term = query.title.trimmed();
    if (!query.artist.trimmed().isEmpty() && query.artist.trimmed() != QStringLiteral("未知艺术家")) {
        term = query.artist.trimmed() + QLatin1Char(' ') + term;
    }

    QUrl url(QStringLiteral("https://music.163.com/api/search/get"));
    QUrlQuery uq;
    uq.addQueryItem(QStringLiteral("s"), term);
    uq.addQueryItem(QStringLiteral("type"), QStringLiteral("1")); // Song search
    uq.addQueryItem(QStringLiteral("limit"), QStringLiteral("8"));
    url.setQuery(uq);

    QNetworkReply* reply = m_nam.get(makeNetEaseRequest(url, kTimeoutMs));
    connect(reply, &QNetworkReply::finished, this, [this, reply, query, cb = std::move(callback)]() mutable {
        const auto netErr = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();

        if (netErr == QNetworkReply::NoError && !body.isEmpty()) {
            const auto doc = QJsonDocument::fromJson(body);
            const QJsonArray songs = doc.object().value(QStringLiteral("result")).toObject()
                                         .value(QStringLiteral("songs")).toArray();
            if (!songs.isEmpty()) {
                const QString targetTitle = normalizeMatchString(query.title);
                const QString targetArtist = normalizeMatchString(query.artist);
                const double targetSec = query.durationMs > 0 ? (query.durationMs / 1000.0) : -1.0;

                qint64 bestId = 0;
                double bestScore = -1e9;

                for (const auto& sv : songs) {
                    const QJsonObject so = sv.toObject();
                    const qint64 sid = static_cast<qint64>(so.value(QStringLiteral("id")).toDouble(0));
                    if (sid <= 0) continue;

                    const QString name = normalizeMatchString(so.value(QStringLiteral("name")).toString());
                    QString artistName;
                    const QJsonArray arts = so.value(QStringLiteral("artists")).toArray();
                    if (!arts.isEmpty()) {
                        artistName = normalizeMatchString(arts.first().toObject().value(QStringLiteral("name")).toString());
                    }
                    const double durSec = so.value(QStringLiteral("duration")).toDouble(0.0) / 1000.0;

                    double score = 0.0;
                    if (name == targetTitle) score += 60.0;
                    else if (name.contains(targetTitle) || targetTitle.contains(name)) score += 32.0;
                    else continue; // Title must at least loosely match

                    if (!targetArtist.isEmpty() && !artistName.isEmpty()) {
                        if (artistName == targetArtist || artistName.contains(targetArtist) || targetArtist.contains(artistName)) {
                            score += 30.0;
                        }
                    }

                    if (targetSec > 0.0 && durSec > 0.0) {
                        const double diff = std::abs(durSec - targetSec);
                        if (diff > 20.0) continue;
                        score += std::max(0.0, 40.0 - diff * 3.0);
                    }

                    if (score > bestScore) {
                        bestScore = score;
                        bestId = sid;
                    }
                }

                if (bestId > 0) {
                    fetchNetEaseLyricById(bestId, query, std::move(cb));
                    return;
                }
            }
        }

        // Fall back to LRCLIB
        fetchLrcLibExact(query, std::move(cb));
    });
}

void LrcLibClient::fetchNetEaseLyricById(qint64 songId,
                                         const LyricQuery& query,
                                         std::function<void(const RemoteLyricResult&)> callback) {
    QUrl url(QStringLiteral("https://music.163.com/api/song/lyric"));
    QUrlQuery uq;
    uq.addQueryItem(QStringLiteral("id"), QString::number(songId));
    uq.addQueryItem(QStringLiteral("lv"), QStringLiteral("1"));
    uq.addQueryItem(QStringLiteral("kv"), QStringLiteral("1"));
    uq.addQueryItem(QStringLiteral("tv"), QStringLiteral("1"));
    uq.addQueryItem(QStringLiteral("rv"), QStringLiteral("1"));
    uq.addQueryItem(QStringLiteral("yv"), QStringLiteral("1"));
    url.setQuery(uq);

    QNetworkReply* reply = m_nam.get(makeNetEaseRequest(url, kTimeoutMs));
    connect(reply, &QNetworkReply::finished, this, [this, reply, query, cb = std::move(callback)]() mutable {
        const auto netErr = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();

        if (netErr == QNetworkReply::NoError && !body.isEmpty()) {
            const QJsonObject root = QJsonDocument::fromJson(body).object();
            const QString yrc = root.value(QStringLiteral("yrc")).toObject().value(QStringLiteral("lyric")).toString().trimmed();
            const QString lrc = root.value(QStringLiteral("lrc")).toObject().value(QStringLiteral("lyric")).toString().trimmed();
            const QString tlyric = root.value(QStringLiteral("tlyric")).toObject().value(QStringLiteral("lyric")).toString().trimmed();
            const QString romalrc = root.value(QStringLiteral("romalrc")).toObject().value(QStringLiteral("lyric")).toString().trimmed();

            static const QRegularExpression yrcWordRe(QStringLiteral(R"(\[\d+\s*,\s*\d+\]\s*\(\d+\s*,\s*\d+\s*,\s*\d+\))"));
            if (!yrc.isEmpty() && yrcWordRe.match(yrc).hasMatch()) {
                QString bundled = yrc;
                if (!tlyric.isEmpty()) {
                    bundled += QStringLiteral("\n---TLYRIC---\n") + tlyric;
                }
                if (!romalrc.isEmpty()) {
                    bundled += QStringLiteral("\n---ROMALRC---\n") + romalrc;
                }
                RemoteLyricResult res;
                res.success = true;
                res.isYrc = true;
                res.providerName = QStringLiteral("netease");
                res.syncedLyrics = bundled;
                if (cb) cb(res);
                return;
            }

            if (!lrc.isEmpty() && lrc.contains(QLatin1Char('['))) {
                // Combine original LRC + optional romaji/translation LRC so LyricParser merges by timestamp!
                QString merged = lrc;
                if (!romalrc.isEmpty()) merged += QLatin1Char('\n') + romalrc;
                if (!tlyric.isEmpty()) merged += QLatin1Char('\n') + tlyric;
                RemoteLyricResult res;
                res.success = true;
                res.isYrc = false;
                res.providerName = QStringLiteral("netease");
                res.syncedLyrics = merged;
                if (cb) cb(res);
                return;
            }
        }

        // Fall back to LRCLIB if NetEase had no usable lyrics
        fetchLrcLibExact(query, std::move(cb));
    });
}

void LrcLibClient::fetchLrcLibExact(const LyricQuery& query,
                                    std::function<void(const RemoteLyricResult&)> callback) {
    QUrl url(QStringLiteral("https://lrclib.net/api/get"));
    QUrlQuery uq;
    uq.addQueryItem(QStringLiteral("track_name"), query.title.trimmed());
    if (!query.artist.trimmed().isEmpty()) {
        uq.addQueryItem(QStringLiteral("artist_name"), query.artist.trimmed());
    }
    if (!query.album.trimmed().isEmpty()) {
        uq.addQueryItem(QStringLiteral("album_name"), query.album.trimmed());
    }
    if (query.durationMs > 0) {
        uq.addQueryItem(QStringLiteral("duration"), QString::number(std::llround(query.durationMs / 1000.0)));
    }
    url.setQuery(uq);

    QNetworkReply* reply = m_nam.get(makeLrcLibRequest(url, kTimeoutMs));
    connect(reply, &QNetworkReply::finished, this, [this, reply, query, cb = std::move(callback)]() mutable {
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();

        if (netErr == QNetworkReply::NoError && httpStatus == 200) {
            const auto doc = QJsonDocument::fromJson(body);
            if (doc.isObject()) {
                const RemoteLyricResult parsed = parseJsonEntry(doc.object());
                if (parsed.success) {
                    if (cb) cb(parsed);
                    return;
                }
            }
        }

        if (httpStatus == 404 || netErr == QNetworkReply::NoError) {
            fetchSearchFallback(query, std::move(cb));
            return;
        }

        RemoteLyricResult fail;
        fail.errorString = reply->errorString();
        if (cb) cb(fail);
    });
}

void LrcLibClient::fetchSearchFallback(const LyricQuery& query,
                                       std::function<void(const RemoteLyricResult&)> callback) {
    QUrl url(QStringLiteral("https://lrclib.net/api/search"));
    QUrlQuery uq;
    uq.addQueryItem(QStringLiteral("track_name"), query.title.trimmed());
    if (!query.artist.trimmed().isEmpty()) {
        uq.addQueryItem(QStringLiteral("artist_name"), query.artist.trimmed());
    }
    url.setQuery(uq);

    QNetworkReply* reply = m_nam.get(makeLrcLibRequest(url, kTimeoutMs));
    connect(reply, &QNetworkReply::finished, this, [reply, query, cb = std::move(callback)]() {
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();

        if (netErr != QNetworkReply::NoError || httpStatus != 200) {
            RemoteLyricResult res;
            res.notFound = (httpStatus == 404);
            res.errorString = reply->errorString();
            if (cb) cb(res);
            return;
        }

        const auto doc = QJsonDocument::fromJson(body);
        if (!doc.isArray() || doc.array().isEmpty()) {
            RemoteLyricResult res;
            res.notFound = true;
            if (cb) cb(res);
            return;
        }

        const double targetSec = query.durationMs > 0 ? (query.durationMs / 1000.0) : -1.0;
        RemoteLyricResult bestResult;
        double bestScore = -1e9;

        for (const auto& item : doc.array()) {
            if (!item.isObject()) continue;
            const QJsonObject obj = item.toObject();
            const RemoteLyricResult cand = parseJsonEntry(obj);
            if (!cand.success) continue;

            const double candDur = obj.value(QStringLiteral("duration")).toDouble(-1.0);
            double diffSec = 0.0;
            if (targetSec > 0.0 && candDur > 0.0) {
                diffSec = std::abs(candDur - targetSec);
                if (diffSec > 18.0) {
                    continue;
                }
            }

            double score = 0.0;
            if (!cand.syncedLyrics.isEmpty()) score += 100.0;
            else if (!cand.plainLyrics.isEmpty()) score += 20.0;
            else if (cand.instrumental) score += 10.0;

            if (targetSec > 0.0 && candDur > 0.0) {
                score -= diffSec * 4.0;
            }
            if (!query.album.isEmpty() &&
                obj.value(QStringLiteral("albumName")).toString().compare(query.album, Qt::CaseInsensitive) == 0) {
                score += 25.0;
            }

            if (score > bestScore) {
                bestScore = score;
                bestResult = cand;
            }
        }

        if (bestResult.success) {
            if (cb) cb(bestResult);
            return;
        }

        RemoteLyricResult miss;
        miss.notFound = true;
        if (cb) cb(miss);
    });
}

} // namespace lyrics
