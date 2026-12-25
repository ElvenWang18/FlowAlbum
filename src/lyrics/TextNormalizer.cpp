#include "TextNormalizer.h"

#include <QRegularExpression>
#include <QSet>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace lyrics {
namespace {

#ifdef _WIN32
QString mapChineseWindows(const QString& text, DWORD mapFlags) {
    if (text.isEmpty()) {
        return text;
    }
    const auto* src = reinterpret_cast<LPCWSTR>(text.utf16());
    const int srcLen = static_cast<int>(text.size());
    const int needed = ::LCMapStringEx(
        LOCALE_NAME_INVARIANT,
        mapFlags,
        src,
        srcLen,
        nullptr,
        0,
        nullptr,
        nullptr,
        0
    );
    if (needed <= 0) {
        return text;
    }
    QString out(needed, Qt::Uninitialized);
    const int written = ::LCMapStringEx(
        LOCALE_NAME_INVARIANT,
        mapFlags,
        src,
        srcLen,
        reinterpret_cast<LPWSTR>(out.data()),
        needed,
        nullptr,
        nullptr,
        0
    );
    if (written <= 0) {
        return text;
    }
    if (written < needed) {
        out.truncate(written);
    }
    return out;
}
#endif

bool isPlaceholderArtist(const QString& raw) {
    const QString simplified = TextNormalizer::toSimplified(raw).trimmed().toLower();
    if (simplified.isEmpty()) {
        return true;
    }
    static const QSet<QString> kPlaceholders = {
        QStringLiteral("未知歌手"),
        QStringLiteral("未知艺术家"),
        QStringLiteral("未知艺人"),
        QStringLiteral("群星"),
        QStringLiteral("华语群星"),
        QStringLiteral("欧美群星"),
        QStringLiteral("日韩群星"),
        QStringLiteral("合辑"),
        QStringLiteral("unknown"),
        QStringLiteral("unknown artist"),
        QStringLiteral("various"),
        QStringLiteral("various artists"),
        QStringLiteral("va"),
        QStringLiteral("v.a."),
        QStringLiteral("v/a"),
        QStringLiteral("none"),
        QStringLiteral("null"),
        QStringLiteral("n/a")
    };
    return kPlaceholders.contains(simplified);
}

} // namespace

QString TextNormalizer::toSimplified(const QString& text) {
#ifdef _WIN32
    return mapChineseWindows(text, LCMAP_SIMPLIFIED_CHINESE);
#else
    return text;
#endif
}

QString TextNormalizer::toTraditional(const QString& text) {
#ifdef _WIN32
    return mapChineseWindows(text, LCMAP_TRADITIONAL_CHINESE);
#else
    return text;
#endif
}

QString TextNormalizer::cleanQueryTitle(const QString& rawTitle) {
    QString s = toSimplified(rawTitle).trimmed();
    if (s.isEmpty()) {
        return {};
    }

    // 1. Strip leading track number prefixes like "01 - ", "1-02. ", "03、", "[04] "
    static const QRegularExpression trackPrefixRe(
        QStringLiteral(R"(^\s*(?:\d{1,2}\s*-\s*\d{1,2}\s*[-._、\s]+|\d{1,2}\s*[-._、]\s*|\[\d{1,2}\]\s*|\(\d{1,2}\)\s*))")
    );
    {
        const QString candidate = QString(s).remove(trackPrefixRe).trimmed();
        if (!candidate.isEmpty()) {
            s = candidate;
        }
    }

    // 2. Strip bracketed edition/feat/OST/version annotations such as:
    //    (Remastered), (2018 Remaster), (苏打绿版), (feat. XXX), [Live], （电视剧主题曲）
    {
        // Only strip trailing or non-leading bracketed segments when meaningful title remains
        QString working = s;
        while (true) {
            static const QRegularExpression trailingBracketRe(
                QStringLiteral(R"(\s*[\(\[（【][^\)\]）】]*[\)\]）】]\s*$)")
            );
            const auto m = trailingBracketRe.match(working);
            if (!m.hasMatch()) {
                break;
            }
            const QString withoutBracket = working.left(m.capturedStart()).trimmed();
            if (withoutBracket.isEmpty()) {
                break;
            }
            working = withoutBracket;
        }
        // Also strip inline feat./ft. brackets anywhere if non-empty title remains
        static const QRegularExpression inlineFeatBracketRe(
            QStringLiteral(R"(\s*[\(\[（【]\s*(?:feat\.?|ft\.?|featuring|with)\b[^\)\]）】]*[\)\]）】])"),
            QRegularExpression::CaseInsensitiveOption
        );
        const QString withoutFeat = QString(working).remove(inlineFeatBracketRe).trimmed();
        if (!withoutFeat.isEmpty()) {
            working = withoutFeat;
        }
        s = working;
    }

    // 3. Strip unbracketed trailing edition/feat suffixes like " - Remastered 2012", " - 2020 Mix", " feat. Artist"
    static const QRegularExpression trailingEditionDashRe(
        QStringLiteral(R"(\s*[-–—]\s*(?:\d{4}\s+)?(?:remaster(?:ed)?|mono|stereo|deluxe|bonus(?:\s+track)?|explicit|clean|radio\s+edit|single\s+version|album\s+version|original\s+version|studio\s+version|acoustic|unplugged|live|remix|instrumental|karaoke|demo|re-?record(?:ed)?|重制版?|现场版?|伴奏|纯音乐|原声版?|苏打绿版).*$)"),
        QRegularExpression::CaseInsensitiveOption
    );
    {
        const QString candidate = QString(s).remove(trailingEditionDashRe).trimmed();
        if (!candidate.isEmpty()) {
            s = candidate;
        }
    }

    static const QRegularExpression trailingFeatRe(
        QStringLiteral(R"(\s+(?:feat\.?|ft\.?|featuring)\s+.*$)"),
        QRegularExpression::CaseInsensitiveOption
    );
    {
        const QString candidate = QString(s).remove(trailingFeatRe).trimmed();
        if (!candidate.isEmpty()) {
            s = candidate;
        }
    }

    return s.simplified();
}

