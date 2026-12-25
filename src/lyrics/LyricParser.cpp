#include "LyricParser.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringConverter>
#include <QXmlStreamReader>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace lyrics {
namespace {

constexpr std::int64_t kSubLrcAttachToleranceMs = 500;

bool isValidUtf8(const QByteArray& data) {
    const auto* bytes = reinterpret_cast<const unsigned char*>(data.constData());
    const qsizetype len = data.size();
    qsizetype i = 0;
    while (i < len) {
        const unsigned char c = bytes[i];
        if (c <= 0x7Fu) {
            ++i;
        } else if ((c & 0xE0u) == 0xC0u) {
            if (i + 1 >= len || (bytes[i + 1] & 0xC0u) != 0x80u || c < 0xC2u) return false;
            i += 2;
        } else if ((c & 0xF0u) == 0xE0u) {
            if (i + 2 >= len || (bytes[i + 1] & 0xC0u) != 0x80u || (bytes[i + 2] & 0xC0u) != 0x80u) return false;
            i += 3;
        } else if ((c & 0xF8u) == 0xF0u) {
            if (i + 3 >= len || (bytes[i + 1] & 0xC0u) != 0x80u || (bytes[i + 2] & 0xC0u) != 0x80u ||
                (bytes[i + 3] & 0xC0u) != 0x80u || c > 0xF4u) return false;
            i += 4;
        } else {
            return false;
        }
    }
    return true;
}

bool containsCjkOrKana(const QString& text) {
    for (const QChar ch : text) {
        const ushort u = ch.unicode();
        if ((u >= 0x3040 && u <= 0x30FF) || // Hiragana & Katakana
            (u >= 0x4E00 && u <= 0x9FFF) || // CJK Unified Ideographs
            (u >= 0xAC00 && u <= 0xD7AF)) { // Hangul
            return true;
        }
    }
    return false;
}

bool isMostlyLatin(const QString& text) {
    int latin = 0;
    int nonLatinAlpha = 0;
    for (const QChar ch : text) {
        const ushort u = ch.unicode();
        if ((u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || (u >= 0x00C0 && u <= 0x024F)) {
            ++latin;
        } else if (ch.isLetter()) {
            ++nonLatinAlpha;
        }
    }
    return latin > 0 && nonLatinAlpha == 0;
}

bool isCreditLine(const QString& text) {
    const QString t = text.trimmed();
    if (t.isEmpty()) {
        return false;
    }
    static const QRegularExpression creditRe(
        QStringLiteral(R"(^\s*(?:作[词詞]|作曲|[编編]曲|[制製]作人?|[监監][制製]|混音[师師]?|母[带帶](?:工程[师師]?)?|[录錄]音[师師]?|出品|发行|發行|和[声聲](?:[编編][写寫])?|吉他|[贝貝]斯|[键鍵][盘盤]|弦[乐樂]|策[划劃]|[统統][筹籌]|宣[发發]|配唱[制製]作人?|人[声聲][编編][辑輯]|[词詞]|曲|[编編]|演唱|原唱|翻唱|翻[译譯]|歌[词詞]翻[译譯]|lyricist|composer|arranger|producer|mixed\s*by|mixing|mastered\s*by|mastering|op|sp)\s*[:：])"),
        QRegularExpression::CaseInsensitiveOption
    );
    return creditRe.match(t).hasMatch();
}

void filterCreditLines(QVector<LyricLine>& lines) {
    if (lines.isEmpty()) {
        return;
    }
    QVector<LyricLine> filtered;
    filtered.reserve(lines.size());
    for (auto& line : lines) {
        if (!isCreditLine(line.text)) {
            filtered.push_back(line);
        }
    }
    // Only replace if at least one genuine lyric line remains
    if (!filtered.isEmpty()) {
        lines = std::move(filtered);
    }
}

void splitSegmentedSections(const QString& rawText,
                            QString& mainOut,
                            QString& tlyricOut,
                            QString& romaOut) {
    mainOut.clear();
    tlyricOut.clear();
    romaOut.clear();

    enum class Section { Main, Translation, Romaji };
    Section current = Section::Main;

    const QStringList lines = rawText.split(QRegularExpression(QStringLiteral(R"(\r\n|\r|\n)")));
    QStringList mainLines;
    QStringList tlyricLines;
    QStringList romaLines;
    mainLines.reserve(lines.size());

    for (const QString& line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed == QStringLiteral("---TLYRIC---")) {
            current = Section::Translation;
            continue;
        }
        if (trimmed == QStringLiteral("---ROMALRC---")) {
            current = Section::Romaji;
            continue;
        }
        switch (current) {
        case Section::Main: mainLines.push_back(line); break;
        case Section::Translation: tlyricLines.push_back(line); break;
        case Section::Romaji: romaLines.push_back(line); break;
        }
    }

    mainOut = mainLines.join(QLatin1Char('\n'));
    tlyricOut = tlyricLines.join(QLatin1Char('\n'));
    romaOut = romaLines.join(QLatin1Char('\n'));
}

std::int64_t parseFractionToMs(const QString& frac) {
    if (frac.isEmpty()) return 0;
    if (frac.size() == 1) return frac.toInt() * 100;
    if (frac.size() == 2) return frac.toInt() * 10;
    if (frac.size() == 3) return frac.toInt();
    // 4+ digit fractional seconds (e.g. .5005 -> 501ms)
    return static_cast<std::int64_t>(std::llround(frac.left(4).toDouble() / 10.0));
}

int prescanOffsetMs(const QStringList& rawLines) {
    static const QRegularExpression offsetRe(
        QStringLiteral(R"(^\s*\[offset\s*:\s*([+-]?\d+)\s*\]\s*$)"),
        QRegularExpression::CaseInsensitiveOption
    );
    int offset = 0;
    for (const QString& rawLine : rawLines) {
        const auto m = offsetRe.match(rawLine.trimmed());
        if (m.hasMatch()) {
            offset = m.captured(1).toInt();
        }
    }
    return offset;
}

// Parses TTML time expressions: "HH:MM:SS.mmm", "MM:SS.mmm", "12.345s", "1234ms"
std::int64_t parseTtmlTimeMs(const QString& raw) {
    const QString s = raw.trimmed();
    if (s.isEmpty()) return -1;

    if (s.endsWith(QStringLiteral("ms"), Qt::CaseInsensitive)) {
        bool ok = false;
        const double v = s.left(s.size() - 2).toDouble(&ok);
        return ok ? static_cast<std::int64_t>(std::llround(v)) : -1;
    }
    if (s.endsWith(QLatin1Char('s'), Qt::CaseInsensitive)) {
        bool ok = false;
        const double v = s.left(s.size() - 1).toDouble(&ok);
        return ok ? static_cast<std::int64_t>(std::llround(v * 1000.0)) : -1;
    }

    const QStringList parts = s.split(QLatin1Char(':'));
    if (parts.size() == 3) {
        const std::int64_t h = parts[0].toLongLong();
        const std::int64_t m = parts[1].toLongLong();
        const double sec = parts[2].toDouble();
        return static_cast<std::int64_t>(std::llround((h * 3600.0 + m * 60.0 + sec) * 1000.0));
    }
    if (parts.size() == 2) {
        const std::int64_t m = parts[0].toLongLong();
        const double sec = parts[1].toDouble();
        return static_cast<std::int64_t>(std::llround((m * 60.0 + sec) * 1000.0));
    }
    bool ok = false;
    const double sec = s.toDouble(&ok);
    return ok ? static_cast<std::int64_t>(std::llround(sec * 1000.0)) : -1;
}

struct SimpleTimedLine {
    std::int64_t startMs = 0;
    QString text;
};

QVector<SimpleTimedLine> parseSimpleSubLrc(const QString& subText) {
    QVector<SimpleTimedLine> out;
    if (subText.trimmed().isEmpty()) {
        return out;
    }

    static const QRegularExpression offsetRe(
        QStringLiteral(R"(^\s*\[offset\s*:\s*([+-]?\d+)\s*\]\s*$)"),
        QRegularExpression::CaseInsensitiveOption
    );
    static const QRegularExpression metaTagRe(
        QStringLiteral(R"(^\s*\[(ti|ar|al|au|by|re|ve|length|id|hash|sign|qq|total|language)\s*:.*\]\s*$)"),
        QRegularExpression::CaseInsensitiveOption
    );
    static const QRegularExpression timeTagRe(QStringLiteral(R"(\[(\d{1,3}):(\d{2})(?:[\.:](\d+))?\])"));
    static const QRegularExpression wordTagRe(QStringLiteral(R"(<(\d{1,3}):(\d{2})(?:[\.:](\d+))?>)"));

    const QStringList rawLines = subText.split(QRegularExpression(QStringLiteral(R"(\r\n|\r|\n)")));
    const int fileOffsetMs = prescanOffsetMs(rawLines);

    for (const QString& rawLine : rawLines) {
        const QString trimmed = rawLine.trimmed();
        if (trimmed.isEmpty() || offsetRe.match(trimmed).hasMatch() || metaTagRe.match(trimmed).hasMatch()) {
            continue;
        }

        QVector<std::int64_t> timestamps;
        qsizetype lastTagEnd = 0;
        auto it = timeTagRe.globalMatch(trimmed);
        while (it.hasNext()) {
            const auto m = it.next();
            if (m.capturedStart() > lastTagEnd &&
                !trimmed.mid(lastTagEnd, m.capturedStart() - lastTagEnd).trimmed().isEmpty()) {
                break;
            }
            const std::int64_t mins = m.captured(1).toLongLong();
            const std::int64_t secs = m.captured(2).toLongLong();
            const std::int64_t ms = parseFractionToMs(m.captured(3));
            timestamps.push_back(std::max<std::int64_t>(0, mins * 60000LL + secs * 1000LL + ms - fileOffsetMs));
            lastTagEnd = m.capturedEnd();
        }
        if (timestamps.isEmpty()) {
            continue;
        }

        QString content = trimmed.mid(lastTagEnd);
        content.remove(wordTagRe);
        content = content.trimmed();
        if (content.isEmpty() || content == QStringLiteral("//") || isCreditLine(content)) {
            continue;
        }

        for (const std::int64_t ts : timestamps) {
            out.push_back({ts, content});
        }
    }

    std::stable_sort(out.begin(), out.end(), [](const SimpleTimedLine& a, const SimpleTimedLine& b) {
        return a.startMs < b.startMs;
    });
    return out;
}

void attachSubLrc(QVector<LyricLine>& lines,
                  const QString& subText,
                  bool isRomaji,
                  std::int64_t maxToleranceMs = kSubLrcAttachToleranceMs) {
    if (lines.isEmpty() || subText.trimmed().isEmpty()) {
        return;
    }
    const auto subLines = parseSimpleSubLrc(subText);
    if (subLines.isEmpty()) {
        return;
    }

    QVector<std::int64_t> bestLineDiff(lines.size(), maxToleranceMs + 1);

    for (const auto& sl : subLines) {
        int bestIdx = -1;
        std::int64_t bestDiff = maxToleranceMs + 1;
        for (int i = 0; i < lines.size(); ++i) {
            if (lines[i].isInterlude) continue;
            const std::int64_t diff = std::abs(lines[i].startMs - sl.startMs);
            if (diff <= maxToleranceMs && diff < bestDiff) {
                bestDiff = diff;
                bestIdx = i;
            }
        }
        if (bestIdx >= 0 && bestDiff < bestLineDiff[bestIdx]) {
            bestLineDiff[bestIdx] = bestDiff;
            if (isRomaji) {
                lines[bestIdx].romaji = sl.text;
            } else {
                lines[bestIdx].translation = sl.text;
            }
        }
    }
}

void insertInterludes(LyricDocument& doc) {
    if (!doc.isSynced || doc.lines.isEmpty()) {
        return;
    }

    QVector<LyricLine> enriched;
    enriched.reserve(doc.lines.size() + 6);

    // 1. Long instrumental intro (>= 8s before first vocal line)
    if (!doc.lines.first().isInterlude && doc.lines.first().startMs >= 8000) {
        LyricLine intro;
        intro.startMs = 0;
        intro.endMs = doc.lines.first().startMs;
        intro.isInterlude = true;
        enriched.push_back(std::move(intro));
    }

    for (int i = 0; i < doc.lines.size(); ++i) {
        LyricLine current = doc.lines[i];
        const bool hasNext = (i + 1) < doc.lines.size();

        if (current.isInterlude) {
            if (hasNext && current.endMs <= current.startMs) {
                current.endMs = doc.lines[i + 1].startMs;
            }
            if (current.endMs - current.startMs >= 4500) {
                enriched.push_back(std::move(current));
            }
            continue;
        }

        const std::int64_t nextStart = hasNext ? doc.lines[i + 1].startMs : -1;
        const bool hasExactVocalEnd = !current.words.isEmpty() ||
                                      (current.endMs > current.startMs && hasNext && current.endMs < nextStart);

        if (hasNext && !doc.lines[i + 1].isInterlude) {
            if (hasExactVocalEnd) {
                const std::int64_t vocalEnd = !current.words.isEmpty() ? current.words.last().endMs : current.endMs;
                const std::int64_t gap = nextStart - vocalEnd;
                if (gap >= 7500) {
                    current.endMs = vocalEnd;
                    enriched.push_back(std::move(current));

                    LyricLine interlude;
                    interlude.startMs = vocalEnd + 400;
                    interlude.endMs = nextStart;
                    interlude.isInterlude = true;
                    enriched.push_back(std::move(interlude));
                    continue;
                }
            } else {
                const std::int64_t gap = nextStart - current.startMs;
                if (gap >= 16000) {
                    const std::int64_t estimatedVocalEnd = current.startMs + 6000;
                    current.endMs = estimatedVocalEnd;
                    enriched.push_back(std::move(current));

                    LyricLine interlude;
                    interlude.startMs = estimatedVocalEnd;
                    interlude.endMs = nextStart;
                    interlude.isInterlude = true;
                    enriched.push_back(std::move(interlude));
                    continue;
                }
            }
        }

        if (current.endMs <= current.startMs) {
            current.endMs = hasNext ? nextStart : (current.startMs + 5000);
        }
        enriched.push_back(std::move(current));
    }

    doc.lines = std::move(enriched);
}

bool isTrueWordByWordFormat(LyricFormat fmt) {
    return fmt == LyricFormat::Yrc ||
           fmt == LyricFormat::Qrc ||
           fmt == LyricFormat::Krc ||
           fmt == LyricFormat::Ttml ||
           fmt == LyricFormat::EnhancedLrc;
}

void finalizeDocumentFlags(LyricDocument& doc) {
    doc.hasTranslation = false;
    doc.hasRomaji = false;
    bool hasAnyWords = false;
    for (const auto& line : doc.lines) {
        if (!line.translation.isEmpty()) doc.hasTranslation = true;
        if (!line.romaji.isEmpty()) doc.hasRomaji = true;
        if (!line.words.isEmpty()) hasAnyWords = true;
    }
    doc.isWordByWord = isTrueWordByWordFormat(doc.format) && hasAnyWords;
}

// Synthesizes natural per-character/word timing for plain line-synced LRC so EVERY synced song
// gets Apple Music's smooth fluid sweep WITHOUT falsely setting doc.isWordByWord = true.
void synthesizeWordTimingsIfNeeded(LyricDocument& doc) {
    if (!doc.isSynced) {
        return;
    }
    for (auto& line : doc.lines) {
        if (line.isInterlude || !line.words.isEmpty() || line.text.trimmed().isEmpty()) {
            continue;
        }
        const std::int64_t lineDur = std::max<std::int64_t>(400, line.endMs - line.startMs);
        QStringList tokens;
        QVector<double> weights;

        const QString s = line.text;
        int idx = 0;
        while (idx < s.size()) {
            const QChar ch = s[idx];
            const ushort u = ch.unicode();
            const bool isCjk = (u >= 0x3040 && u <= 0x30FF) ||
                               (u >= 0x4E00 && u <= 0x9FFF) ||
                               (u >= 0x3400 && u <= 0x4DBF) ||
                               (u >= 0xAC00 && u <= 0xD7AF);
            if (isCjk) {
                QString tok(ch);
                ++idx;
                double w = 1.0;
                while (idx < s.size() && (s[idx].isPunct() || s[idx].isSpace())) {
                    tok += s[idx];
                    w += s[idx].isSpace() ? 0.35 : 0.45;
                    ++idx;
                }
                tokens.push_back(tok);
                weights.push_back(w);
            } else {
                QString tok;
                while (idx < s.size()) {
                    const QChar c2 = s[idx];
                    const ushort u2 = c2.unicode();
                    const bool c2Cjk = (u2 >= 0x3040 && u2 <= 0x30FF) ||
                                       (u2 >= 0x4E00 && u2 <= 0x9FFF) ||
                                       (u2 >= 0x3400 && u2 <= 0x4DBF) ||
                                       (u2 >= 0xAC00 && u2 <= 0xD7AF);
                    if (c2Cjk) break;
                    tok += c2;
                    ++idx;
                    if (c2.isSpace()) break;
                }
                if (!tok.isEmpty()) {
                    tokens.push_back(tok);
                    weights.push_back(std::max(0.85, std::min(2.6, tok.trimmed().size() * 0.34)));
                }
            }
        }

        if (tokens.isEmpty()) continue;

        double totalWeight = 0.0;
        for (double w : weights) totalWeight += w;
        if (totalWeight <= 0.0) totalWeight = static_cast<double>(tokens.size());

        const std::int64_t naturalMaxMs = static_cast<std::int64_t>(totalWeight * 430.0) + 650;
        const std::int64_t activeSpanMs = std::clamp<std::int64_t>(
            std::min<std::int64_t>(static_cast<std::int64_t>(lineDur * 0.90), naturalMaxMs),
            std::min<std::int64_t>(lineDur, 500),
            lineDur
        );

        double acc = 0.0;
        line.words.reserve(tokens.size());
        for (int ti = 0; ti < tokens.size(); ++ti) {
            LyricWord lw;
            lw.text = tokens[ti];
            lw.startMs = line.startMs + static_cast<std::int64_t>(std::llround((acc / totalWeight) * activeSpanMs));
            acc += weights[ti];
            lw.endMs = line.startMs + static_cast<std::int64_t>(std::llround((acc / totalWeight) * activeSpanMs));
            if (lw.endMs <= lw.startMs + 40) lw.endMs = lw.startMs + 40;
            line.words.push_back(std::move(lw));
        }
    }
}

LyricDocument parseTtml(const QString& text) {
    LyricDocument doc;
    doc.format = LyricFormat::Ttml;
    doc.isSynced = true;

    QXmlStreamReader xml(text);
    QHash<QString, QString> headTranslations;
    QHash<QString, QString> headTransliterations;

    struct RawP {
        QString key;
        LyricLine line;
    };
    QVector<RawP> rawLines;

    bool inTranslations = false;
    bool inTransliterations = false;

    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::StartElement) {
            const QString tag = xml.name().toString().toLower();
            if (tag == QStringLiteral("translations")) {
                inTranslations = true;
            } else if (tag == QStringLiteral("transliterations")) {
                inTransliterations = true;
            } else if ((inTranslations || inTransliterations) && tag == QStringLiteral("text")) {
                const QString targetKey = xml.attributes().value(QStringLiteral("for")).toString().trimmed();
                const QString content = xml.readElementText(QXmlStreamReader::IncludeChildElements).trimmed();
                if (!targetKey.isEmpty() && !content.isEmpty()) {
                    if (inTranslations && !headTranslations.contains(targetKey)) {
                        headTranslations.insert(targetKey, content);
                    } else if (inTransliterations && !headTransliterations.contains(targetKey)) {
                        headTransliterations.insert(targetKey, content);
                    }
                }
            } else if (tag == QStringLiteral("p")) {
                const auto attrs = xml.attributes();
                const std::int64_t pBegin = parseTtmlTimeMs(attrs.value(QStringLiteral("begin")).toString());
                const std::int64_t pEnd = parseTtmlTimeMs(attrs.value(QStringLiteral("end")).toString());

                QString itunesKey;
                for (const auto& a : attrs) {
                    if (a.name().compare(QStringLiteral("key"), Qt::CaseInsensitive) == 0) {
                        itunesKey = a.value().toString().trimmed();
                        break;
                    }
                }

                RawP item;
                item.key = itunesKey;
                item.line.startMs = std::max<std::int64_t>(0, pBegin);
                item.line.endMs = std::max<std::int64_t>(0, pEnd);

                QString combinedText;
                int depth = 1;
                while (depth > 0 && !xml.atEnd()) {
                    const auto inner = xml.readNext();
                    if (inner == QXmlStreamReader::StartElement) {
                        const QString innerTag = xml.name().toString().toLower();
                        if (innerTag == QStringLiteral("span")) {
                            const auto sAttrs = xml.attributes();
                            QString role;
                            for (const auto& a : sAttrs) {
                                if (a.name().compare(QStringLiteral("role"), Qt::CaseInsensitive) == 0) {
                                    role = a.value().toString().trimmed().toLower();
                                    break;
                                }
                            }
                            const std::int64_t sBegin = parseTtmlTimeMs(sAttrs.value(QStringLiteral("begin")).toString());
                            const std::int64_t sEnd = parseTtmlTimeMs(sAttrs.value(QStringLiteral("end")).toString());
                            const QString spanText = xml.readElementText(QXmlStreamReader::IncludeChildElements);

                            if (role == QStringLiteral("x-translation")) {
                                if (!spanText.trimmed().isEmpty()) {
                                    item.line.translation = spanText.trimmed();
                                }
                            } else if (role == QStringLiteral("x-roman") || role == QStringLiteral("x-transliteration")) {
                                if (!spanText.trimmed().isEmpty()) {
                                    item.line.romaji = spanText.trimmed();
                                }
                            } else if (role != QStringLiteral("x-bg")) {
                                if (sBegin >= 0) {
                                    LyricWord w;
                                    w.startMs = sBegin;
                                    w.endMs = (sEnd > sBegin) ? sEnd : (sBegin + 250);
                                    w.text = spanText;
                                    item.line.words.push_back(std::move(w));
                                }
                                combinedText += spanText;
                            }
                        } else {
                            ++depth;
                        }
                    } else if (inner == QXmlStreamReader::EndElement) {
                        --depth;
                    } else if (inner == QXmlStreamReader::Characters && depth == 1) {
                        const QString chars = xml.text().toString();
                        if (!chars.isEmpty()) {
                            if (!item.line.words.isEmpty() && chars.trimmed().isEmpty() && chars.contains(QLatin1Char(' '))) {
                                item.line.words.last().text += QLatin1Char(' ');
                                combinedText += QLatin1Char(' ');
                            } else if (!chars.trimmed().isEmpty()) {
                                combinedText += chars;
                            }
                        }
                    }
                }

                item.line.text = combinedText.trimmed();
                if (!item.line.words.isEmpty()) {
                    if (item.line.startMs == 0 && pBegin < 0) {
                        item.line.startMs = item.line.words.first().startMs;
                    }
                    if (item.line.endMs <= item.line.startMs) {
                        item.line.endMs = item.line.words.last().endMs;
                    }
                }

                if (!item.line.text.isEmpty() && pBegin >= 0) {
                    rawLines.push_back(std::move(item));
                }
            }
        } else if (token == QXmlStreamReader::EndElement) {
            const QString tag = xml.name().toString().toLower();
            if (tag == QStringLiteral("translations")) inTranslations = false;
            else if (tag == QStringLiteral("transliterations")) inTransliterations = false;
        }
    }

    for (auto& item : rawLines) {
        if (!item.key.isEmpty()) {
            if (item.line.translation.isEmpty() && headTranslations.contains(item.key)) {
                item.line.translation = headTranslations.value(item.key);
            }
            if (item.line.romaji.isEmpty() && headTransliterations.contains(item.key)) {
                item.line.romaji = headTransliterations.value(item.key);
            }
        }
        doc.lines.push_back(std::move(item.line));
    }

    std::stable_sort(doc.lines.begin(), doc.lines.end(), [](const LyricLine& a, const LyricLine& b) {
        return a.startMs < b.startMs;
    });

    insertInterludes(doc);
    finalizeDocumentFlags(doc);
    synthesizeWordTimingsIfNeeded(doc);
    return doc;
}

