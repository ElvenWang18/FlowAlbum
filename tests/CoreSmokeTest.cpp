#include "audio/BiquadEq.h"
#include "audio/GaplessAudioEngine.h"
#include "audio/PcmResampler44to48.h"
#include "audio/SpscRingBuffer.h"
#include "audio/UniversalTrackSource.h"
#include "cd/CdDriveReader.h"
#include "cd/CdMetadataLookup.h"
#include "cd/CdRipper.h"
#include "cd/CdTypes.h"
#include "core/BookletScanner.h"
#include "core/ColorExtractor.h"
#include "core/CueSheetParser.h"
#include "core/LibraryDatabase.h"
#include "core/LibraryScanner.h"
#include "core/MetadataReader.h"
#include "core/TagWriter.h"
#include "lyrics/LyricParser.h"
#include "lyrics/TextNormalizer.h"
#include "ui/AlbumListModel.h"
#include "ui/AudioOutputController.h"
#include "ui/EqController.h"
#include "ui/LyricModel.h"

#include <vector>

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

bool writeTestWav(const QString& path, double freqHz, double seconds, int sampleRate = 44100) {
    const std::uint16_t channels = 2;
    const std::uint16_t bitsPerSample = 16;
    const std::uint32_t numFrames = static_cast<std::uint32_t>(sampleRate * seconds);
    const std::uint32_t dataSize = numFrames * channels * (bitsPerSample / 8);
    const std::uint32_t byteRate = sampleRate * channels * (bitsPerSample / 8);
    const std::uint16_t blockAlign = channels * (bitsPerSample / 8);

    QByteArray wav;
    auto appendLE32 = [&wav](std::uint32_t v) {
        char b[4] = {
            static_cast<char>(v & 0xFF),
            static_cast<char>((v >> 8) & 0xFF),
            static_cast<char>((v >> 16) & 0xFF),
            static_cast<char>((v >> 24) & 0xFF)
        };
        wav.append(b, 4);
    };
    auto appendLE16 = [&wav](std::uint16_t v) {
        char b[2] = {
            static_cast<char>(v & 0xFF),
            static_cast<char>((v >> 8) & 0xFF)
        };
        wav.append(b, 2);
    };

    wav.append("RIFF", 4);
    appendLE32(36 + dataSize);
    wav.append("WAVE", 4);
    wav.append("fmt ", 4);
    appendLE32(16);
    appendLE16(1); // PCM
    appendLE16(channels);
    appendLE32(static_cast<std::uint32_t>(sampleRate));
    appendLE32(byteRate);
    appendLE16(blockAlign);
    appendLE16(bitsPerSample);
    wav.append("data", 4);
    appendLE32(dataSize);

    for (std::uint32_t i = 0; i < numFrames; ++i) {
        const double t = static_cast<double>(i) / sampleRate;
        const auto sample = static_cast<std::int16_t>(std::sin(2.0 * 3.14159265358979 * freqHz * t) * 8000.0);
        appendLE16(static_cast<std::uint16_t>(sample));
        appendLE16(static_cast<std::uint16_t>(sample));
    }

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        return false;
    }
    return f.write(wav) == wav.size();
}

bool writeDualToneCover(const QString& path, const QColor& leftColor, const QColor& rightColor, int size = 256) {
    QImage img(size, size, QImage::Format_RGB32);
    for (int y = 0; y < size; ++y) {
        auto* row = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < size; ++x) {
            const QColor& c = (x < size * 2 / 3) ? leftColor : rightColor;
            // Subtle deterministic noise so compressed PNG exceeds 8 KB when needed
            const int jitter = ((x * 37 + y * 17) % 15) - 7;
            row[x] = qRgb(std::clamp(c.red() + jitter, 0, 255),
                          std::clamp(c.green() + jitter, 0, 255),
                          std::clamp(c.blue() + jitter, 0, 255));
        }
    }
    return img.save(path, "PNG");
}

bool writeLargeFakeImage(const QString& path, std::uint8_t seed, int bytes = 12 * 1024) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    QByteArray data(bytes, static_cast<char>(seed));
    data[0] = static_cast<char>(seed ^ 0x5A);
    data[bytes - 1] = static_cast<char>(seed ^ 0xA5);
    return f.write(data) == data.size();
}

