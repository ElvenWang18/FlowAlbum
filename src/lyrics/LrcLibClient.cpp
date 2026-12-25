#include "LrcLibClient.h"

#include "LyricParser.h"
#include "TextNormalizer.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>
#include <memory>

namespace lyrics {
namespace {

constexpr qint64 kAutoMaxDurationDiffMs = 12000;
constexpr double kAutoMinAcceptScore = 45.0;

QNetworkRequest makeLrcLibRequest(const QUrl& url, int timeoutMs) {
    QNetworkRequest req(url);
    req.setTransferTimeout(timeoutMs);
    req.setRawHeader("User-Agent", "FlowAlbum/1.0.0 (https://github.com/flowalbum)");
    req.setRawHeader("Accept", "application/json");
    return req;
}

QNetworkRequest makeNetEaseRequest(const QUrl& url, int timeoutMs) {
    QNetworkRequest req(url);
    req.setTransferTimeout(timeoutMs);
    req.setRawHeader("Referer", "https://music.163.com/");
    req.setRawHeader("Cookie", "appver=1.5.0.75771; os=pc");
    req.setRawHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    req.setRawHeader("Accept", "application/json");
    return req;
}

QNetworkRequest makeKugouRequest(const QUrl& url, int timeoutMs) {
    QNetworkRequest req(url);
    req.setTransferTimeout(timeoutMs);
    req.setRawHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    req.setRawHeader("Accept", "application/json");
    return req;
}

QNetworkRequest makeQQMusicRequest(const QUrl& url, int timeoutMs) {
    QNetworkRequest req(url);
    req.setTransferTimeout(timeoutMs);
    req.setRawHeader("Referer", "https://y.qq.com/");
    req.setRawHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    req.setRawHeader("Accept", "application/json");
    return req;
}

QByteArray stripJsonpWrapper(const QByteArray& raw) {
    QByteArray trimmed = raw.trimmed();
    if (trimmed.isEmpty() || trimmed.startsWith('{') || trimmed.startsWith('[')) {
        return trimmed;
    }
    const qsizetype openParen = trimmed.indexOf('(');
    const qsizetype closeParen = trimmed.lastIndexOf(')');
    if (openParen > 0 && closeParen > openParen) {
        return trimmed.mid(openParen + 1, closeParen - openParen - 1).trimmed();
    }
    return trimmed;
}

QString unescapeHtmlEntities(QString s) {
    if (!s.contains(QLatin1Char('&'))) {
        return s;
    }
    s.replace(QStringLiteral("&apos;"), QStringLiteral("'"));
    s.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    s.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    s.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    s.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    s.replace(QStringLiteral("&#10;"), QStringLiteral("\n"));
    s.replace(QStringLiteral("&#13;"), QStringLiteral("\r"));
    s.replace(QStringLiteral("&#32;"), QStringLiteral(" "));
    s.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    s.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return s;
}

QString maybeDecodeBase64Lyric(const QString& raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty()) {
        return {};
    }
    if (trimmed.contains(QLatin1Char('['))) {
        return unescapeHtmlEntities(trimmed);
    }
    const QByteArray decoded = QByteArray::fromBase64(trimmed.toLatin1());
    const QString asUtf8 = QString::fromUtf8(decoded);
    if (asUtf8.contains(QLatin1Char('['))) {
        return unescapeHtmlEntities(asUtf8);
    }
    return unescapeHtmlEntities(trimmed);
}

QString buildSearchTerm(const LyricQuery& query, bool kugouDashStyle = false) {
    const QString cleanTitle = TextNormalizer::cleanQueryTitle(query.title);
    const QString cleanArtist = TextNormalizer::cleanQueryArtist(query.artist);
    if (cleanArtist.isEmpty()) {
        return cleanTitle;
    }
    if (kugouDashStyle) {
        return cleanArtist + QStringLiteral(" - ") + cleanTitle;
    }
    return cleanArtist + QLatin1Char(' ') + cleanTitle;
}

struct MatchContext {
    QString normCleanTitle;
    QString normRawTitle;
    QStringList normTargetArtists;
    QString normAlbum;
    QString targetVersionTag;
    qint64 targetDurationMs = 0;
    bool isCustomSearch = false;
    QString normCustomQuery;
};

MatchContext makeMatchContext(const LyricQuery& query,
                              const QString& customSearchText,
                              bool isCustomSearch) {
    MatchContext ctx;
    ctx.normCleanTitle = TextNormalizer::normalizeForCompare(TextNormalizer::cleanQueryTitle(query.title));
    ctx.normRawTitle = TextNormalizer::normalizeForCompare(query.title);
    const QStringList rawArtists = TextNormalizer::splitArtists(query.artist);
    for (const QString& a : rawArtists) {
        const QString na = TextNormalizer::normalizeForCompare(a);
        if (!na.isEmpty()) {
            ctx.normTargetArtists.push_back(na);
        }
    }
    ctx.normAlbum = TextNormalizer::normalizeForCompare(query.album);
    ctx.targetVersionTag = TextNormalizer::detectVersionTag(query.title);
    ctx.targetDurationMs = query.durationMs;
    ctx.isCustomSearch = isCustomSearch;
    if (isCustomSearch) {
        ctx.normCustomQuery = TextNormalizer::normalizeForCompare(customSearchText);
    }
    return ctx;
}

bool containsSafe(const QString& haystack, const QString& needle) {
    if (haystack.isEmpty() || needle.isEmpty()) return false;
    if (haystack == needle) return true;
    const qsizetype minLen = std::min(haystack.size(), needle.size());
    if (minLen < 2) return false;
    return haystack.contains(needle) || needle.contains(haystack);
}

// Unified version-aware, multi-artist, album-boosted, duration-strict scorer across all 4 providers.
// Returns < -1e8 when rejected in automatic mode.
double scoreCandidate(const MatchContext& ctx,
                      const QString& candTitle,
                      const QStringList& candArtistsRaw,
                      const QString& candAlbum,
                      qint64 candDurationMs,
                      qint64* outDurationDiffMs = nullptr) {
    const QString normCandClean = TextNormalizer::normalizeForCompare(TextNormalizer::cleanQueryTitle(candTitle));
    const QString normCandRaw = TextNormalizer::normalizeForCompare(candTitle);
    const QString candVer = TextNormalizer::detectVersionTag(candTitle);

    qint64 diffMs = 0;
    if (ctx.targetDurationMs > 0 && candDurationMs > 0) {
        diffMs = std::abs(candDurationMs - ctx.targetDurationMs);
    }
    if (outDurationDiffMs) {
        *outDurationDiffMs = diffMs;
    }

    // 1. Strict duration filter in automatic mode (<= 12s)
    if (!ctx.isCustomSearch && ctx.targetDurationMs > 0 && candDurationMs > 0 && diffMs > kAutoMaxDurationDiffMs) {
        return -1e9;
    }

    double score = 0.0;

    // 2. Title matching (Traditional->Simplified + NFKC + punctuation-stripped)
    bool titleMatched = false;
    if (!ctx.normCleanTitle.isEmpty()) {
        if (normCandClean == ctx.normCleanTitle || normCandRaw == ctx.normRawTitle || normCandRaw == ctx.normCleanTitle) {
            score += 60.0;
            titleMatched = true;
        } else if (containsSafe(normCandClean, ctx.normCleanTitle) || containsSafe(normCandRaw, ctx.normRawTitle)) {
            score += 36.0;
            titleMatched = true;
        }
    }

    if (ctx.isCustomSearch && !titleMatched && !ctx.normCustomQuery.isEmpty()) {
        if (containsSafe(normCandRaw, ctx.normCustomQuery) || containsSafe(ctx.normCustomQuery, normCandClean)) {
            score += 35.0;
            titleMatched = true;
        }
    }

    if (!ctx.isCustomSearch && !titleMatched) {
        return -1e9;
    }

    // 3. Version tag verification (prevent studio tracks from matching Live/DJ/Remix/伴奏/Cover)
    if (ctx.targetVersionTag.isEmpty() && !candVer.isEmpty()) {
        if (!ctx.isCustomSearch) {
            return -1e9;
        }
        score -= 45.0;
    } else if (!ctx.targetVersionTag.isEmpty()) {
        if (candVer == ctx.targetVersionTag) {
            score += 30.0;
        } else if (!candVer.isEmpty()) {
            if (!ctx.isCustomSearch) {
                return -1e9;
            }
            score -= 50.0;
        } else {
            score -= 20.0;
        }
    }

    // 4. Multi-artist matching (ALL artists checked!)
    QStringList normCandArtists;
    for (const QString& a : candArtistsRaw) {
        for (const QString& part : TextNormalizer::splitArtists(a)) {
            const QString np = TextNormalizer::normalizeForCompare(part);
            if (!np.isEmpty()) {
                normCandArtists.push_back(np);
            }
        }
    }

    bool artistMatched = false;
    if (!ctx.normTargetArtists.isEmpty() && !normCandArtists.isEmpty()) {
        bool exactArtist = false;
        bool partialArtist = false;
        for (const QString& ta : ctx.normTargetArtists) {
            for (const QString& ca : normCandArtists) {
                if (ta == ca) {
                    exactArtist = true;
                    break;
                }
                if (containsSafe(ta, ca)) {
                    partialArtist = true;
                }
            }
            if (exactArtist) break;
        }
        if (exactArtist) {
            score += 35.0;
            artistMatched = true;
        } else if (partialArtist) {
            score += 22.0;
            artistMatched = true;
        }
    }

    // 5. Album match bonus (+25)
    bool albumMatched = false;
    const QString normCandAlbum = TextNormalizer::normalizeForCompare(candAlbum);
    if (!ctx.normAlbum.isEmpty() && !normCandAlbum.isEmpty()) {
        if (normCandAlbum == ctx.normAlbum || containsSafe(normCandAlbum, ctx.normAlbum)) {
            score += 25.0;
            albumMatched = true;
        }
    }

    // In automatic mode, if BOTH target and candidate have artist info and ZERO artists matched
    // AND album didn't match, reject to avoid same-title songs by completely different artists.
    if (!ctx.isCustomSearch && !ctx.normTargetArtists.isEmpty() && !normCandArtists.isEmpty() &&
        !artistMatched && !albumMatched) {
        return -1e9;
    }

    // 6. Duration proximity bonus
    if (ctx.targetDurationMs > 0 && candDurationMs > 0) {
        const double diffSec = static_cast<double>(diffMs) / 1000.0;
        if (diffMs <= kAutoMaxDurationDiffMs) {
            score += std::max(0.0, 36.0 - diffSec * 3.0);
        } else {
            score -= std::min(40.0, (diffSec - 12.0) * 1.5);
        }
    }

    return score;
}

RemoteLyricResult parseLrcLibEntry(const QJsonObject& obj) {
    RemoteLyricResult res;
    res.providerName = QStringLiteral("lrclib");
    res.instrumental = obj.value(QStringLiteral("instrumental")).toBool(false);
    res.syncedLyrics = obj.value(QStringLiteral("syncedLyrics")).toString().trimmed();
    res.plainLyrics = obj.value(QStringLiteral("plainLyrics")).toString().trimmed();
    res.success = res.instrumental || !res.syncedLyrics.isEmpty() || !res.plainLyrics.isEmpty();
    return res;
}

bool isTrueWordByWordResult(const RemoteLyricResult& res) {
    return res.isYrc || res.isKrc || res.isQrc;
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

    struct RaceState {
        int pendingPrimary = 3;
        bool finalized = false;
        bool hadTransientError = false;
        QVector<ProviderFetchOutcome> outcomes;
        std::function<void(const RemoteLyricResult&)> cb;
    };

    auto state = std::make_shared<RaceState>();
    state->cb = std::move(callback);

    auto onPrimaryFinished = [this, state, query](ProviderFetchOutcome outcome) {
        if (state->finalized) {
            return;
        }
        if (outcome.transientError) {
            state->hadTransientError = true;
        }
        if (outcome.result.success) {
            state->outcomes.push_back(std::move(outcome));
        }

        state->pendingPrimary--;
        if (state->pendingPrimary > 0) {
            return;
        }

        // All 3 primary providers (NetEase, Kugou, QQ Music) have responded.
        // Tier A: Highest-scoring true word-by-word (YRC / KRC / QRC)
        const ProviderFetchOutcome* bestWbw = nullptr;
        double bestWbwRank = -1e9;
        // Tier B: Highest-scoring synced LRC
        const ProviderFetchOutcome* bestSynced = nullptr;
        double bestSyncedRank = -1e9;
        // Tier C: Plain or instrumental
        const ProviderFetchOutcome* bestFallback = nullptr;
        double bestFallbackRank = -1e9;

        for (const auto& o : state->outcomes) {
            if (!o.result.syncedLyrics.isEmpty()) {
                const bool hasTrans = o.result.syncedLyrics.contains(QStringLiteral("---TLYRIC---")) ||
                                      o.result.syncedLyrics.contains(QStringLiteral("[language:"));
                const double rank = o.matchScore + (hasTrans ? 6.0 : 0.0);
                if (isTrueWordByWordResult(o.result)) {
                    if (rank > bestWbwRank) {
                        bestWbwRank = rank;
                        bestWbw = &o;
                    }
                } else {
                    if (rank > bestSyncedRank) {
                        bestSyncedRank = rank;
                        bestSynced = &o;
                    }
                }
            } else if (!o.result.plainLyrics.isEmpty() || o.result.instrumental) {
                if (o.matchScore > bestFallbackRank) {
                    bestFallbackRank = o.matchScore;
                    bestFallback = &o;
                }
            }
        }

        if (bestWbw) {
            state->finalized = true;
            if (state->cb) state->cb(bestWbw->result);
            return;
        }
        if (bestSynced) {
            state->finalized = true;
            if (state->cb) state->cb(bestSynced->result);
            return;
        }

        // Fallback to Provider 4: LRCLIB
        RemoteLyricResult primaryFallbackRes = bestFallback ? bestFallback->result : RemoteLyricResult{};
        fetchLrcLibFallback(query, [state, primaryFallbackRes](const RemoteLyricResult& lrcRes, bool lrcTransient) {
            if (state->finalized) {
                return;
            }
            state->finalized = true;

            if (lrcRes.success && !lrcRes.syncedLyrics.isEmpty()) {
                if (state->cb) state->cb(lrcRes);
                return;
            }
            if (primaryFallbackRes.success) {
                if (state->cb) state->cb(primaryFallbackRes);
                return;
            }
            if (lrcRes.success) {
                if (state->cb) state->cb(lrcRes);
                return;
            }

            RemoteLyricResult miss;
            const bool anyTransient = state->hadTransientError || lrcTransient;
            miss.notFound = !anyTransient;
            if (anyTransient) {
                miss.errorString = !lrcRes.errorString.isEmpty()
                                       ? lrcRes.errorString
                                       : QStringLiteral("部分歌词源网络异常或限流");
            }
            if (state->cb) state->cb(miss);
        });
    };

    const QString generalTerm = buildSearchTerm(query, false);
    const QString kugouTerm = buildSearchTerm(query, true);

    // 1. Race NetEase Cloud Music
    searchNetEase(query, generalTerm, false, [this, onPrimaryFinished](QVector<LyricCandidate> cands, bool err) {
        if (cands.isEmpty()) {
            onPrimaryFinished({RemoteLyricResult{}, -1e9, err});
            return;
        }
        const LyricCandidate best = cands.first();
        fetchNetEaseLyricById(best.id, [onPrimaryFinished, score = best.score, searchErr = err](
                                           const RemoteLyricResult& res, bool fetchErr) {
            onPrimaryFinished({res, score, searchErr || fetchErr});
        });
    });

    // 2. Race Kugou Music (KRC true word-by-word)
    searchKugou(query, kugouTerm, false, [this, onPrimaryFinished](QVector<LyricCandidate> cands, bool err) {
        if (cands.isEmpty()) {
            onPrimaryFinished({RemoteLyricResult{}, -1e9, err});
            return;
        }
        const LyricCandidate best = cands.first();
        fetchKugouLyric(best.id, best.accessKey, [onPrimaryFinished, score = best.score, searchErr = err](
                                                     const RemoteLyricResult& res, bool fetchErr) {
            onPrimaryFinished({res, score, searchErr || fetchErr});
        });
    });

    // 3. Race QQ Music
    searchQQMusic(query, generalTerm, false, [this, onPrimaryFinished](QVector<LyricCandidate> cands, bool err) {
        if (cands.isEmpty()) {
            onPrimaryFinished({RemoteLyricResult{}, -1e9, err});
            return;
        }
        const LyricCandidate best = cands.first();
        fetchQQMusicLyric(best.id, [onPrimaryFinished, score = best.score, searchErr = err](
                                       const RemoteLyricResult& res, bool fetchErr) {
            onPrimaryFinished({res, score, searchErr || fetchErr});
        });
    });
}

void LrcLibClient::searchCandidatesAsync(
    const LyricQuery& query,
    const QString& customSearchText,
    std::function<void(const QVector<LyricCandidate>&, const QString& status)> callback) {

    const QString trimmedCustom = customSearchText.trimmed();
    const bool isCustom = !trimmedCustom.isEmpty();
    const QString generalTerm = isCustom ? TextNormalizer::toSimplified(trimmedCustom) : buildSearchTerm(query, false);
    const QString kugouTerm = isCustom ? TextNormalizer::toSimplified(trimmedCustom) : buildSearchTerm(query, true);

    if (generalTerm.isEmpty()) {
        if (callback) callback({}, QStringLiteral("请输入歌名或歌手关键词"));
        return;
    }

    struct SearchState {
        int pending = 4;
        int succeededProviders = 0;
        QVector<LyricCandidate> all;
        std::function<void(const QVector<LyricCandidate>&, const QString&)> cb;
    };

    auto state = std::make_shared<SearchState>();
    state->cb = std::move(callback);

    auto collect = [state](QVector<LyricCandidate> items, bool transientErr) {
        if (!transientErr) {
            state->succeededProviders++;
        }
        for (auto& item : items) {
            state->all.push_back(std::move(item));
        }
        state->pending--;
        if (state->pending > 0) {
            return;
        }

        // Deduplicate by (provider, id)
        QSet<QString> seen;
        QVector<LyricCandidate> deduped;
        deduped.reserve(state->all.size());
        for (auto& c : state->all) {
            const QString key = c.provider + QLatin1Char(':') + c.id;
            if (!seen.contains(key)) {
                seen.insert(key);
                deduped.push_back(std::move(c));
            }
        }

        std::stable_sort(deduped.begin(), deduped.end(), [](const LyricCandidate& a, const LyricCandidate& b) {
            const double rankA = a.score + (a.isWordByWord ? 12.0 : 0.0);
            const double rankB = b.score + (b.isWordByWord ? 12.0 : 0.0);
            if (std::abs(rankA - rankB) > 0.01) {
                return rankA > rankB;
            }
            return a.durationDiffMs < b.durationDiffMs;
        });

        QString status;
        if (!deduped.isEmpty()) {
            status = QStringLiteral("找到 %1 条候选歌词").arg(deduped.size());
        } else if (state->succeededProviders == 0) {
            status = QStringLiteral("网络异常或歌词服务暂时不可用");
        } else {
            status = QStringLiteral("未找到匹配的歌词候选，可尝试调整关键词");
        }

        if (state->cb) {
            state->cb(deduped, status);
        }
    };

    searchNetEase(query, generalTerm, isCustom, collect);
    searchKugou(query, kugouTerm, isCustom, collect);
    searchQQMusic(query, generalTerm, isCustom, collect);
    searchLrcLib(query, isCustom ? trimmedCustom : QString(), isCustom, collect);
}

void LrcLibClient::fetchCandidateAsync(
    const LyricCandidate& candidate,
    std::function<void(const RemoteLyricResult&)> callback) {

    if (!candidate.cachedSyncedText.isEmpty()) {
        RemoteLyricResult res;
        res.success = true;
        res.providerName = candidate.provider;
        if (candidate.cachedSyncedText.contains(QLatin1Char('['))) {
            res.syncedLyrics = candidate.cachedSyncedText;
        } else {
            res.plainLyrics = candidate.cachedSyncedText;
        }
        res.isYrc = candidate.isYrc;
        res.isQrc = candidate.isQrc;
        res.isKrc = candidate.isKrc;
        if (callback) callback(res);
        return;
    }

    auto wrap = [cb = std::move(callback)](const RemoteLyricResult& res, bool) {
        if (cb) cb(res);
    };

    if (candidate.provider == QStringLiteral("netease")) {
        fetchNetEaseLyricById(candidate.id, std::move(wrap));
    } else if (candidate.provider == QStringLiteral("kugou")) {
        fetchKugouLyric(candidate.id, candidate.accessKey, std::move(wrap));
    } else if (candidate.provider == QStringLiteral("qqmusic")) {
        fetchQQMusicLyric(candidate.id, std::move(wrap));
    } else {
        RemoteLyricResult res;
        res.notFound = true;
        res.errorString = QStringLiteral("未知候选歌词来源");
        wrap(res, false);
    }
}

void LrcLibClient::searchNetEase(
    const LyricQuery& query,
    const QString& searchTerm,
    bool isCustomSearch,
    std::function<void(QVector<LyricCandidate>, bool transientError)> callback) {

    if (searchTerm.trimmed().isEmpty()) {
        if (callback) callback({}, false);
        return;
    }

    QUrl url(QStringLiteral("https://music.163.com/api/search/get"));
    QUrlQuery uq;
    uq.addQueryItem(QStringLiteral("s"), searchTerm);
    uq.addQueryItem(QStringLiteral("type"), QStringLiteral("1"));
    uq.addQueryItem(QStringLiteral("limit"), QStringLiteral("8"));
    url.setQuery(uq);

    const MatchContext ctx = makeMatchContext(query, searchTerm, isCustomSearch);

    QNetworkReply* reply = m_nam.get(makeNetEaseRequest(url, kTimeoutMs));
    connect(reply, &QNetworkReply::finished, this, [reply, ctx, isCustomSearch, cb = std::move(callback)]() {
        const auto netErr = reply->error();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        reply->deleteLater();

        if (netErr != QNetworkReply::NoError || httpStatus != 200 || body.isEmpty()) {
            if (cb) cb({}, true);
            return;
        }

        const QJsonObject root = QJsonDocument::fromJson(body).object();
        const int apiCode = root.value(QStringLiteral("code")).toInt(-1);
        if (apiCode != 200) {
            // E.g. -460 rate-limit / anti-bot: treat strictly as transient error, NEVER notFound
            if (cb) cb({}, true);
            return;
        }

        const QJsonArray songs = root.value(QStringLiteral("result")).toObject()
                                     .value(QStringLiteral("songs")).toArray();

        QVector<LyricCandidate> out;
        for (const auto& sv : songs) {
            const QJsonObject so = sv.toObject();
            const qint64 sid = static_cast<qint64>(so.value(QStringLiteral("id")).toDouble(0));
            if (sid <= 0) continue;

            const QString name = so.value(QStringLiteral("name")).toString().trimmed();
            const QString albumName = so.value(QStringLiteral("album")).toObject()
                                          .value(QStringLiteral("name")).toString().trimmed();
            const qint64 durMs = static_cast<qint64>(so.value(QStringLiteral("duration")).toDouble(0.0));

            QStringList artistNames;
            const QJsonArray arts = so.value(QStringLiteral("artists")).toArray();
            for (const auto& av : arts) {
                const QString an = av.toObject().value(QStringLiteral("name")).toString().trimmed();
                if (!an.isEmpty()) artistNames.push_back(an);
            }

            qint64 diffMs = 0;
            const double sc = scoreCandidate(ctx, name, artistNames, albumName, durMs, &diffMs);
            if (!isCustomSearch && sc < kAutoMinAcceptScore) {
                continue;
            }
            if (sc < -1e8) {
                continue;
            }

            LyricCandidate cand;
            cand.id = QString::number(sid);
            cand.provider = QStringLiteral("netease");
            cand.title = name;
            cand.artist = artistNames.join(QStringLiteral(" / "));
            cand.album = albumName;
            cand.durationMs = durMs;
            cand.durationDiffMs = diffMs;
            cand.isWordByWord = true; // NetEase supports YRC word-by-word
            cand.isYrc = true;
            cand.score = sc;
            out.push_back(std::move(cand));
        }

        std::stable_sort(out.begin(), out.end(), [](const LyricCandidate& a, const LyricCandidate& b) {
            return a.score > b.score;
        });
        if (cb) cb(out, false);
    });
}

void LrcLibClient::fetchNetEaseLyricById(
    const QString& songId,
    std::function<void(const RemoteLyricResult&, bool transientError)> callback) {

    QUrl url(QStringLiteral("https://music.163.com/api/song/lyric"));
    QUrlQuery uq;
    uq.addQueryItem(QStringLiteral("id"), songId);
    uq.addQueryItem(QStringLiteral("lv"), QStringLiteral("1"));
    uq.addQueryItem(QStringLiteral("kv"), QStringLiteral("1"));
    uq.addQueryItem(QStringLiteral("tv"), QStringLiteral("1"));
    uq.addQueryItem(QStringLiteral("rv"), QStringLiteral("1"));
    uq.addQueryItem(QStringLiteral("yv"), QStringLiteral("1"));
    url.setQuery(uq);

    QNetworkReply* reply = m_nam.get(makeNetEaseRequest(url, kTimeoutMs));
    connect(reply, &QNetworkReply::finished, this, [reply, cb = std::move(callback)]() {
        const auto netErr = reply->error();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        reply->deleteLater();

        if (netErr != QNetworkReply::NoError || httpStatus != 200 || body.isEmpty()) {
            RemoteLyricResult res;
            res.errorString = reply->errorString();
            if (cb) cb(res, true);
            return;
        }

        const QJsonObject root = QJsonDocument::fromJson(body).object();
        const int apiCode = root.value(QStringLiteral("code")).toInt(200);
        if (apiCode != 200) {
            RemoteLyricResult res;
            res.errorString = QStringLiteral("NetEase API code %1").arg(apiCode);
            if (cb) cb(res, true);
            return;
        }

        const QString yrc = root.value(QStringLiteral("yrc")).toObject().value(QStringLiteral("lyric")).toString().trimmed();
        const QString lrc = root.value(QStringLiteral("lrc")).toObject().value(QStringLiteral("lyric")).toString().trimmed();
        const QString tlyric = root.value(QStringLiteral("tlyric")).toObject().value(QStringLiteral("lyric")).toString().trimmed();
        const QString romalrc = root.value(QStringLiteral("romalrc")).toObject().value(QStringLiteral("lyric")).toString().trimmed();

        auto appendSegments = [&](QString base) {
            if (!tlyric.isEmpty()) {
                base += QStringLiteral("\n---TLYRIC---\n") + tlyric;
            }
            if (!romalrc.isEmpty()) {
                base += QStringLiteral("\n---ROMALRC---\n") + romalrc;
            }
            return base;
        };

        static const QRegularExpression yrcWordRe(QStringLiteral(R"(\[\d+\s*,\s*\d+\]\s*\(\d+\s*,\s*\d+\s*,\s*\d+\))"));
        if (!yrc.isEmpty() && yrcWordRe.match(yrc).hasMatch()) {
            RemoteLyricResult res;
            res.success = true;
            res.isYrc = true;
            res.providerName = QStringLiteral("netease");
            res.syncedLyrics = appendSegments(yrc);
            if (cb) cb(res, false);
            return;
        }

        if (!lrc.isEmpty() && lrc.contains(QLatin1Char('['))) {
            if (lrc.contains(QStringLiteral("纯音乐，请欣赏")) && lrc.count(QLatin1Char('\n')) <= 2) {
                RemoteLyricResult res;
                res.success = true;
                res.instrumental = true;
                res.providerName = QStringLiteral("netease");
                if (cb) cb(res, false);
                return;
            }
            RemoteLyricResult res;
            res.success = true;
            res.isYrc = false;
            res.providerName = QStringLiteral("netease");
            res.syncedLyrics = appendSegments(lrc);
            if (cb) cb(res, false);
            return;
        }

        if (root.value(QStringLiteral("nolyric")).toBool(false)) {
            RemoteLyricResult res;
            res.success = true;
            res.instrumental = true;
            res.providerName = QStringLiteral("netease");
            if (cb) cb(res, false);
            return;
        }

        RemoteLyricResult miss;
        miss.notFound = true;
        if (cb) cb(miss, false);
    });
}

void LrcLibClient::searchKugou(
    const LyricQuery& query,
    const QString& searchTerm,
    bool isCustomSearch,
    std::function<void(QVector<LyricCandidate>, bool transientError)> callback) {

    if (searchTerm.trimmed().isEmpty()) {
        if (callback) callback({}, false);
        return;
    }

    QUrl url(QStringLiteral("https://lyrics.kugou.com/search"));
    QUrlQuery uq;
    uq.addQueryItem(QStringLiteral("ver"), QStringLiteral("1"));
    uq.addQueryItem(QStringLiteral("man"), QStringLiteral("yes"));
    uq.addQueryItem(QStringLiteral("client"), QStringLiteral("pc"));
    uq.addQueryItem(QStringLiteral("keyword"), searchTerm);
    if (!isCustomSearch && query.durationMs > 0) {
        uq.addQueryItem(QStringLiteral("duration"), QString::number(query.durationMs));
    }
    url.setQuery(uq);

    const MatchContext ctx = makeMatchContext(query, searchTerm, isCustomSearch);

    QNetworkReply* reply = m_nam.get(makeKugouRequest(url, kTimeoutMs));
    connect(reply, &QNetworkReply::finished, this, [reply, ctx, isCustomSearch, cb = std::move(callback)]() {
        const auto netErr = reply->error();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        reply->deleteLater();

        if (netErr != QNetworkReply::NoError || httpStatus != 200 || body.isEmpty()) {
            if (cb) cb({}, true);
            return;
        }

        const QJsonObject root = QJsonDocument::fromJson(body).object();
        if (root.value(QStringLiteral("status")).toInt(0) != 200) {
            if (cb) cb({}, true);
            return;
        }

        const QJsonArray cands = root.value(QStringLiteral("candidates")).toArray();
        QVector<LyricCandidate> out;
        int limit = 8;

        for (const auto& cv : cands) {
            if (limit-- <= 0) break;
            const QJsonObject co = cv.toObject();
            const QString id = co.value(QStringLiteral("id")).toString().trimmed();
            const QString accessKey = co.value(QStringLiteral("accesskey")).toString().trimmed();
            if (id.isEmpty() || accessKey.isEmpty()) continue;

            QString song = co.value(QStringLiteral("song")).toString().trimmed();
            QString singer = co.value(QStringLiteral("singer")).toString().trimmed();
            const qint64 durMs = static_cast<qint64>(co.value(QStringLiteral("duration")).toDouble(0.0));
            const int kgScore = co.value(QStringLiteral("score")).toInt(0);

            // Handle Kugou titles occasionally formatted as "Artist - Title" when singer is empty
            if (singer.isEmpty() && song.contains(QStringLiteral(" - "))) {
                const qsizetype dash = song.indexOf(QStringLiteral(" - "));
                singer = song.left(dash).trimmed();
                song = song.mid(dash + 3).trimmed();
            }

            const QStringList artistList = singer.isEmpty() ? QStringList{} : QStringList{singer};
            qint64 diffMs = 0;
            double sc = scoreCandidate(ctx, song, artistList, {}, durMs, &diffMs);
            if (!isCustomSearch && sc < kAutoMinAcceptScore) {
                continue;
            }
            if (sc < -1e8) {
                continue;
            }
            // Small confidence nudge from Kugou's internal lyric quality score (0..60 -> 0..6)
            sc += std::clamp(kgScore, 0, 60) * 0.1;

            LyricCandidate cand;
            cand.id = id;
            cand.accessKey = accessKey;
            cand.provider = QStringLiteral("kugou");
            cand.title = song;
            cand.artist = singer;
            cand.durationMs = durMs;
            cand.durationDiffMs = diffMs;
            cand.isWordByWord = true;
            cand.isKrc = true;
            cand.score = sc;
            out.push_back(std::move(cand));
        }

        std::stable_sort(out.begin(), out.end(), [](const LyricCandidate& a, const LyricCandidate& b) {
            return a.score > b.score;
        });
        if (cb) cb(out, false);
    });
}

void LrcLibClient::fetchKugouLyric(
    const QString& id,
    const QString& accessKey,
    std::function<void(const RemoteLyricResult&, bool transientError)> callback) {

    QUrl url(QStringLiteral("https://lyrics.kugou.com/download"));
    QUrlQuery uq;
    uq.addQueryItem(QStringLiteral("ver"), QStringLiteral("1"));
    uq.addQueryItem(QStringLiteral("client"), QStringLiteral("pc"));
    uq.addQueryItem(QStringLiteral("id"), id);
    uq.addQueryItem(QStringLiteral("accesskey"), accessKey);
    uq.addQueryItem(QStringLiteral("fmt"), QStringLiteral("krc"));
    uq.addQueryItem(QStringLiteral("charset"), QStringLiteral("utf8"));
    url.setQuery(uq);

    QNetworkReply* reply = m_nam.get(makeKugouRequest(url, kTimeoutMs));
    connect(reply, &QNetworkReply::finished, this, [reply, cb = std::move(callback)]() {
        const auto netErr = reply->error();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        reply->deleteLater();

        if (netErr != QNetworkReply::NoError || httpStatus != 200 || body.isEmpty()) {
            RemoteLyricResult res;
            res.errorString = reply->errorString();
            if (cb) cb(res, true);
            return;
        }

        const QJsonObject root = QJsonDocument::fromJson(body).object();
        const QString contentB64 = root.value(QStringLiteral("content")).toString().trimmed();
        if (contentB64.isEmpty()) {
            RemoteLyricResult miss;
            miss.notFound = true;
            if (cb) cb(miss, false);
            return;
        }

        const QByteArray rawBytes = QByteArray::fromBase64(contentB64.toLatin1());
        if (rawBytes.size() > 4 && rawBytes.startsWith("krc1")) {
            const QString decodedKrc = LyricParser::decodeKrcBinary(rawBytes);
            static const QRegularExpression krcWordRe(QStringLiteral(R"(\[\d+\s*,\s*\d+\]\s*<\d+\s*,\s*\d+\s*,\s*\d+>)"));
            if (!decodedKrc.isEmpty() && krcWordRe.match(decodedKrc).hasMatch()) {
                RemoteLyricResult res;
                res.success = true;
                res.isKrc = true;
                res.providerName = QStringLiteral("kugou");
                res.syncedLyrics = decodedKrc;
                if (cb) cb(res, false);
                return;
            }
        }

        // Graceful fallback if Kugou returned plain LRC inside base64
        const QString decodedText = LyricParser::decodeBytesToString(rawBytes).trimmed();
        if (!decodedText.isEmpty() && decodedText.contains(QLatin1Char('['))) {
            RemoteLyricResult res;
            res.success = true;
            res.isKrc = false;
            res.providerName = QStringLiteral("kugou");
            res.syncedLyrics = decodedText;
            if (cb) cb(res, false);
            return;
        }

        RemoteLyricResult miss;
        miss.notFound = true;
        if (cb) cb(miss, false);
    });
}

void LrcLibClient::searchQQMusic(
    const LyricQuery& query,
    const QString& searchTerm,
    bool isCustomSearch,
    std::function<void(QVector<LyricCandidate>, bool transientError)> callback) {

    if (searchTerm.trimmed().isEmpty()) {
        if (callback) callback({}, false);
        return;
    }

    QUrl url(QStringLiteral("https://c.y.qq.com/soso/fcgi-bin/client_search_cp"));
    QUrlQuery uq;
    uq.addQueryItem(QStringLiteral("w"), searchTerm);
    uq.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
    uq.addQueryItem(QStringLiteral("n"), QStringLiteral("8"));
    url.setQuery(uq);

    const MatchContext ctx = makeMatchContext(query, searchTerm, isCustomSearch);

    QNetworkReply* reply = m_nam.get(makeQQMusicRequest(url, kTimeoutMs));
    connect(reply, &QNetworkReply::finished, this, [reply, ctx, isCustomSearch, cb = std::move(callback)]() {
        const auto netErr = reply->error();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        reply->deleteLater();

        if (netErr != QNetworkReply::NoError || httpStatus != 200 || body.isEmpty()) {
            if (cb) cb({}, true);
            return;
        }

        const QJsonObject root = QJsonDocument::fromJson(stripJsonpWrapper(body)).object();
        if (root.value(QStringLiteral("code")).toInt(-1) != 0) {
            if (cb) cb({}, true);
            return;
        }

        const QJsonArray list = root.value(QStringLiteral("data")).toObject()
                                    .value(QStringLiteral("song")).toObject()
                                    .value(QStringLiteral("list")).toArray();

        QVector<LyricCandidate> out;
        for (const auto& sv : list) {
            const QJsonObject so = sv.toObject();
            const QString songMid = so.value(QStringLiteral("songmid")).toString().trimmed();
            if (songMid.isEmpty()) continue;

            const QString songName = unescapeHtmlEntities(so.value(QStringLiteral("songname")).toString().trimmed());
            const QString albumName = unescapeHtmlEntities(so.value(QStringLiteral("albumname")).toString().trimmed());
            const qint64 durMs = static_cast<qint64>(so.value(QStringLiteral("interval")).toDouble(0.0) * 1000.0);

            QStringList artistNames;
            const QJsonArray singers = so.value(QStringLiteral("singer")).toArray();
            for (const auto& av : singers) {
                const QString an = unescapeHtmlEntities(av.toObject().value(QStringLiteral("name")).toString().trimmed());
                if (!an.isEmpty()) artistNames.push_back(an);
            }

            qint64 diffMs = 0;
            const double sc = scoreCandidate(ctx, songName, artistNames, albumName, durMs, &diffMs);
            if (!isCustomSearch && sc < kAutoMinAcceptScore) {
                continue;
            }
            if (sc < -1e8) {
                continue;
            }

            LyricCandidate cand;
            cand.id = songMid;
            cand.provider = QStringLiteral("qqmusic");
            cand.title = songName;
            cand.artist = artistNames.join(QStringLiteral(" / "));
            cand.album = albumName;
            cand.durationMs = durMs;
            cand.durationDiffMs = diffMs;
            cand.isWordByWord = false;
            cand.score = sc;
            out.push_back(std::move(cand));
        }

        std::stable_sort(out.begin(), out.end(), [](const LyricCandidate& a, const LyricCandidate& b) {
            return a.score > b.score;
        });
        if (cb) cb(out, false);
    });
}

void LrcLibClient::fetchQQMusicLyric(
    const QString& songMid,
    std::function<void(const RemoteLyricResult&, bool transientError)> callback) {

    QUrl url(QStringLiteral("https://c.y.qq.com/lyric/fcgi-bin/fcg_query_lyric_new.fcg"));
    QUrlQuery uq;
    uq.addQueryItem(QStringLiteral("songmid"), songMid);
    uq.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
    uq.addQueryItem(QStringLiteral("nobase64"), QStringLiteral("1"));
    url.setQuery(uq);

    QNetworkReply* reply = m_nam.get(makeQQMusicRequest(url, kTimeoutMs));
    connect(reply, &QNetworkReply::finished, this, [reply, cb = std::move(callback)]() {
        const auto netErr = reply->error();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        reply->deleteLater();

        if (netErr != QNetworkReply::NoError || httpStatus != 200 || body.isEmpty()) {
            RemoteLyricResult res;
            res.errorString = reply->errorString();
            if (cb) cb(res, true);
            return;
        }

        const QJsonObject root = QJsonDocument::fromJson(stripJsonpWrapper(body)).object();
        const int retCode = root.value(QStringLiteral("retcode")).toInt(0);
        if (retCode != 0 && root.value(QStringLiteral("lyric")).toString().isEmpty()) {
            RemoteLyricResult miss;
            miss.notFound = true;
            if (cb) cb(miss, false);
            return;
        }

        const QString lyric = maybeDecodeBase64Lyric(root.value(QStringLiteral("lyric")).toString());
        const QString trans = maybeDecodeBase64Lyric(root.value(QStringLiteral("trans")).toString());

        if (lyric.isEmpty() || !lyric.contains(QLatin1Char('['))) {
            RemoteLyricResult miss;
            miss.notFound = true;
            if (cb) cb(miss, false);
            return;
        }

        if (lyric.contains(QStringLiteral("此歌曲为没有填词的纯音乐")) && lyric.count(QLatin1Char('\n')) <= 4) {
            RemoteLyricResult res;
            res.success = true;
            res.instrumental = true;
            res.providerName = QStringLiteral("qqmusic");
            if (cb) cb(res, false);
            return;
        }

        QString bundled = lyric;
        if (!trans.trimmed().isEmpty() && trans.contains(QLatin1Char('['))) {
            bundled += QStringLiteral("\n---TLYRIC---\n") + trans.trimmed();
        }

        static const QRegularExpression qrcProbeRe(QStringLiteral(R"(\[\d+\s*,\s*\d+\][^\r\n\[\]]+\(\d+\s*,\s*\d+\))"));
        RemoteLyricResult res;
        res.success = true;
        res.isQrc = qrcProbeRe.match(lyric).hasMatch();
        res.providerName = QStringLiteral("qqmusic");
        res.syncedLyrics = bundled;
        if (cb) cb(res, false);
    });
}

void LrcLibClient::fetchLrcLibFallback(
    const LyricQuery& query,
    std::function<void(const RemoteLyricResult&, bool transientError)> callback) {

    const QString cleanTitle = TextNormalizer::cleanQueryTitle(query.title);
    const QString cleanArtist = TextNormalizer::cleanQueryArtist(query.artist);

    QUrl url(QStringLiteral("https://lrclib.net/api/get"));
    QUrlQuery uq;
    uq.addQueryItem(QStringLiteral("track_name"), cleanTitle.isEmpty() ? query.title.trimmed() : cleanTitle);
    if (!cleanArtist.isEmpty()) {
        uq.addQueryItem(QStringLiteral("artist_name"), cleanArtist);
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

        RemoteLyricResult exactFallback;
        if (netErr == QNetworkReply::NoError && httpStatus == 200 && !body.isEmpty()) {
            const auto doc = QJsonDocument::fromJson(body);
            if (doc.isObject()) {
                const QJsonObject obj = doc.object();
                const RemoteLyricResult parsed = parseLrcLibEntry(obj);
                if (parsed.success && !parsed.syncedLyrics.isEmpty()) {
                    if (cb) cb(parsed, false);
                    return;
                }
                if (parsed.success) {
                    exactFallback = parsed;
                }
            }
        }

        // ANY non-200 or missing syncedLyrics falls back to /api/search with strict verification!
        searchLrcLib(query, QString(), false, [cb = std::move(cb), exactFallback](QVector<LyricCandidate> cands, bool transientErr) {
            if (!cands.isEmpty()) {
                const LyricCandidate& best = cands.first();
                RemoteLyricResult res;
                res.success = true;
                res.providerName = QStringLiteral("lrclib");
                if (best.cachedSyncedText.contains(QLatin1Char('['))) {
                    res.syncedLyrics = best.cachedSyncedText;
                } else {
                    res.plainLyrics = best.cachedSyncedText;
                }
                if (cb) cb(res, false);
                return;
            }
            if (exactFallback.success) {
                if (cb) cb(exactFallback, false);
                return;
            }
            RemoteLyricResult miss;
            miss.notFound = !transientErr;
            if (cb) cb(miss, transientErr);
        });
    });
}