LyricDocument parseLrcOrPlain(const QString& rawText) {
    LyricDocument doc;

    QString mainSection;
    QString tlyricSection;
    QString romaSection;
    splitSegmentedSections(rawText, mainSection, tlyricSection, romaSection);

    static const QRegularExpression offsetRe(
        QStringLiteral(R"(^\s*\[offset\s*:\s*([+-]?\d+)\s*\]\s*$)"),
        QRegularExpression::CaseInsensitiveOption
    );
    static const QRegularExpression metaTagRe(
        QStringLiteral(R"(^\s*\[(ti|ar|al|au|by|re|ve|length|id|hash|sign|qq|total|language)\s*:.*\]\s*$)"),
        QRegularExpression::CaseInsensitiveOption
    );
    static const QRegularExpression timeTagRe(QStringLiteral(R"(\[(\d{1,3}):(\d{2})(?:[\.:](\d+))?\])"));
    static const QRegularExpression wordTagRe(QStringLiteral(R"(<(\d{1,3}):(\d{2})(?:[\.:](\d+))?>)"));

    struct RawEntry {
        std::int64_t startMs = 0;
        int order = 0;
        QString text;
        QVector<LyricWord> words;
    };

    const QStringList rawLines = mainSection.split(QRegularExpression(QStringLiteral(R"(\r\n|\r|\n)")));
    // Pre-scan [offset:xxx] across the entire text BEFORE converting timestamps
    const int fileOffsetMs = prescanOffsetMs(rawLines);

    QVector<RawEntry> entries;
    QStringList plainLines;
    int entryOrder = 0;
    bool hasTrueEnhancedWords = false;

    for (const QString& rawLine : rawLines) {
        const QString trimmed = rawLine.trimmed();
        if (trimmed.isEmpty()) {
            continue;
        }
        if (offsetRe.match(trimmed).hasMatch() || metaTagRe.match(trimmed).hasMatch()) {
            continue;
        }

        QVector<std::int64_t> lineTimestamps;
        qsizetype lastTagEnd = 0;
        auto it = timeTagRe.globalMatch(trimmed);
        while (it.hasNext()) {
            const auto m = it.next();
            if (m.capturedStart() > lastTagEnd &&
                !trimmed.mid(lastTagEnd, m.capturedStart() - lastTagEnd).trimmed().isEmpty()) {
                break;
            }
            const std::int64_t mins = m.captured(1).toLongLong();
            const std::int64_t secs = m.captured(2).toLongLong();
            const std::int64_t ms = parseFractionToMs(m.captured(3));
            lineTimestamps.push_back(mins * 60000LL + secs * 1000LL + ms);
            lastTagEnd = m.capturedEnd();
        }

        if (lineTimestamps.isEmpty()) {
            plainLines.push_back(trimmed);
            continue;
        }

        const QString content = trimmed.mid(lastTagEnd).trimmed();

        QVector<LyricWord> parsedWords;
        QString strippedText;
        auto wit = wordTagRe.globalMatch(content);
        if (wit.hasNext()) {
            struct WordToken {
                std::int64_t tsMs = 0;
                qsizetype startPos = 0;
                qsizetype endPos = 0;
            };
            QVector<WordToken> tokens;
            while (wit.hasNext()) {
                const auto wm = wit.next();
                const std::int64_t mins = wm.captured(1).toLongLong();
                const std::int64_t secs = wm.captured(2).toLongLong();
                const std::int64_t ms = parseFractionToMs(wm.captured(3));
                tokens.push_back({mins * 60000LL + secs * 1000LL + ms, wm.capturedStart(), wm.capturedEnd()});
            }

            if (!tokens.isEmpty() && tokens.first().startPos > 0) {
                const QString prefix = content.left(tokens.first().startPos);
                if (!prefix.isEmpty()) {
                    LyricWord pw;
                    pw.startMs = lineTimestamps.first();
                    pw.endMs = tokens.first().tsMs;
                    pw.text = prefix;
                    parsedWords.push_back(std::move(pw));
                    strippedText += prefix;
                }
            }

            for (int ti = 0; ti < tokens.size(); ++ti) {
                const qsizetype textStart = tokens[ti].endPos;
                const qsizetype textEnd = (ti + 1 < tokens.size()) ? tokens[ti + 1].startPos : content.size();
                const QString seg = content.mid(textStart, textEnd - textStart);
                if (seg.isEmpty()) {
                    if (!parsedWords.isEmpty()) {
                        parsedWords.last().endMs = std::max(parsedWords.last().startMs + 50, tokens[ti].tsMs);
                    }
                    continue;
                }
                LyricWord w;
                w.startMs = tokens[ti].tsMs;
                w.endMs = (ti + 1 < tokens.size()) ? tokens[ti + 1].tsMs : (w.startMs + 450);
                w.text = seg;
                parsedWords.push_back(std::move(w));
                strippedText += seg;
            }
            strippedText = strippedText.trimmed();
        } else {
            strippedText = content;
        }

        for (const std::int64_t ts : lineTimestamps) {
            RawEntry entry;
            entry.startMs = std::max<std::int64_t>(0, ts - fileOffsetMs);
            entry.order = entryOrder++;
            entry.text = strippedText;
            if (!parsedWords.isEmpty() && lineTimestamps.size() == 1) {
                hasTrueEnhancedWords = true;
                entry.words = parsedWords;
                for (auto& w : entry.words) {
                    w.startMs = std::max<std::int64_t>(0, w.startMs - fileOffsetMs);
                    w.endMs = std::max<std::int64_t>(w.startMs + 40, w.endMs - fileOffsetMs);
                }
            }
            entries.push_back(std::move(entry));
        }
    }

    if (entries.isEmpty()) {
        if (!plainLines.isEmpty()) {
            doc.format = LyricFormat::Plain;
            doc.isSynced = false;
            for (const QString& pl : plainLines) {
                LyricLine line;
                line.text = pl;
                doc.lines.push_back(std::move(line));
            }
        }
        return doc;
    }

    doc.offsetMs = fileOffsetMs;
    doc.isSynced = true;

    std::stable_sort(entries.begin(), entries.end(), [](const RawEntry& a, const RawEntry& b) {
        if (a.startMs != b.startMs) return a.startMs < b.startMs;
        return a.order < b.order;
    });

    // Merge consecutive entries sharing the exact same timestamp (standard dual-language LRC files)
    int i = 0;
    while (i < entries.size()) {
        int j = i + 1;
        while (j < entries.size() && std::abs(entries[j].startMs - entries[i].startMs) <= 10) {
            ++j;
        }

        QVector<const RawEntry*> group;
        for (int k = i; k < j; ++k) {
            if (!entries[k].text.isEmpty()) {
                group.push_back(&entries[k]);
            }
        }

        if (group.isEmpty()) {
            LyricLine marker;
            marker.startMs = entries[i].startMs;
            marker.endMs = entries[i].startMs;
            marker.isInterlude = true;
            doc.lines.push_back(std::move(marker));
        } else {
            LyricLine line;
            line.startMs = group[0]->startMs;
            line.text = group[0]->text;
            line.words = group[0]->words;

            if (group.size() == 2) {
                const QString& second = group[1]->text;
                if (second != line.text) {
                    line.translation = second;
                }
            } else if (group.size() >= 3) {
                const QString& s1 = group[1]->text;
                const QString& s2 = group[2]->text;
                if (isMostlyLatin(s1) && containsCjkOrKana(s2)) {
                    line.romaji = s1;
                    line.translation = s2;
                } else if (isMostlyLatin(s2) && containsCjkOrKana(s1)) {
                    line.translation = s1;
                    line.romaji = s2;
                } else {
                    line.romaji = s1;
                    line.translation = s2;
                }
            }
            doc.lines.push_back(std::move(line));
        }
        i = j;
    }

    // Attach segmented ---TLYRIC--- / ---ROMALRC--- cleanly within <= 500ms
    if (!tlyricSection.trimmed().isEmpty() || !romaSection.trimmed().isEmpty()) {
        filterCreditLines(doc.lines);
        attachSubLrc(doc.lines, tlyricSection, false, kSubLrcAttachToleranceMs);
        attachSubLrc(doc.lines, romaSection, true, kSubLrcAttachToleranceMs);
    }

    for (int idx = 0; idx < doc.lines.size(); ++idx) {
        const std::int64_t nextStart = (idx + 1 < doc.lines.size())
                                           ? doc.lines[idx + 1].startMs
                                           : (doc.lines[idx].startMs + 5000);
        if (doc.lines[idx].words.isEmpty()) {
            doc.lines[idx].endMs = nextStart;
        } else {
            auto& lastWord = doc.lines[idx].words.last();
            if (lastWord.endMs > nextStart && nextStart > lastWord.startMs) {
                lastWord.endMs = nextStart;
            }
            doc.lines[idx].endMs = lastWord.endMs;
        }
    }

    insertInterludes(doc);
    doc.format = hasTrueEnhancedWords ? LyricFormat::EnhancedLrc : LyricFormat::Lrc;
    finalizeDocumentFlags(doc);
    synthesizeWordTimingsIfNeeded(doc);
    return doc;
}