#define CHECK(cond, msg)                                                      \
    do {                                                                      \
        if (!(cond)) {                                                        \
            std::cerr << "[FAIL] " << msg << std::endl;                       \
            return 1;                                                         \
        }                                                                     \
    } while (false)

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);

    QTemporaryDir tempDir;
    CHECK(tempDir.isValid(), "Temporary directory creation failed");

    const QString root = tempDir.path();
    const QString album1Dir = root + QStringLiteral("/方大同/2007 - 未来");
    const QString album2Dir = root + QStringLiteral("/苏打绿/2007 - 无与伦比的美丽");
    QDir().mkpath(album1Dir);
    QDir().mkpath(album2Dir);

    CHECK(writeTestWav(album1Dir + QStringLiteral("/01 - Love Song.wav"), 440.0, 0.35), "Write track 1");
    CHECK(writeTestWav(album1Dir + QStringLiteral("/02 - 够不够.wav"), 523.25, 0.35), "Write track 2");
    CHECK(writeDualToneCover(album1Dir + QStringLiteral("/cover.png"), QColor("#D96B27"), QColor("#2A72C6")), "Write dual-tone cover 1");

    CHECK(writeTestWav(album2Dir + QStringLiteral("/01 - 游乐.wav"), 392.0, 0.35), "Write track 3");
    CHECK(writeDualToneCover(album2Dir + QStringLiteral("/cover.png"), QColor("#808080"), QColor("#505050")), "Write monochrome cover 2");

    // 1. Metadata & V0.2 4-Color Palette Extraction
    const auto meta = core::MetadataReader::read(album1Dir + QStringLiteral("/01 - Love Song.wav"));
    CHECK(meta.title == QStringLiteral("Love Song"), "Track title fallback");
    CHECK(meta.trackNumber == 1, "Track number fallback");
    CHECK(meta.album == QStringLiteral("未来"), "Album name fallback");
    CHECK(meta.artist == QStringLiteral("方大同"), "Artist fallback");
    CHECK(meta.year == 2007, "Year fallback");
    CHECK(meta.sampleRate == 44100 && meta.bitDepth == 16 && meta.durationMs >= 300, "WAV stream info");

    const auto palette4 = core::ColorExtractor::extractFromImage(album1Dir + QStringLiteral("/cover.png"));
    CHECK(palette4.accentHex.startsWith(QLatin1Char('#')) &&
          palette4.secondaryHex.startsWith(QLatin1Char('#')) &&
          palette4.highlightHex.startsWith(QLatin1Char('#')) &&
          palette4.ambientHex.startsWith(QLatin1Char('#')),
          "4-color palette extraction");
    CHECK(palette4.accentHex != palette4.secondaryHex, "Dual-tone cover yields distinct accent and secondary hues");

    const auto monoPalette = core::ColorExtractor::extractFromImage(album2Dir + QStringLiteral("/cover.png"));
    CHECK(monoPalette.accentHex == QStringLiteral("#B4C0D0") && monoPalette.ambientHex == QStringLiteral("#1B2029"),
          "Monochrome cover fallback palette");

    // 2. V0.1 -> V0.2 Backward-Compatible SQLite Migration Test
    const QString legacyDbPath = root + QStringLiteral("/legacy_v01.sqlite");
    {
        QSqlDatabase oldDb = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("legacy_seed_conn"));
        oldDb.setDatabaseName(legacyDbPath);
        CHECK(oldDb.open(), "Open synthetic V0.1 DB");
        QSqlQuery q(oldDb);
        CHECK(q.exec(QStringLiteral(R"(
            CREATE TABLE albums (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                title TEXT NOT NULL,
                artist TEXT NOT NULL,
                year INTEGER DEFAULT 0,
                folder_path TEXT NOT NULL UNIQUE,
                cover_path TEXT DEFAULT '',
                accent_color TEXT DEFAULT '#5A8AC6',
                ambient_color TEXT DEFAULT '#182230',
                is_favorite INTEGER DEFAULT 0,
                source_type TEXT DEFAULT 'local',
                track_count INTEGER DEFAULT 1,
                total_duration_ms INTEGER DEFAULT 1000,
                added_at INTEGER DEFAULT 0
            );
        )")), "Create V0.1 albums table");
        CHECK(q.exec(QStringLiteral(R"(
            CREATE TABLE tracks (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                album_id INTEGER NOT NULL,
                disc_number INTEGER DEFAULT 1,
                track_number INTEGER DEFAULT 1,
                title TEXT NOT NULL,
                artist TEXT NOT NULL,
                file_path TEXT NOT NULL UNIQUE,
                duration_ms INTEGER DEFAULT 1000,
                sample_rate INTEGER DEFAULT 44100,
                bit_depth INTEGER DEFAULT 16,
                codec TEXT DEFAULT 'WAV',
                is_loved INTEGER DEFAULT 0
            );
        )")), "Create V0.1 tracks table");
        CHECK(q.exec(QStringLiteral("INSERT INTO albums (title, artist, folder_path) VALUES ('OldAlbum', 'OldArtist', '/old/path');")),
              "Insert V0.1 album row");
        CHECK(q.exec(QStringLiteral("INSERT INTO tracks (album_id, title, artist, file_path) VALUES (1, 'OldTrack', 'OldArtist', '/old/path/01.wav');")),
              "Insert V0.1 track row");
        oldDb.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("legacy_seed_conn"));

    {
        core::LibraryDatabase migratedDb(legacyDbPath);
        CHECK(migratedDb.initialize(), "Migrate V0.1 DB to V0.2 schema");
        CHECK(migratedDb.updateAlbumPalette(1, palette4), "Update migrated album 4-color palette");
        const auto migratedAlbum = migratedDb.loadAlbumById(1);
        CHECK(migratedAlbum.secondaryColor == palette4.secondaryHex &&
              migratedAlbum.highlightColor == palette4.highlightHex,
              "Migrated palette persisted");

        CHECK(migratedDb.setTrackLyricOffset(1, -300), "Set track lyric offset on migrated DB");
        const auto migratedTracks = migratedDb.loadTracksForAlbum(1);
        CHECK(migratedTracks.size() == 1 && migratedTracks[0].lyricOffsetMs == -300, "Lyric offset persisted");

        core::UiPreferences prefs;
        prefs.desktopLyricEnabled = true;
        prefs.desktopLyricLocked = true;
        prefs.desktopLyricX = 320;
        prefs.desktopLyricY = 840;
        prefs.desktopLyricWidth = 900;
        prefs.desktopLyricFontSize = 30;
        prefs.showTranslation = false;
        prefs.showRomaji = true;
        prefs.albumViewMode = QStringLiteral("grid");
        CHECK(migratedDb.saveUiPreferences(prefs), "Save UI preferences");
        const auto loadedPrefs = migratedDb.loadUiPreferences();
        CHECK(loadedPrefs.desktopLyricEnabled && loadedPrefs.desktopLyricLocked &&
              loadedPrefs.desktopLyricX == 320 && loadedPrefs.desktopLyricY == 840 &&
              loadedPrefs.desktopLyricWidth == 900 && loadedPrefs.desktopLyricFontSize == 30 &&
              !loadedPrefs.showTranslation && loadedPrefs.showRomaji &&
              loadedPrefs.albumViewMode == QStringLiteral("grid"),
              "Restore UI preferences including albumViewMode");
    }

    // 3. Database + Async LibraryScanner (4 colors saved)
    core::LibraryDatabase db(root + QStringLiteral("/test_library.sqlite"));
    CHECK(db.initialize(), "SQLite init");

    core::LibraryScanner scanner(db, root + QStringLiteral("/covers"));
    QEventLoop scanLoop;
    int scannedAlbums = 0;
    int scannedTracks = 0;
    QObject::connect(&scanner, &core::LibraryScanner::scanFinished, &scanLoop, [&](int a, int t) {
        scannedAlbums = a;
        scannedTracks = t;
        scanLoop.quit();
    });
    scanner.scanFolderAsync(root);
    QTimer::singleShot(8000, &scanLoop, &QEventLoop::quit);
    scanLoop.exec();

    CHECK(scannedAlbums == 2 && scannedTracks == 3, "Scanner imported 2 albums and 3 tracks");
    auto albums = db.loadAllAlbums();
    CHECK(albums.size() == 2, "Loaded 2 albums from SQLite");
    CHECK(!albums[0].secondaryColor.isEmpty() && !albums[0].highlightColor.isEmpty(),
          "Scanner persisted 4-color palette");

    // 4. Favorite album sorting + single-track love + playback snapshot
    const auto secondAlbumId = albums[1].id;
    CHECK(db.setAlbumFavorite(secondAlbumId, true), "Mark favorite album");

    ui::AlbumListModel albumModel;
    albumModel.setAlbums(db.loadAllAlbums());
    CHECK(albumModel.rowCount() == 2, "AlbumListModel count");
    CHECK(albumModel.data(albumModel.index(0), ui::AlbumListModel::IdRole).toLongLong() == secondAlbumId,
          "Favorite album sorted first");

    // V0.2.5 groupedAlbums checks (FavoriteFirst -> "偏爱" + year; ArtistAsc -> artist groups)
    const auto favGroups = albumModel.groupedAlbums();
    CHECK(favGroups.size() == 2, "FavoriteFirst splits favorite and year groups");
    CHECK(favGroups[0].toMap().value(QStringLiteral("title")).toString() == QStringLiteral("偏爱"),
          "First group in FavoriteFirst is 偏爱");
    CHECK(favGroups[1].toMap().value(QStringLiteral("title")).toString() == QStringLiteral("2007"),
          "Second group in FavoriteFirst is year 2007");

    albumModel.setSortMode(static_cast<int>(core::AlbumSortMode::ArtistAsc));
    const auto artistGroups = albumModel.groupedAlbums();
    CHECK(artistGroups.size() == 2, "ArtistAsc groups by artist");
    albumModel.setSortMode(static_cast<int>(core::AlbumSortMode::FavoriteFirst));

    auto tracks = db.loadTracksForAlbum(albums[0].id);
    CHECK(!tracks.isEmpty(), "Album tracks loaded");
    CHECK(db.setTrackLoved(tracks[0].id, true), "Mark single track loved");
    CHECK(db.loadTracksForAlbum(albums[0].id)[0].isLoved, "Loved flag persisted");

    core::PlaybackSnapshot snap;
    snap.albumId = albums[0].id;
    snap.trackId = tracks[0].id;
    snap.positionMs = 12345;
    snap.volume = 0.72;
    CHECK(db.savePlaybackSnapshot(snap), "Save playback snapshot");
    const auto restored = db.loadPlaybackSnapshot();
    CHECK(restored.albumId == snap.albumId && restored.trackId == snap.trackId && restored.positionMs == 12345,
          "Restore playback snapshot");

    // 5. LyricParser: Dual-language LRC + [offset:] + Multi-tag expansion + Interlude
    const QString lrcSample = QStringLiteral(
        "[ti:Test]\n"
        "[offset:+500]\n"
        "[00:10.50]夜空ノムコウ\n"
        "[00:10.50]yozora no mukou\n"
        "[00:10.50]夜空的彼端\n"
        "[00:15.50][00:40.50]重复副歌\n"
    );
    const auto lrcDoc = lyrics::LyricParser::parseText(lrcSample, QStringLiteral("test.lrc"));
    CHECK(lrcDoc.isSynced && lrcDoc.hasTranslation && lrcDoc.hasRomaji, "LRC dual-language + romaji flags");
    CHECK(lrcDoc.lines.size() >= 4, "LRC includes intro interlude + expanded lines + mid interlude");
    CHECK(lrcDoc.lines[0].isInterlude && lrcDoc.lines[0].startMs == 0, "Long intro interlude inserted");
    CHECK(lrcDoc.lines[1].startMs == 10000, "[offset:+500] shifted 10500ms -> 10000ms");
    CHECK(lrcDoc.lines[1].text == QStringLiteral("夜空ノムコウ") &&
          lrcDoc.lines[1].romaji == QStringLiteral("yozora no mukou") &&
          lrcDoc.lines[1].translation == QStringLiteral("夜空的彼端"),
          "3-line same-timestamp merge (original + romaji + translation)");

    // 6. LyricParser: Enhanced LRC word-by-word (<mm:ss.xx>)
    const QString elrcSample = QStringLiteral(
        "[00:01.00]<00:01.00>Love <00:01.50>Song <00:02.10>forever<00:02.80>\n"
    );
    const auto elrcDoc = lyrics::LyricParser::parseText(elrcSample, QStringLiteral("test.elrc"));
    CHECK(elrcDoc.format == lyrics::LyricFormat::EnhancedLrc && elrcDoc.isWordByWord, "Enhanced LRC detected");
    CHECK(elrcDoc.lines.size() == 1 && elrcDoc.lines[0].words.size() == 3, "Enhanced LRC parsed 3 timed words");
    CHECK(elrcDoc.lines[0].words[0].startMs == 1000 && elrcDoc.lines[0].words[0].endMs == 1500, "Word 0 timing");
    CHECK(elrcDoc.lines[0].words[2].startMs == 2100 && elrcDoc.lines[0].words[2].endMs == 2800, "Word 2 trailing end timing");

    // 7. LyricParser: Apple Music TTML (word-by-word + head translations + transliterations + interlude)
    const QString ttmlSample = QStringLiteral(R"(
        <?xml version="1.0" encoding="UTF-8"?>
        <tt xmlns="http://www.w3.org/ns/ttml" xmlns:ttm="http://www.w3.org/ns/ttml#metadata" xmlns:itunes="http://music.apple.com/lyric-ttml-internal">
          <head>
            <metadata>
              <iTunesMetadata>
                <translations>
                  <translation xml:lang="zh-Hans">
                    <text for="L1">你好世界</text>
                  </translation>
                </translations>
                <transliterations>
                  <transliteration xml:lang="ja-Latn">
                    <text for="L1">konnichiwa sekai</text>
                  </transliteration>
                </transliterations>
              </iTunesMetadata>
            </metadata>
          </head>
          <body>
            <div>
              <p begin="00:02.000" end="00:04.500" itunes:key="L1">
                <span begin="00:02.000" end="00:03.200">こんにちは</span> <span begin="00:03.200" end="00:04.500">世界</span>
              </p>
              <p begin="00:15.000" end="00:18.000" itunes:key="L2">
                <span begin="00:15.000" end="00:18.000">再び</span>
                <span ttm:role="x-translation">再次相遇</span>
                <span ttm:role="x-roman">futatabi</span>
              </p>
            </div>
          </body>
        </tt>
    )");
    const auto ttmlDoc = lyrics::LyricParser::parseText(ttmlSample, QStringLiteral("song.ttml"));
    CHECK(ttmlDoc.format == lyrics::LyricFormat::Ttml && ttmlDoc.isWordByWord && ttmlDoc.hasTranslation && ttmlDoc.hasRomaji,
          "TTML format & feature flags");
    CHECK(ttmlDoc.lines.size() == 3, "TTML inserted interlude between 4.5s and 15.0s");
    CHECK(ttmlDoc.lines[0].words.size() == 2 && ttmlDoc.lines[0].translation == QStringLiteral("你好世界") &&
          ttmlDoc.lines[0].romaji == QStringLiteral("konnichiwa sekai"),
          "TTML line 1 words + head translation/romaji");
    CHECK(ttmlDoc.lines[1].isInterlude, "TTML middle interlude line");
    CHECK(ttmlDoc.lines[2].translation == QStringLiteral("再次相遇") && ttmlDoc.lines[2].romaji == QStringLiteral("futatabi"),
          "TTML inline ttm:role translation & romaji");

    // 8. LyricModel updates, offset shifting, and pre-built words list
    ui::LyricModel lyricModel;
    lyricModel.setDocument(ttmlDoc);
    CHECK(lyricModel.rowCount() == 3 && lyricModel.isWordByWord(), "LyricModel populated");
    lyricModel.updatePlaybackPosition(2500);
    CHECK(lyricModel.activeLineIndex() == 0 && lyricModel.activeLineWords().size() == 2, "LyricModel active line 0 + words");
    lyricModel.updatePlaybackPosition(9000);
    CHECK(lyricModel.activeLineIndex() == 1 && lyricModel.activeLineIsInterlude(), "LyricModel interlude active");
    lyricModel.setUserOffsetMs(6000); // effective = 9000 + 6000 = 15000 -> jumps to line 2
    CHECK(lyricModel.activeLineIndex() == 2 && lyricModel.activeLineTranslation() == QStringLiteral("再次相遇"),
          "LyricModel offset shifts active line");
    CHECK(lyricModel.seekTargetForLine(2) == 9000, "LyricModel seekTargetForLine compensates user offset");

    // 9. BookletScanner (subdirs, <8KB junk filter, fingerprint dedup, natural sort, sub-album protection)
    const QString bkRoot = root + QStringLiteral("/BookletAlbum");
    const QString bkScans = bkRoot + QStringLiteral("/Scans");
    const QString bkSubAlbum = bkRoot + QStringLiteral("/BonusDisc");
    QDir().mkpath(bkScans);
    QDir().mkpath(bkSubAlbum);

    const QString primaryCover = bkRoot + QStringLiteral("/cover.jpg");
    CHECK(writeLargeFakeImage(primaryCover, 0x11, 140 * 1024), "Write primary cover");
    CHECK(writeLargeFakeImage(bkScans + QStringLiteral("/cover_duplicate.jpg"), 0x11, 140 * 1024), "Write duplicate cover in Scans");
    CHECK(writeLargeFakeImage(bkScans + QStringLiteral("/tiny_thumb.jpg"), 0x22, 2048), "Write <8KB junk thumbnail");
    CHECK(writeLargeFakeImage(bkScans + QStringLiteral("/page10.jpg"), 0x33, 12 * 1024), "Write page10");
    CHECK(writeLargeFakeImage(bkScans + QStringLiteral("/page2.jpg"), 0x44, 12 * 1024), "Write page2");
    CHECK(writeLargeFakeImage(bkScans + QStringLiteral("/page1.jpg"), 0x55, 12 * 1024), "Write page1");
    CHECK(writeTestWav(bkSubAlbum + QStringLiteral("/01 - Bonus.wav"), 440.0, 0.2), "Write sub-album audio");
    CHECK(writeLargeFakeImage(bkSubAlbum + QStringLiteral("/bonus_cover.jpg"), 0x66, 12 * 1024), "Write sub-album cover");

    const auto bookletPages = core::BookletScanner::scanAlbumBooklet(bkRoot, primaryCover);
    CHECK(bookletPages.size() == 3, "BookletScanner returned exactly 3 valid unique pages");
    CHECK(bookletPages[0].fileName == QStringLiteral("page1.jpg") &&
          bookletPages[1].fileName == QStringLiteral("page2.jpg") &&
          bookletPages[2].fileName == QStringLiteral("page10.jpg"),
          "BookletScanner natural sort (page1 < page2 < page10) + dedup + sub-album skip");

    // 10. GaplessAudioEngine V0.2: interpolated clock, mute, canGoPrevious/Next
    audio::GaplessAudioEngine engine;
    if (engine.initialize()) {
        const auto album1Tracks = db.loadTracksForAlbum(
            albums[0].artist == QStringLiteral("方大同") ? albums[0].id : albums[1].id
        );
        CHECK(engine.loadAlbumQueue(album1Tracks, 0, 120, false), "GaplessAudioEngine load queue");
        CHECK(!engine.canGoPrevious() && engine.canGoNext(), "Track 0 navigation flags");
        CHECK(engine.interpolatedPositionMs() >= 100, "Interpolated position clock ready");
        engine.toggleMute();
        CHECK(engine.isMuted(), "Engine mute toggle on");
        engine.toggleMute();
        CHECK(!engine.isMuted(), "Engine mute toggle off");
        CHECK(engine.seekMs(200), "Engine seekMs");
        engine.shutdown();
    }

    // 11. Self-developed RBJ Biquad 10-band GEQ / PEQ DSP math verification
    {
        constexpr double kSr = 48000.0;
        constexpr std::uint32_t kFrames = 4800; // 100 ms sine wave
        auto measureGainDb = [&](audio::BiquadEq& eq, double testFreqHz) -> double {
            std::vector<float> buf(kFrames * 2, 0.0f);
            double inSq = 0.0;
            for (std::uint32_t i = 0; i < kFrames; ++i) {
                const float s = static_cast<float>(0.25 * std::sin(2.0 * 3.14159265358979 * testFreqHz * i / kSr));
                buf[i * 2] = s;
                buf[i * 2 + 1] = s;
                if (i >= kFrames / 2) inSq += static_cast<double>(s) * s;
            }
            eq.resetFilterMemory();
            eq.process(buf.data(), kFrames, 2);
            double outSq = 0.0;
            for (std::uint32_t i = kFrames / 2; i < kFrames; ++i) {
                outSq += static_cast<double>(buf[i * 2]) * buf[i * 2];
            }
            return 10.0 * std::log10(outSq / std::max(inSq, 1e-12));
        };

        audio::BiquadEq eq(kSr);
        audio::EqState st;
        st.enabled = true;
        st.mode = audio::EqMode::Graphic10;
        st.geqGainsDb[5] = 6.0; // Index 5 = 1000 Hz -> +6.0 dB
        eq.applyState(st);

        const double gainAt1k = measureGainDb(eq, 1000.0);
        const double gainAt100 = measureGainDb(eq, 100.0);
        CHECK(std::abs(gainAt1k - 6.0) < 0.25, "Biquad 1kHz +6dB peaking gain accurate");
        CHECK(std::abs(gainAt100) < 0.35, "Biquad 100Hz remains near 0dB");

        const auto curve = audio::BiquadEq::computeMagnitudeCurveDb(st, kSr, 128);
        CHECK(curve.size() == 128, "Magnitude curve size 128");

        // AutoEQ text parser verification
        const QString autoEqSample = QStringLiteral(
            "Preamp: -4.2 dB\n"
            "Filter 1: ON PK Fc 105 Hz Gain -2.3 dB Q 0.71\n"
            "Filter 2: ON LSC Fc 80 Hz Gain +3.5 dB Q 0.70\n"
            "Filter 3: OFF HSC Fc 9000 Hz Gain -1.5 dB Q 1.00\n"
        );
        double parsedPreamp = 0.0;
        QVector<audio::PeqBandConfig> parsedBands;
        CHECK(audio::BiquadEq::parseAutoEqText(autoEqSample, parsedPreamp, parsedBands), "AutoEQ parse succeeded");
        CHECK(std::abs(parsedPreamp - (-4.2)) < 0.01 && parsedBands.size() == 3, "AutoEQ preamp & 3 bands");
        CHECK(parsedBands[1].type == audio::FilterType::LowShelf && !parsedBands[2].enabled, "AutoEQ shelf & OFF flag");

        // EqController persistence round-trip via SQLite
        audio::GaplessAudioEngine eqEngine;
        ui::EqController eqCtrl(eqEngine);
        eqCtrl.initialize(&db);
        CHECK(eqCtrl.importAutoEqText(autoEqSample, QStringLiteral("TestHeadphone")), "EqController import & save");
        eqCtrl.saveNow();

        ui::EqController eqCtrlReloaded(eqEngine);
        eqCtrlReloaded.initialize(&db);
        CHECK(eqCtrlReloaded.enabled() && eqCtrlReloaded.mode() == QStringLiteral("peq") &&
              eqCtrlReloaded.activePreset() == QStringLiteral("TestHeadphone"),
              "EqController persisted & restored from SQLite");

        // 12. Dual-channel independent EQ A vs B & persistence
        eqCtrlReloaded.applyPresetToChannel(1, QStringLiteral("温润人声"));
        eqCtrlReloaded.saveNow();

        ui::EqController eqDualReload(eqEngine);
        eqDualReload.initialize(&db);
        CHECK(eqDualReload.primaryPresetName() == QStringLiteral("TestHeadphone"), "Channel A EQ preserved");
        CHECK(eqDualReload.secondaryPresetName() == QStringLiteral("温润人声") && eqDualReload.secondaryEnabled(),
              "Channel B independent EQ persisted & restored");

        // 13. Wait-free SPSC stereo ring buffer wrap-around integrity test
        audio::SpscStereoRingBuffer<64> ring;
        std::vector<float> src(48 * 2), dst(48 * 2);
        for (int i = 0; i < 48 * 2; ++i) src[i] = static_cast<float>(i) * 0.1f;
        CHECK(ring.writeFrames(src.data(), 48) == 48 && ring.availableToRead() == 48, "SPSC write 48 frames");
        CHECK(ring.readFrames(dst.data(), 32) == 32 && ring.availableToRead() == 16, "SPSC partial read 32");
        CHECK(ring.writeFrames(src.data(), 40) == 40 && ring.availableToRead() == 56, "SPSC wrap-around write 40");
        CHECK(ring.skipFrames(16) == 16 && ring.availableToRead() == 40, "SPSC drift skip 16");
        std::vector<float> tail(40 * 2);
        CHECK(ring.readFrames(tail.data(), 40) == 40 && std::abs(tail[0] - src[0]) < 1e-5f &&
              std::abs(tail[79] - src[79]) < 1e-5f, "SPSC wrap-around data exact");

        // 14. AudioOutputController device enumeration & SQLite config round-trip
        ui::AudioOutputController outCtrl(eqEngine);
        outCtrl.initialize(&db);
        CHECK(!outCtrl.deviceNames().isEmpty(), "WASAPI deviceNames includes default");
        outCtrl.setSecondaryVolume(0.65);
        outCtrl.setSecondaryDelayMs(45);
        outCtrl.saveNow();

        ui::AudioOutputController outCtrlReload(eqEngine);
        outCtrlReload.initialize(&db);
        CHECK(std::abs(outCtrlReload.secondaryVolume() - 0.65) < 0.01 && outCtrlReload.secondaryDelayMs() == 45,
              "AudioOutputController secondary volume & delay persisted");
        eqEngine.shutdown();
    }

    // 15. V0.4 MusicBrainz DiscID 804-byte canonical algorithm verification
    {
        // Known libdiscid reference vector (first=1, last=15, leadout=242457)
        const QVector<std::uint32_t> offsets = {
            150, 17835, 34400, 50472, 65015,
            81112, 95492, 111450, 128397, 146350,
            161802, 178735, 195140, 212437, 227735
        };
        const QString discId = cd::CdDriveReader::computeMusicBrainzDiscId(1, 15, 242457, offsets);
        CHECK(discId.size() == 28, "MusicBrainz DiscID length must be 28 chars");
        CHECK(!discId.contains(QLatin1Char('+')) && !discId.contains(QLatin1Char('/')) && !discId.contains(QLatin1Char('=')),
              "MusicBrainz DiscID uses '.', '_', '-' URL-safe substitutions");
        CHECK(discId.endsWith(QLatin1Char('-')), "20-byte SHA-1 Base64 always ends with '-' padding");

        // Independent recomputation verify (1-track minimal disc: first=1, last=1, leadout=15150, track1=150)
        const QString singleTrackId = cd::CdDriveReader::computeMusicBrainzDiscId(1, 1, 15150, {150});
        CHECK(singleTrackId.size() == 28 && singleTrackId != discId, "Single-track DiscID distinct and valid");
    }

    // 16. V0.4 Enhanced CD (CD-Extra) 11400-sector lead-out truncation test
    {
        QVector<cd::RawTrackEntry> raw;
        for (int t = 1; t <= 10; ++t) {
            raw.push_back(cd::RawTrackEntry{t, false, static_cast<std::uint32_t>(150 + (t - 1) * 18000)});
        }
        // Second-session trailing data track at offset 210000
        raw.push_back(cd::RawTrackEntry{11, true, 210000});
        raw.push_back(cd::RawTrackEntry{0xAA, false, 240000});

        cd::CdToc toc;
        QString err;
        CHECK(cd::CdDriveReader::buildTocFromRawEntries(raw, 11, true, toc, &err),
              "Enhanced CD TOC build succeeded");
        CHECK(toc.isEnhancedCd, "Enhanced CD flag set");
        CHECK(toc.tracks.size() == 10 && toc.lastTrack == 10, "Trailing data track stripped");
        const std::uint32_t expectedLeadOutLba = 210000u - cd::kEnhancedCdLeadoutGapSectors - cd::kCdPreGapSectors;
        CHECK(toc.leadOutLba == expectedLeadOutLba, "Enhanced CD lead-out subtracted 11400 sectors");
        CHECK(toc.tracks.last().endLba == expectedLeadOutLba, "Last audio track ends at corrected lead-out");
        CHECK(toc.discId.size() == 28, "Enhanced CD DiscID computed");
    }

    // 17. V0.4 Windows path segment sanitization test
    {
        CHECK(cd::sanitizeWindowsPathSegment(QStringLiteral("Track: 01 <Live> / \"Demo\"?*")) ==
                  QStringLiteral("Track_ 01 _Live_ _ _Demo___"),
              "Illegal Windows filename characters sanitized");
        CHECK(cd::sanitizeWindowsPathSegment(QStringLiteral("CON")) == QStringLiteral("_CON"),
              "Windows reserved device name CON escaped");
        CHECK(cd::sanitizeWindowsPathSegment(QStringLiteral("nul.txt")) == QStringLiteral("_nul.txt"),
              "Windows reserved device name with extension escaped");
        CHECK(cd::sanitizeWindowsPathSegment(QStringLiteral("...Album Name... ")) == QStringLiteral("Album Name"),
              "Leading/trailing dots and spaces trimmed");
        CHECK(cd::sanitizeWindowsPathSegment(QStringLiteral("   "), QStringLiteral("Fallback")) == QStringLiteral("Fallback"),
              "Blank input falls back cleanly");
    }

    // 18. V0.4 Native C++ WAV + LIST/INFO writer + 44.1k->48k PcmResampler test
    {
        const std::size_t frames44k = 4410; // 100 ms
        std::vector<std::int16_t> pcm(frames44k * 2);
        for (std::size_t i = 0; i < frames44k; ++i) {
            const auto s = static_cast<std::int16_t>(std::sin(2.0 * 3.14159265358979 * 440.0 * i / 44100.0) * 12000.0);
            pcm[i * 2] = s;
            pcm[i * 2 + 1] = s;
        }
        cd::WavTrackMeta wm;
        wm.title = QStringLiteral("测试音轨");
        wm.artist = QStringLiteral("测试歌手");
        wm.album = QStringLiteral("测试专辑");
        wm.year = 2026;
        wm.trackNumber = 1;
        const QString wavOut = root + QStringLiteral("/ripped_01.wav");
        CHECK(cd::CdRipper::writeWavFile(wavOut,
                                         reinterpret_cast<const std::uint8_t*>(pcm.data()),
                                         pcm.size() * sizeof(std::int16_t),
                                         wm),
              "Native WAV + LIST/INFO write succeeded");
        QFile wf(wavOut);
        CHECK(wf.open(QIODevice::ReadOnly), "Open written WAV");
        const QByteArray wavBytes = wf.readAll();
        CHECK(wavBytes.startsWith("RIFF") && wavBytes.contains("LIST") && wavBytes.contains("INFO") &&
                  wavBytes.contains("INAM"),
              "WAV contains RIFF header and LIST/INFO tags");
        const auto wavMeta = core::MetadataReader::read(wavOut);
        CHECK(wavMeta.sampleRate == 44100 && wavMeta.bitDepth == 16 && wavMeta.durationMs >= 90,
              "Written WAV readable by MetadataReader");

        audio::PcmResampler44to48 resampler;
        CHECK(resampler.initialize(), "PcmResampler44to48 init");
        std::vector<float> out48k(6000 * 2, 0.0f);
        std::uint64_t consumed = 0;
        const std::uint64_t outFrames = resampler.processS16ToF32(pcm.data(), frames44k, out48k.data(), 6000, &consumed);
        CHECK(outFrames >= 4600 && outFrames <= 5000 && consumed > 4000, "44.1k->48k resampler ratio accurate");
    }

    // 19. V0.4 Live Hardware Optical Drive Probe (READ-ONLY — NEVER ejects user's disc!)
    {
        const auto drives = cd::CdDriveReader::enumerateDrives();
        std::cout << "[CD-PROBE] Detected optical drives: " << drives.size() << std::endl;
        for (const auto& d : drives) {
            std::cout << "[CD-PROBE] Drive " << d.driveLetter.toStdString()
                      << " | Model: " << d.modelName.toStdString()
                      << " | MediaLoaded: " << (d.hasDisc ? "YES" : "NO") << std::endl;

            if (d.hasDisc) {
                cd::CdDriveReader reader;
                CHECK(reader.open(d.driveLetter), "Open loaded optical drive without UAC");
                cd::CdToc toc;
                QString tocErr;
                if (reader.readToc(toc, &tocErr)) {
                    const qint64 totalSec = toc.totalDurationMs() / 1000;
                    std::cout << "[CD-PROBE] >>> Audio CD Ready on " << toc.driveLetter.toStdString()
                              << " (" << toc.modelName.toStdString() << ")" << std::endl;
                    std::cout << "[CD-PROBE] >>> Tracks: " << toc.tracks.size()
                              << " | Total Duration: " << (totalSec / 60) << ":"
                              << (totalSec % 60 < 10 ? "0" : "") << (totalSec % 60)
                              << " | Enhanced CD: " << (toc.isEnhancedCd ? "YES" : "NO") << std::endl;
                    std::cout << "[CD-PROBE] >>> MusicBrainz DiscID: " << toc.discId.toStdString() << std::endl;
                    CHECK(toc.discId.size() == 28, "Live CD DiscID must be 28 chars");

                    // Read first 4 raw 2352-byte CDDA sectors of Track 1 (read-only verification)
                    constexpr std::uint32_t kProbeSectors = 4;
                    std::vector<std::uint8_t> rawBuf(kProbeSectors * cd::kCdSectorBytes, 0xFF);
                    std::uint32_t winErr = 0;
                    const bool rawOk = reader.readRawSectors(toc.tracks.first().startLba,
                                                             kProbeSectors,
                                                             rawBuf.data(),
                                                             &winErr);
                    CHECK(rawOk, "IOCTL_CDROM_RAW_READ Track 1 first 4 sectors succeeded");
                    bool allFF = true;
                    for (std::uint8_t b : rawBuf) {
                        if (b != 0xFF) {
                            allFF = false;
                            break;
                        }
                    }
                    CHECK(!allFF, "Raw CDDA sectors contain genuine PCM data (not uninitialized 0xFF)");
                    std::cout << "[CD-PROBE] >>> Raw CDDA Read OK: Track 1 LBA "
                              << toc.tracks.first().startLba
                              << " (" << kProbeSectors << " sectors = " << rawBuf.size() << " bytes)" << std::endl;
                } else {
                    std::cout << "[CD-PROBE] Non-audio or unreadable disc on "
                              << d.driveLetter.toStdString() << ": " << tocErr.toStdString() << std::endl;
                }
                reader.close();
            }
        }
    }

    // 20. Multi-CD Disc Auto-Matcher & Multi-Disc Cache Persistence
    {
        cd::CdToc tocDisc2;
        tocDisc2.discId = QStringLiteral("TestMultiCdDisc2Id0000000000");
        for (int i = 1; i <= 8; ++i) {
            cd::CdTrackToc tt;
            tt.trackNumber = i;
            tt.durationMs = (i == 1) ? 249000 : 210000;
            tocDisc2.tracks.push_back(tt);
        }

        cd::CdDiscTracklist d1;
        d1.discNumber = 1;
        for (int i = 1; i <= 16; ++i) {
            cd::CdReleaseTrack rt;
            rt.trackNumber = i;
            rt.title = QStringLiteral("D1 Track %1").arg(i);
            rt.durationMs = 240000;
            d1.tracks.push_back(rt);
        }
        cd::CdDiscTracklist d2;
        d2.discNumber = 2;
        for (int i = 1; i <= 8; ++i) {
            cd::CdReleaseTrack rt;
            rt.trackNumber = i;
            rt.title = QStringLiteral("D2 Track %1").arg(i);
            rt.durationMs = (i == 1) ? 248995 : 210000;
            d2.tracks.push_back(rt);
        }

        const int bestIdx = cd::CdMetadataLookup::pickBestDiscIndexForToc(tocDisc2, {d1, d2});
        CHECK(bestIdx == 1, "Multi-CD matcher auto-selects DISC 2 (8 tracks) over DISC 1 (16 tracks)");

        cd::CdMetadataLookup lookup(root + QStringLiteral("/cd_meta_test"));
        cd::CdMetadata m;
        m.discId = tocDisc2.discId;
        m.title = QStringLiteral("秋：故事 (苏打绿版)");
        m.artist = QStringLiteral("苏打绿");
        m.year = 2024;
        m.discNumber = 2;
        m.discTotal = 2;
        m.tracks = d2.tracks;
        m.availableDiscs = {d1, d2};
        CHECK(lookup.saveCachedMetadata(m), "Save multi-CD metadata cache");
        cd::CdMetadata loaded;
        CHECK(lookup.loadCachedMetadata(m.discId, loaded), "Load multi-CD metadata cache");
        CHECK(loaded.discNumber == 2 && loaded.discTotal == 2 && loaded.availableDiscs.size() == 2,
              "Multi-CD discNumber/discTotal/availableDiscs round-trip cleanly");
    }

    // 21. Universal Audio Format Recognition & NetEase YRC Word-by-Word Parser + Plain LRC Per-Char Pacing
    {
        for (const QString& ext : {QStringLiteral("flac"), QStringLiteral("wav"), QStringLiteral("mp3"),
                                   QStringLiteral("m4a"), QStringLiteral("aac"), QStringLiteral("alac"),
                                   QStringLiteral("ogg"), QStringLiteral("opus"), QStringLiteral("aiff"),
                                   QStringLiteral("ape"), QStringLiteral("wv"), QStringLiteral("wma"),
                                   QStringLiteral("dsf"), QStringLiteral("dff"), QStringLiteral("mka")}) {
            CHECK(core::MetadataReader::isSupportedAudioFile(QStringLiteral("test.") + ext),
                  "MetadataReader accepts universal audio format");
        }

        const QString yrcSample = QStringLiteral(
            "[9470,3110](9470,420,0)缠(9890,430,0)绵(10320,420,0)是(10740,450,0)首(11190,1390,0)诗\n"
            "[13090,2640](13090,320,0)很(13410,550,0)容(13960,460,0)易(14420,280,0)迷(14700,1030,0)失\n"
            "\n---TLYRIC---\n"
            "[00:09.47]Lingering love is a poem\n"
        );
        const auto yrcDoc = lyrics::LyricParser::parseText(yrcSample, QStringLiteral("test.yrc"));
        CHECK(yrcDoc.format == lyrics::LyricFormat::Yrc && yrcDoc.isSynced && yrcDoc.isWordByWord,
              "NetEase YRC word-by-word format detected");
        CHECK(yrcDoc.hasTranslation, "YRC merged bundled translation");
        bool foundPoemLine = false;
        for (const auto& l : yrcDoc.lines) {
            if (l.text == QStringLiteral("缠绵是首诗")) {
                foundPoemLine = true;
                CHECK(l.words.size() == 5 && l.words[0].startMs == 9470 && l.words[4].endMs == 12580,
                      "YRC parsed exact millisecond per-character timings");
                CHECK(l.translation == QStringLiteral("Lingering love is a poem"),
                      "YRC line attached translation accurately");
            }
        }
        CHECK(foundPoemLine, "YRC lyric line present");

        // Plain LRC also synthesizes natural per-character tokens for Apple Music lift-enlarge wave
        const QString plainSyncLrc = QStringLiteral("[00:10.00]故事从一片落叶开始\n[00:15.00]我好想你\n");
        const auto synthDoc = lyrics::LyricParser::parseText(plainSyncLrc, QStringLiteral("plain.lrc"));
        CHECK(synthDoc.format == lyrics::LyricFormat::Lrc && !synthDoc.isWordByWord,
              "Plain LRC keeps Lrc format flag");
        bool foundSynthWords = false;
        for (const auto& l : synthDoc.lines) {
            if (l.text == QStringLiteral("我好想你")) {
                foundSynthWords = (l.words.size() == 4);
            }
        }
        CHECK(foundSynthWords, "Plain LRC synthesizes per-character timing tokens for Apple Music animation");
    }

    // 22. V1.0 CUE Sheet Parser (multi-track virtual slicing + REM DATE + INDEX 01)
    {
        const QString cueDir = root + QStringLiteral("/CueAlbum");
        QDir().mkpath(cueDir);
        const QString cueWav = cueDir + QStringLiteral("/AutumnStory.wav");
        CHECK(writeTestWav(cueWav, 440.0, 1.2), "Write monolithic WAV for CUE test");

        const QString cuePath = cueDir + QStringLiteral("/AutumnStory.cue");
        QFile cf(cuePath);
        CHECK(cf.open(QIODevice::WriteOnly), "Create CUE file");
        const QByteArray cueContent = QStringLiteral(
            "REM DATE 2013\n"
            "PERFORMER \"苏打绿\"\n"
            "TITLE \"秋：故事\"\n"
            "FILE \"AutumnStory.wav\" WAVE\n"
            "  TRACK 01 AUDIO\n"
            "    TITLE \"故事\"\n"
            "    PERFORMER \"苏打绿\"\n"
            "    INDEX 01 00:00:00\n"
            "  TRACK 02 AUDIO\n"
            "    TITLE \"从一片落叶开始\"\n"
            "    PERFORMER \"苏打绿\"\n"
            "    INDEX 01 00:00:45\n"
        ).toUtf8();
        cf.write(cueContent);
        cf.close();

        core::CueSheetAlbum parsedCue;
        CHECK(core::CueSheetParser::parseCueFile(cuePath, parsedCue), "CueSheetParser parsed UTF-8 CUE");
        CHECK(parsedCue.title == QStringLiteral("秋：故事") && parsedCue.performer == QStringLiteral("苏打绿") && parsedCue.year == 2013,
              "CUE album title, performer & REM DATE");
        CHECK(parsedCue.tracks.size() == 2, "CUE parsed 2 tracks");
        CHECK(parsedCue.tracks[0].startMs == 0 && parsedCue.tracks[0].endMs == 600, "CUE track 1 range 0..600ms (45 frames = 600ms)");
        CHECK(parsedCue.tracks[1].startMs == 600 && parsedCue.tracks[1].endMs == 0, "CUE track 2 range 600ms..EOF");
    }

    // 23. V1.0 TextNormalizer (Traditional <-> Simplified, query cleaning, version tags)
    {
        CHECK(lyrics::TextNormalizer::toSimplified(QStringLiteral("蘇打綠 愛愛愛")) == QStringLiteral("苏打绿 爱爱爱"),
              "TextNormalizer Traditional -> Simplified");
        CHECK(lyrics::TextNormalizer::toTraditional(QStringLiteral("苏打绿 故事")) == QStringLiteral("蘇打綠 故事"),
              "TextNormalizer Simplified -> Traditional");
        CHECK(lyrics::TextNormalizer::cleanQueryTitle(QStringLiteral("01 - 愛愛愛 (Remastered)")) == QStringLiteral("爱爱爱"),
              "TextNormalizer strips track prefix & edition suffix");
        CHECK(lyrics::TextNormalizer::cleanQueryArtist(QStringLiteral("未知歌手")).isEmpty(),
              "TextNormalizer filters placeholder artist");
        CHECK(lyrics::TextNormalizer::detectVersionTag(QStringLiteral("爱爱爱 (Live版)")) == QStringLiteral("live"),
              "TextNormalizer detects live version tag");
    }

    // 24. V1.0 Multi-Source Word-by-Word Parsers (QQ QRC + Kugou KRC + YRC parenthesis + Chinese mode)
    {
        // QQ Music QRC word-by-word
        const QString qrcSample = QStringLiteral(
            "[1000,2500]故事(1000,900)从(1900,500)落叶(2400,1100)\n"
        );
        const auto qrcDoc = lyrics::LyricParser::parseText(qrcSample, QStringLiteral("song.qrc"));
        CHECK(qrcDoc.format == lyrics::LyricFormat::Qrc && qrcDoc.isSynced && qrcDoc.isWordByWord,
              "QQ Music QRC word-by-word format detected");
        CHECK(!qrcDoc.lines.isEmpty() && qrcDoc.lines[0].text == QStringLiteral("故事从落叶") &&
              qrcDoc.lines[0].words.size() == 3,
              "QRC parsed word timings cleanly");

        // Kugou KRC binary XOR + zlib decode + parse
        const QByteArray krcPlain = QStringLiteral("[2000,1800]<0,600,0>我<600,600,0>好<1200,600,0>想你\n").toUtf8();
        QByteArray qComp = qCompress(krcPlain, 6);
        QByteArray rawZlib = qComp.mid(4); // strip Qt 4-byte BE uncompressed length prefix
        static constexpr std::uint8_t kKrcKey[16] = {
            64, 71, 97, 119, 94, 50, 116, 71, 81, 54, 49, 45, 206, 210, 110, 105
        };
        QByteArray krcBin("krc1", 4);
        for (int i = 0; i < rawZlib.size(); ++i) {
            krcBin.append(static_cast<char>(static_cast<std::uint8_t>(rawZlib[i]) ^ kKrcKey[i % 16]));
        }
        const auto krcDoc = lyrics::LyricParser::parse(krcBin, QStringLiteral("song.krc"));
        CHECK(krcDoc.format == lyrics::LyricFormat::Krc && krcDoc.isSynced && krcDoc.isWordByWord,
              "Kugou KRC XOR+zlib decoded and parsed as word-by-word");
        bool foundKrcLine = false;
        for (const auto& l : krcDoc.lines) {
            if (l.text == QStringLiteral("我好想你")) {
                foundKrcLine = (l.words.size() == 3 && l.words[0].startMs == 2000 && l.words[2].endMs == 3800);
            }
        }
        CHECK(foundKrcLine, "KRC word timestamps accurate");

        // LyricModel Chinese mode (Original / Simplified / Traditional)
        ui::LyricModel cmModel;
        const auto tradDoc = lyrics::LyricParser::parseText(QStringLiteral("[00:01.00]蘇打綠的故事\n"), QStringLiteral("t.lrc"));
        cmModel.setDocument(tradDoc);
        cmModel.updatePlaybackPosition(1500);
        CHECK(cmModel.activeLineText() == QStringLiteral("蘇打綠的故事"), "LyricModel original preserves Traditional");
        cmModel.setChineseMode(QStringLiteral("simplified"));
        CHECK(cmModel.activeLineText() == QStringLiteral("苏打绿的故事"), "LyricModel simplified converts live");
        cmModel.setChineseMode(QStringLiteral("traditional"));
        CHECK(cmModel.activeLineText() == QStringLiteral("蘇打綠的故事"), "LyricModel traditional converts live");
    }

    // 25. V1.0 TagLib 2.0 Atomic TagWriter Round-Trip
    {
        CHECK(core::TagWriter::isAvailable(), "TagLib 2.0 TagWriter compiled and available");
        const QString tagWav = root + QStringLiteral("/taglib_roundtrip.wav");
        CHECK(writeTestWav(tagWav, 523.25, 0.35), "Write WAV for TagLib round-trip");
        core::TagWritePayload payload;
        payload.title = QStringLiteral("小情歌");
        payload.artist = QStringLiteral("苏打绿");
        payload.album = QStringLiteral("小宇宙");
        payload.albumArtist = QStringLiteral("苏打绿");
        payload.year = 2006;
        payload.trackNumber = 2;
        payload.discNumber = 1;
        QString writeErr;
        CHECK(core::TagWriter::writeTagsAtomic(tagWav, payload, &writeErr),
              ("TagWriter atomic write-back succeeded: " + writeErr.toStdString()));

        const auto readBack = core::MetadataReader::read(tagWav);
        CHECK(readBack.title == QStringLiteral("小情歌") &&
              readBack.artist == QStringLiteral("苏打绿") &&
              readBack.album == QStringLiteral("小宇宙") &&
              readBack.year == 2006 && readBack.trackNumber == 2,
              "TagLib 2.0 round-trip preserved Chinese title/artist/album/year/trackNumber");
    }

    // 26. V1.0 In-Process FFmpeg 9.1 Universal Probe & Streaming Decode + Seek
    {
        const QString ffWav = root + QStringLiteral("/ffmpeg_probe.wav");
        CHECK(writeTestWav(ffWav, 440.0, 0.8, 44100), "Write WAV for FFmpeg in-process test");
        std::int64_t ffDur = 0;
        int ffSr = 0;
        int ffBits = 0;
        CHECK(audio::probeAudioPropertiesUniversal(ffWav, ffDur, ffSr, ffBits), "Universal probe succeeded");
        CHECK(ffSr == 44100 && ffDur >= 750 && ffDur <= 850, "Universal probe duration & sample rate accurate");

        auto src = audio::openUniversalTrackSource(ffWav, 48000, 2, ffDur, true, 100, 600);
        CHECK(src != nullptr, "In-process FFmpeg universal track source opened with CUE range [100ms, 600ms)");
        std::vector<float> pcmOut(2048 * 2, 0.0f);
        bool reachedEof = false;
        bool isUnderrun = false;
        std::uint32_t got = 0;
        for (int attempt = 0; attempt < 100 && got == 0 && !reachedEof; ++attempt) {
            got = src->readFrames(pcmOut.data(), 2048, reachedEof, isUnderrun);
            if (got == 0) {
                QThread::msleep(5);
            }
        }
        CHECK(got > 0, "In-process FFmpeg decoded non-zero PCM frames");
        double energy = 0.0;
        for (std::uint32_t i = 0; i < got * 2; ++i) {
            energy += static_cast<double>(pcmOut[i]) * pcmOut[i];
        }
        CHECK(energy > 0.001, "In-process FFmpeg decoded real sine wave PCM energy");
        CHECK(src->seekToFrame(4800), "In-process FFmpeg seekToFrame succeeded");
        std::uint32_t gotAfterSeek = 0;
        reachedEof = false;
        for (int attempt = 0; attempt < 100 && gotAfterSeek == 0 && !reachedEof; ++attempt) {
            gotAfterSeek = src->readFrames(pcmOut.data(), 1024, reachedEof, isUnderrun);
            if (gotAfterSeek == 0) {
                QThread::msleep(5);
            }
        }
        CHECK(gotAfterSeek > 0, "In-process FFmpeg decoded PCM frames after seekToFrame");
    }

    std::cout << "[PASS] All FlowAlbum V1.0 universal FFmpeg, TagLib 2.0, CUE, 4-source lyrics, CDDA, dual-output, EQ & core checks passed!" << std::endl;
    return 0;
}
