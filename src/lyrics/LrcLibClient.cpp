#include "LrcLibClient.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QUrlQuery>

#include <cmath>

namespace lyrics {
namespace {

QNetworkRequest makeRequest(const QUrl& url, int timeoutMs) {
    QNetworkRequest req(url);
    req.setTransferTimeout(timeoutMs);
    req.setRawHeader("User-Agent", "AlbumPlayer/0.2.0 (https://github.com/album-player)");
    req.setRawHeader("Accept", "application/json");
    return req;
}

RemoteLyricResult parseJsonEntry(const QJsonObject& obj) {
    RemoteLyricResult res;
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

    QNetworkReply* reply = m_nam.get(makeRequest(url, kTimeoutMs));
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

        // Exact match missed (404) or lacked content -> try search fallback
        if (httpStatus == 404 || netErr == QNetworkReply::NoError) {
            fetchSearchFallback(query, std::move(cb));
            return;
        }

        // Transient network / timeout failure -> do not mark as permanent notFound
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

    QNetworkReply* reply = m_nam.get(makeRequest(url, kTimeoutMs));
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
                    continue; // Reject mismatched durations (e.g. live/radio edits)
                }
            }

            // Prefer synced lyrics strongly, then album match, then closest duration
            double score = 0.0;
            if (!cand.syncedLyrics.isEmpty()) score += 100.0;
            else if (!cand.plainLyrics.isEmpty()) score += 30.0;
            else if (cand.instrumental) score += 10.0;

            const QString candAlbum = obj.value(QStringLiteral("albumName")).toString();
            if (!query.album.isEmpty() && candAlbum.compare(query.album, Qt::CaseInsensitive) == 0) {
                score += 25.0;
            }
            score -= diffSec * 2.0;

            if (score > bestScore) {
                bestScore = score;
                bestResult = cand;
            }
        }

        if (bestResult.success) {
            if (cb) cb(bestResult);
        } else {
            RemoteLyricResult res;
            res.notFound = true;
            if (cb) cb(res);
        }
    });
}

} // namespace lyrics