QString extractQrcFromXmlIfNeeded(const QString& raw) {
    if (!raw.contains(QStringLiteral("LyricContent="), Qt::CaseInsensitive)) {
        return raw;
    }
    QXmlStreamReader xml(raw);
    while (!xml.atEnd()) {
        if (xml.readNext() == QXmlStreamReader::StartElement) {
            const auto attrs = xml.attributes();
            if (attrs.hasAttribute(QStringLiteral("LyricContent"))) {
                return attrs.value(QStringLiteral("LyricContent")).toString();
            }
        }
    }
    return raw;
}

} // namespace

QString LyricParser::decodeKrcBinary(const QByteArray& rawKrcBytes) {
    if (rawKrcBytes.size() <= 4 || !rawKrcBytes.startsWith("krc1")) {
        return {};
    }

    static constexpr unsigned char kKrcKey[16] = {
        0x40, 0x47, 0x61, 0x77, 0x5E, 0x32, 0x74, 0x47,
        0x51, 0x36, 0x31, 0x2D, 0xCE, 0xD2, 0x6E, 0x69
    };

    const qsizetype payloadSize = rawKrcBytes.size() - 4;
    QByteArray xored(payloadSize, Qt::Uninitialized);
    const auto* src = reinterpret_cast<const unsigned char*>(rawKrcBytes.constData() + 4);
    auto* dst = reinterpret_cast<unsigned char*>(xored.data());
    for (qsizetype i = 0; i < payloadSize; ++i) {
        dst[i] = static_cast<unsigned char>(src[i] ^ kKrcKey[i & 15]);
    }

    // Qt's qUncompress expects a 4-byte big-endian expected size prefix before the raw RFC 1950 zlib stream,
    // and automatically grows the output buffer if the inflated KRC text exceeds the initial estimate.
    QByteArray framed(4 + payloadSize, Qt::Uninitialized);
    const quint32 initialHint = std::max<quint32>(static_cast<quint32>(payloadSize) * 6u, 4096u);
    qToBigEndian<quint32>(initialHint, reinterpret_cast<uchar*>(framed.data()));
    std::memcpy(framed.data() + 4, xored.constData(), static_cast<std::size_t>(payloadSize));

    QByteArray inflated = qUncompress(framed);
    if (inflated.isEmpty()) {
        return {};
    }
    return decodeBytesToString(inflated);
}