void LrcLibClient::searchLrcLib(
    const LyricQuery& query,
    const QString& customSearchText,
    bool isCustomSearch,
    std::function<void(QVector<LyricCandidate>, bool transientError)> callback) {

    QUrl url(QStringLiteral("https://lrclib.net/api/search"));
    QUrlQuery uq;
    if (isCustomSearch && !customSearchText.trimmed().isEmpty()) {
        uq.addQueryItem(QStringLiteral("q"), customSearchText.trimmed());
    } else {
        const QString cleanTitle = TextNormalizer::cleanQueryTitle(query.title);
        const QString cleanArtist = TextNormalizer::cleanQueryArtist(query.artist);
        uq.addQueryItem(QStringLiteral("track_name"), cleanTitle.isEmpty() ? query.title.trimmed() : cleanTitle);
        if (!cleanArtist.isEmpty()) {
            uq.addQueryItem(QStringLiteral("artist_name"), cleanArtist);
        }
    }
    url.setQuery(uq);

    const MatchContext ctx = makeMatchContext(query, customSearchText, isCustomSearch);

    QNetworkReply* reply = m_nam.get(makeLrcLibRequest(url, kTimeoutMs));
    connect(reply, &QNetworkReply::finished, this, [reply, ctx, isCustomSearch, cb = std::move(callback)]() {
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();

        if (netErr != QNetworkReply::NoError || httpStatus != 200) {
            const bool transient = (httpStatus != 404);
            if (cb) cb({}, transient);
            return;
        }

        const auto doc = QJsonDocument::fromJson(body);
        if (!doc.isArray()) {
            if (cb) cb({}, false);
            return;
        }

        QVector<LyricCandidate> out;
        int limit = 8;

        for (const auto& item : doc.array()) {
            if (limit <= 0) break;
            if (!item.isObject()) continue;
            const QJsonObject obj = item.toObject();
            const RemoteLyricResult parsed = parseLrcLibEntry(obj);
            if (!parsed.success || (parsed.syncedLyrics.isEmpty() && parsed.plainLyrics.isEmpty())) {
                continue;
            }

            const QString trackName = obj.value(QStringLiteral("trackName")).toString().trimmed();
            const QString artistName = obj.value(QStringLiteral("artistName")).toString().trimmed();
            const QString albumName = obj.value(QStringLiteral("albumName")).toString().trimmed();
            const double durSec = obj.value(QStringLiteral("duration")).toDouble(0.0);
            const qint64 durMs = durSec > 0.0 ? static_cast<qint64>(std::llround(durSec * 1000.0)) : 0;

            const QStringList artistList = artistName.isEmpty() ? QStringList{} : QStringList{artistName};
            qint64 diffMs = 0;
            double sc = scoreCandidate(ctx, trackName, artistList, albumName, durMs, &diffMs);
            if (!isCustomSearch && sc < kAutoMinAcceptScore) {
                continue;
            }
            if (sc < -1e8) {
                continue;
            }

            // Prefer synced over plain lyrics
            if (!parsed.syncedLyrics.isEmpty()) {
                sc += 20.0;
            } else {
                sc -= 15.0;
            }

            LyricCandidate cand;
            cand.id = QString::number(static_cast<qint64>(obj.value(QStringLiteral("id")).toDouble(0)));
            cand.provider = QStringLiteral("lrclib");
            cand.title = trackName;
            cand.artist = artistName;
            cand.album = albumName;
            cand.durationMs = durMs;
            cand.durationDiffMs = diffMs;
            cand.isWordByWord = false;
            cand.score = sc;
            cand.cachedSyncedText = !parsed.syncedLyrics.isEmpty() ? parsed.syncedLyrics : parsed.plainLyrics;
            out.push_back(std::move(cand));
            --limit;
        }

        std::stable_sort(out.begin(), out.end(), [](const LyricCandidate& a, const LyricCandidate& b) {
            return a.score > b.score;
        });
        if (cb) cb(out, false);
    });
}

} // namespace lyrics