QString TextNormalizer::cleanQueryArtist(const QString& rawArtist) {
    if (isPlaceholderArtist(rawArtist)) {
        return {};
    }
    QString s = toSimplified(rawArtist).trimmed();

    // Normalize common multi-artist separators to clean spaces for search recall
    static const QRegularExpression safeSepRe(QStringLiteral(R"(\s*[/、;；&]\s*)"));
    s.replace(safeSepRe, QStringLiteral(" "));
    s = s.simplified();

    if (isPlaceholderArtist(s)) {
        return {};
    }
    return s;
}

QStringList TextNormalizer::splitArtists(const QString& rawArtist) {
    if (isPlaceholderArtist(rawArtist)) {
        return {};
    }
    const QString simplified = toSimplified(rawArtist).trimmed();
    static const QRegularExpression splitRe(
        QStringLiteral(R"(\s*(?:/|、|;|；|&|,|，|\bfeat\.?\b|\bft\.?\b|\bfeaturing\b|\band\b)\s*)"),
        QRegularExpression::CaseInsensitiveOption
    );
    const QStringList parts = simplified.split(splitRe, Qt::SkipEmptyParts);
    QStringList out;
    out.reserve(parts.size());
    for (const QString& p : parts) {
        const QString t = p.trimmed();
        if (!t.isEmpty() && !isPlaceholderArtist(t)) {
            out.push_back(t);
        }
    }
    if (out.isEmpty() && !simplified.isEmpty() && !isPlaceholderArtist(simplified)) {
        out.push_back(simplified);
    }
    return out;
}

QString TextNormalizer::normalizeForCompare(const QString& text) {
    if (text.isEmpty()) {
        return {};
    }
    const QString nfkc = toSimplified(text).normalized(QString::NormalizationForm_KC).toLower();
    QString out;
    out.reserve(nfkc.size());
    for (const QChar ch : nfkc) {
        if (ch.isLetterOrNumber()) {
            out.append(ch);
        }
    }
    return out;
}

QString TextNormalizer::detectVersionTag(const QString& title) {
    const QString s = toSimplified(title).normalized(QString::NormalizationForm_KC).toLower();
    if (s.isEmpty()) {
        return {};
    }

    // Order matters: check instrumental -> dj -> remix -> acoustic -> live -> cover
    static const QRegularExpression instrumentalRe(
        QStringLiteral(R"((?:(?<![a-z0-9])(?:instrumental|inst\.?|karaoke|off\s*vocal|minus\s*one|backing\s*track)(?![a-z0-9]))|伴奏|纯音乐|消音版?|卡拉ok)")
    );
    if (instrumentalRe.match(s).hasMatch()) {
        return QStringLiteral("instrumental");
    }

    static const QRegularExpression djRe(
        QStringLiteral(R"((?:(?<![a-z0-9])(?:dj|bootleg)(?![a-z0-9]))|dj版|电音版|慢摇|串烧)")
    );
    if (djRe.match(s).hasMatch()) {
        return QStringLiteral("dj");
    }

    static const QRegularExpression remixRe(
        QStringLiteral(R"((?:(?<![a-z0-9])(?:remix|rmx|club\s*mix|dub\s*mix|extended\s*mix|vip\s*mix|mashup)(?![a-z0-9]))|混音版|重混)")
    );
    if (remixRe.match(s).hasMatch()) {
        return QStringLiteral("remix");
    }

    static const QRegularExpression acousticRe(
        QStringLiteral(R"((?:(?<![a-z0-9])(?:acoustic|unplugged|piano\s*ver(?:sion)?|guitar\s*ver(?:sion)?)(?![a-z0-9]))|原声版|不插电|木吉他版|钢琴版)")
    );
    if (acousticRe.match(s).hasMatch()) {
        return QStringLiteral("acoustic");
    }

    static const QRegularExpression liveRe(
        QStringLiteral(R"((?:(?<![a-z0-9])(?:live|concert|in\s+concert)(?![a-z0-9]))|现场版?|演唱会|live版)")
    );
    if (liveRe.match(s).hasMatch()) {
        return QStringLiteral("live");
    }

    static const QRegularExpression coverRe(
        QStringLiteral(R"((?:(?<![a-z0-9])(?:cover|tribute)(?![a-z0-9]))|翻唱)")
    );
    if (coverRe.match(s).hasMatch()) {
        return QStringLiteral("cover");
    }

    return {};
}

} // namespace lyrics