QString LyricParser::decodeBytesToString(const QByteArray& rawData) {
    if (rawData.isEmpty()) {
        return {};
    }

    // UTF-8 BOM
    if (rawData.size() >= 3 &&
        static_cast<unsigned char>(rawData[0]) == 0xEF &&
        static_cast<unsigned char>(rawData[1]) == 0xBB &&
        static_cast<unsigned char>(rawData[2]) == 0xBF) {
        return QString::fromUtf8(rawData.mid(3));
    }

    // UTF-16 LE BOM
    if (rawData.size() >= 2 &&
        static_cast<unsigned char>(rawData[0]) == 0xFF &&
        static_cast<unsigned char>(rawData[1]) == 0xFE) {
        auto dec = QStringDecoder(QStringDecoder::Utf16LE);
        return dec.decode(rawData.mid(2));
    }

    // UTF-16 BE BOM
    if (rawData.size() >= 2 &&
        static_cast<unsigned char>(rawData[0]) == 0xFE &&
        static_cast<unsigned char>(rawData[1]) == 0xFF) {
        auto dec = QStringDecoder(QStringDecoder::Utf16BE);
        return dec.decode(rawData.mid(2));
    }

    if (isValidUtf8(rawData)) {
        return QString::fromUtf8(rawData);
    }

    // Local system encoding fallback (e.g. GBK / Shift-JIS legacy .lrc files on Windows)
    auto sysDec = QStringDecoder(QStringDecoder::System);
    QString decoded = sysDec.decode(rawData);
    if (!decoded.isEmpty()) {
        return decoded;
    }
    return QString::fromLatin1(rawData);
}

LyricDocument LyricParser::parseYrc(const QString& rawText) {
    LyricDocument doc;

    QString yrcSection;
    QString tlyricSection;
    QString romaSection;
    splitSegmentedSections(rawText, yrcSection, tlyricSection, romaSection);

    static const QRegularExpression lineRe(QStringLiteral(R"(^\s*\[(\d+)\s*,\s*(\d+)\]\s*(.*)$)"));
    // Lookahead-bounded word match so lyrics containing '(' like "(合)" or "(Ooh)" never truncate
    static const QRegularExpression wordRe(
        QStringLiteral(R"(\((\d+)\s*,\s*(\d+)\s*,\s*\d+\)(.*?)(?=\(\d+\s*,\s*\d+\s*,\s*\d+\)|$))"),
        QRegularExpression::DotMatchesEverythingOption
    );

    const QStringList rawLines = yrcSection.split(QLatin1Char('\n'));
    const int fileOffsetMs = prescanOffsetMs(rawLines);

    for (const QString& rawLine : rawLines) {
        const QString trimmed = rawLine.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('{'))) {
            continue; // Skip NetEase JSON credit headers
        }
        const auto lm = lineRe.match(trimmed);
        if (!lm.hasMatch()) continue;

        const std::int64_t lineStart = std::max<std::int64_t>(0, lm.captured(1).toLongLong() - fileOffsetMs);
        const std::int64_t lineDur = lm.captured(2).toLongLong();
        const QString body = lm.captured(3);

        LyricLine line;
        line.startMs = lineStart;
        line.endMs = lineStart + std::max<std::int64_t>(200, lineDur);

        auto wit = wordRe.globalMatch(body);
        QString fullText;
        while (wit.hasNext()) {
            const auto wm = wit.next();
            const std::int64_t ws = std::max<std::int64_t>(0, wm.captured(1).toLongLong() - fileOffsetMs);
            const std::int64_t wd = wm.captured(2).toLongLong();
            const QString wt = wm.captured(3);
            if (wt.isEmpty()) continue;

            LyricWord lw;
            lw.startMs = ws;
            lw.endMs = ws + std::max<std::int64_t>(45, wd);
            lw.text = wt;
            fullText += wt;
            line.words.push_back(std::move(lw));
        }

        line.text = fullText.trimmed();
        if (line.text.isEmpty() && line.words.isEmpty()) continue;
        if (!line.words.isEmpty()) {
            line.endMs = std::max(line.endMs, line.words.last().endMs);
        }
        doc.lines.push_back(std::move(line));
    }

    if (doc.lines.isEmpty()) {
        return {};
    }

    // Filter credit lines BEFORE attaching translations/romaji so offsets align cleanly
    filterCreditLines(doc.lines);

    std::stable_sort(doc.lines.begin(), doc.lines.end(), [](const LyricLine& a, const LyricLine& b) {
        return a.startMs < b.startMs;
    });

    attachSubLrc(doc.lines, tlyricSection, false, kSubLrcAttachToleranceMs);
    attachSubLrc(doc.lines, romaSection, true, kSubLrcAttachToleranceMs);

    doc.offsetMs = fileOffsetMs;
    doc.isSynced = true;
    doc.format = LyricFormat::Yrc;
    insertInterludes(doc);
    finalizeDocumentFlags(doc);
    return doc;
}

LyricDocument LyricParser::parseQrc(const QString& rawText) {
    LyricDocument doc;

    QString qrcSection;
    QString tlyricSection;
    QString romaSection;
    splitSegmentedSections(rawText, qrcSection, tlyricSection, romaSection);
    qrcSection = extractQrcFromXmlIfNeeded(qrcSection);

    static const QRegularExpression lineRe(QStringLiteral(R"(^\s*\[(\d+)\s*,\s*(\d+)\]\s*(.*)$)"));
    static const QRegularExpression wordTimeRe(QStringLiteral(R"(\((\d+)\s*,\s*(\d+)\))"));

    const QStringList rawLines = qrcSection.split(QRegularExpression(QStringLiteral(R"(\r\n|\r|\n)")));
    const int fileOffsetMs = prescanOffsetMs(rawLines);

    for (const QString& rawLine : rawLines) {
        const QString trimmed = rawLine.trimmed();
        if (trimmed.isEmpty()) continue;

        const auto lm = lineRe.match(trimmed);
        if (!lm.hasMatch()) continue;

        const std::int64_t lineStart = std::max<std::int64_t>(0, lm.captured(1).toLongLong() - fileOffsetMs);
        const std::int64_t lineDur = lm.captured(2).toLongLong();
        const QString body = lm.captured(3);

        LyricLine line;
        line.startMs = lineStart;
        line.endMs = lineStart + std::max<std::int64_t>(200, lineDur);

        auto wit = wordTimeRe.globalMatch(body);
        qsizetype prevEnd = 0;
        QString fullText;
        while (wit.hasNext()) {
            const auto wm = wit.next();
            const QString wt = body.mid(prevEnd, wm.capturedStart() - prevEnd);
            prevEnd = wm.capturedEnd();
            if (wt.isEmpty()) continue;

            const std::int64_t ws = std::max<std::int64_t>(0, wm.captured(1).toLongLong() - fileOffsetMs);
            const std::int64_t wd = wm.captured(2).toLongLong();

            LyricWord lw;
            lw.startMs = ws;
            lw.endMs = ws + std::max<std::int64_t>(45, wd);
            lw.text = wt;
            fullText += wt;
            line.words.push_back(std::move(lw));
        }

        if (line.words.isEmpty()) {
            const QString plain = body.trimmed();
            if (plain.isEmpty()) continue;
            line.text = plain;
        } else {
            line.text = fullText.trimmed();
            line.endMs = std::max(line.endMs, line.words.last().endMs);
        }

        if (line.text.isEmpty() && line.words.isEmpty()) continue;
        doc.lines.push_back(std::move(line));
    }

    if (doc.lines.isEmpty()) {
        return {};
    }

    filterCreditLines(doc.lines);

    std::stable_sort(doc.lines.begin(), doc.lines.end(), [](const LyricLine& a, const LyricLine& b) {
        return a.startMs < b.startMs;
    });

    attachSubLrc(doc.lines, tlyricSection, false, kSubLrcAttachToleranceMs);
    attachSubLrc(doc.lines, romaSection, true, kSubLrcAttachToleranceMs);

    doc.offsetMs = fileOffsetMs;
    doc.isSynced = true;
    doc.format = LyricFormat::Qrc;
    insertInterludes(doc);
    finalizeDocumentFlags(doc);
    synthesizeWordTimingsIfNeeded(doc);
    return doc;
}

LyricDocument LyricParser::parseKrc(const QString& rawText) {
    LyricDocument doc;

    QString krcSection;
    QString tlyricSection;
    QString romaSection;
    splitSegmentedSections(rawText, krcSection, tlyricSection, romaSection);

    static const QRegularExpression langRe(
        QStringLiteral(R"(^\s*\[language\s*:\s*([A-Za-z0-9+/=_-]+)\s*\]\s*$)"),
        QRegularExpression::CaseInsensitiveOption
    );
    static const QRegularExpression lineRe(QStringLiteral(R"(^\s*\[(\d+)\s*,\s*(\d+)\]\s*(.*)$)"));
    static const QRegularExpression wordRe(
        QStringLiteral(R"(<(\d+)\s*,\s*(\d+)\s*,\s*\d+>(.*?)(?=<\d+\s*,\s*\d+\s*,\s*\d+>|$))"),
        QRegularExpression::DotMatchesEverythingOption
    );

    const QStringList rawLines = krcSection.split(QRegularExpression(QStringLiteral(R"(\r\n|\r|\n)")));
    const int fileOffsetMs = prescanOffsetMs(rawLines);

    QStringList embeddedTranslations;
    QStringList embeddedRomaji;

    for (const QString& rawLine : rawLines) {
        const QString trimmed = rawLine.trimmed();
        const auto langMatch = langRe.match(trimmed);
        if (!langMatch.hasMatch()) {
            continue;
        }
        const QByteArray decodedJson = QByteArray::fromBase64(langMatch.captured(1).toLatin1());
        const QJsonDocument jdoc = QJsonDocument::fromJson(decodedJson);
        if (!jdoc.isObject()) {
            continue;
        }
        const QJsonArray contents = jdoc.object().value(QStringLiteral("content")).toArray();
        for (const auto& cv : contents) {
            const QJsonObject co = cv.toObject();
            const int type = co.value(QStringLiteral("type")).toInt(-1);
            const QJsonArray lyricArr = co.value(QStringLiteral("lyricContent")).toArray();
            if (type == 1 && embeddedTranslations.isEmpty()) {
                embeddedTranslations.reserve(lyricArr.size());
                for (const auto& lv : lyricArr) {
                    const QJsonArray segs = lv.toArray();
                    QString joined;
                    for (const auto& sv : segs) {
                        joined += sv.toString();
                    }
                    embeddedTranslations.push_back(joined.trimmed());
                }
            } else if (type == 0 && embeddedRomaji.isEmpty()) {
                embeddedRomaji.reserve(lyricArr.size());
                for (const auto& lv : lyricArr) {
                    const QJsonArray segs = lv.toArray();
                    QStringList parts;
                    bool hasInternalSpaces = false;
                    for (const auto& sv : segs) {
                        const QString s = sv.toString();
                        if (s.contains(QLatin1Char(' '))) hasInternalSpaces = true;
                        parts.push_back(s);
                    }
                    const QString joined = hasInternalSpaces
                                               ? parts.join(QString())
                                               : parts.join(QLatin1Char(' '));
                    embeddedRomaji.push_back(joined.simplified());
                }
            }
        }
    }

    // Parse every [lineStart,lineDur] line first so embedded [language:] array indices match 1-to-1
    int rawTimedIndex = 0;
    for (const QString& rawLine : rawLines) {
        const QString trimmed = rawLine.trimmed();
        if (trimmed.isEmpty()) continue;

        const auto lm = lineRe.match(trimmed);
        if (!lm.hasMatch()) continue;

        const int myRawIdx = rawTimedIndex++;
        const std::int64_t rawLineStart = lm.captured(1).toLongLong();
        const std::int64_t lineDur = lm.captured(2).toLongLong();
        const std::int64_t lineStart = std::max<std::int64_t>(0, rawLineStart - fileOffsetMs);
        const QString body = lm.captured(3);

        LyricLine line;
        line.startMs = lineStart;
        line.endMs = lineStart + std::max<std::int64_t>(200, lineDur);

        auto wit = wordRe.globalMatch(body);
        QString fullText;
        while (wit.hasNext()) {
            const auto wm = wit.next();
            const std::int64_t wordOffset = wm.captured(1).toLongLong();
            const std::int64_t wd = wm.captured(2).toLongLong();
            const QString wt = wm.captured(3);
            if (wt.isEmpty()) continue;

            const std::int64_t ws = std::max<std::int64_t>(0, rawLineStart + wordOffset - fileOffsetMs);
            LyricWord lw;
            lw.startMs = ws;
            lw.endMs = ws + std::max<std::int64_t>(45, wd);
            lw.text = wt;
            fullText += wt;
            line.words.push_back(std::move(lw));
        }

        if (line.words.isEmpty()) {
            line.text = body.trimmed();
        } else {
            line.text = fullText.trimmed();
            line.endMs = std::max(line.endMs, line.words.last().endMs);
        }

        if (myRawIdx < embeddedTranslations.size() && !embeddedTranslations[myRawIdx].isEmpty()) {
            line.translation = embeddedTranslations[myRawIdx];
        }
        if (myRawIdx < embeddedRomaji.size() && !embeddedRomaji[myRawIdx].isEmpty()) {
            line.romaji = embeddedRomaji[myRawIdx];
        }

        if (line.text.isEmpty() && line.words.isEmpty()) continue;
        doc.lines.push_back(std::move(line));
    }

    if (doc.lines.isEmpty()) {
        return {};
    }

    filterCreditLines(doc.lines);

    std::stable_sort(doc.lines.begin(), doc.lines.end(), [](const LyricLine& a, const LyricLine& b) {
        return a.startMs < b.startMs;
    });

    // Optional fallback sub-sections if embedded [language:] didn't supply them
    if (!tlyricSection.trimmed().isEmpty()) {
        attachSubLrc(doc.lines, tlyricSection, false, kSubLrcAttachToleranceMs);
    }
    if (!romaSection.trimmed().isEmpty()) {
        attachSubLrc(doc.lines, romaSection, true, kSubLrcAttachToleranceMs);
    }

    doc.offsetMs = fileOffsetMs;
    doc.isSynced = true;
    doc.format = LyricFormat::Krc;
    insertInterludes(doc);
    finalizeDocumentFlags(doc);
    synthesizeWordTimingsIfNeeded(doc);
    return doc;
}

LyricDocument LyricParser::parse(const QByteArray& rawData, const QString& fileHint) {
    if (rawData.size() > 4 && rawData.startsWith("krc1")) {
        const QString decodedKrc = decodeKrcBinary(rawData);
        if (!decodedKrc.isEmpty()) {
            LyricDocument krc = parseKrc(decodedKrc);
            if (!krc.isEmpty()) {
                return krc;
            }
        }
    }
    return parseText(decodeBytesToString(rawData), fileHint);
}

LyricDocument LyricParser::parseText(const QString& text, const QString& fileHint) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        return {};
    }

    const bool isTtmlHint = fileHint.endsWith(QStringLiteral(".ttml"), Qt::CaseInsensitive) ||
                            fileHint.endsWith(QStringLiteral(".xml"), Qt::CaseInsensitive);
    if (isTtmlHint || trimmed.contains(QStringLiteral("<tt"), Qt::CaseInsensitive)) {
        LyricDocument ttml = parseTtml(trimmed);
        if (!ttml.isEmpty()) {
            return ttml;
        }
    }

    static const QRegularExpression krcProbeRe(QStringLiteral(R"(\[\d+\s*,\s*\d+\]\s*<\d+\s*,\s*\d+\s*,\s*\d+>)"));
    const bool isKrcHint = fileHint.endsWith(QStringLiteral(".krc"), Qt::CaseInsensitive);
    if (isKrcHint || krcProbeRe.match(trimmed).hasMatch()) {
        LyricDocument krc = parseKrc(trimmed);
        if (!krc.isEmpty()) {
            return krc;
        }
    }

    static const QRegularExpression yrcProbeRe(QStringLiteral(R"(\[\d+\s*,\s*\d+\]\s*\(\d+\s*,\s*\d+\s*,\s*\d+\))"));
    const bool isYrcHint = fileHint.endsWith(QStringLiteral(".yrc"), Qt::CaseInsensitive);
    if (isYrcHint || yrcProbeRe.match(trimmed).hasMatch()) {
        LyricDocument yrc = parseYrc(trimmed);
        if (!yrc.isEmpty()) {
            return yrc;
        }
    }

    static const QRegularExpression qrcProbeRe(QStringLiteral(R"(\[\d+\s*,\s*\d+\][^\r\n\[\]]+\(\d+\s*,\s*\d+\))"));
    const bool isQrcHint = fileHint.endsWith(QStringLiteral(".qrc"), Qt::CaseInsensitive);
    if (isQrcHint ||
        trimmed.contains(QStringLiteral("LyricContent="), Qt::CaseInsensitive) ||
        qrcProbeRe.match(trimmed).hasMatch()) {
        LyricDocument qrc = parseQrc(trimmed);
        if (!qrc.isEmpty()) {
            return qrc;
        }
    }

    return parseLrcOrPlain(trimmed);
}

} // namespace lyrics
