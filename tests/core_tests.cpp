#include "service.h"
#include "collections.h"
#include <QtTest>
#include <clocale>

using namespace music;
class CoreTests : public QObject {
    Q_OBJECT
    static void wav(const QString &path, int seconds = 2, double frequency = 440) {
        QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly));
        QDataStream out(&file); out.setByteOrder(QDataStream::LittleEndian);
        quint32 length = 44100*2*seconds;
        out.writeRawData("RIFF",4); out << quint32(length+36); out.writeRawData("WAVEfmt ",8);
        out << quint32(16) << quint16(1) << quint16(1) << quint32(44100) << quint32(88200) << quint16(2) << quint16(16);
        out.writeRawData("data",4); out << length;
        for (quint32 i = 0; i < length/2; ++i) out << qint16(2000*std::sin(i*2*3.141592653589793*frequency/44100));
    }
    static QJsonObject metadata(const QString &path) {
        return {{"path",path},{"title","Test Song"},{"artist","Artist"},{"album","Album"},{"duration",2.0}};
    }
private slots:
    void runtimeLocale() {
        const QByteArray timeLocale(std::setlocale(LC_TIME, nullptr));
        // Recreate Qt's adoption of the launch environment, then initialize the
        // backend again. Run with LC_ALL=en_US.UTF-8 to cover the reported failure.
        std::setlocale(LC_NUMERIC, "");
        initializeRuntime();
        QCOMPARE(QByteArray(std::setlocale(LC_NUMERIC, nullptr)), QByteArray("C"));
        QCOMPARE(QByteArray(std::setlocale(LC_TIME, nullptr)), timeLocale);
    }
    void urls() {
        QCOMPARE(parseSource("https://youtu.be/abcdefghijk?t=3").url,QString("https://www.youtube.com/watch?v=abcdefghijk"));
        QCOMPARE(parseSource("https://music.youtube.com/watch?v=abcdefghijk&list=bad").id,QString("abcdefghijk"));
        QCOMPARE(parseSource("https://open.spotify.com/intl-en/track/0123456789012345678901?si=x").provider,QString("spotify"));
        for (auto url : {"http://youtube.com/watch?v=abcdefghijk","https://youtube.com.evil.test/watch?v=abcdefghijk","https://user@youtube.com/watch?v=abcdefghijk","file:///etc/passwd","https://music.apple.com/us/playlist/x/pl.0123","https://open.spotify.com/artist/0123456789012345678901","--exec=bad","https://youtube.com:443/watch?v=abcdefghijk"}) QVERIFY_EXCEPTION_THROWN(parseSource(url),Error);
    }
    void collectionLinks() {
        auto playlist = parseSource("https://open.spotify.com/playlist/0123456789012345678901?si=abc");
        QCOMPARE(playlist.kind,QString("playlist")); QCOMPARE(playlist.url,QString("https://open.spotify.com/playlist/0123456789012345678901"));
        QCOMPARE(parseSource("https://open.spotify.com/album/0123456789012345678901").kind,QString("album"));
        auto song = parseSource("https://music.apple.com/us/album/harbour-lights/900000001?i=900000011");
        QCOMPARE(song.provider,QString("apple")); QCOMPARE(song.kind,QString("track")); QCOMPARE(song.id,QString("900000011"));
        auto album = parseSource("https://music.apple.com/GB/album/harbour-lights/900000001");
        QCOMPARE(album.kind,QString("album")); QCOMPARE(album.country,QString("gb"));
        QCOMPARE(parseSource("https://www.youtube.com/playlist?list=PLfixture000").kind,QString("playlist"));
        QCOMPARE(parseSource("https://music.youtube.com/playlist?list=OLAK5uy_fixture00").kind,QString("album"));
        QCOMPARE(parseSource("https://soundcloud.com/someone/sets/a-set").kind,QString("playlist"));
    }
    static QByteArray fixture(const QString &name) { QFile f(QString(FIXTURES) + "/" + name); f.open(QIODevice::ReadOnly); return f.readAll(); }
    void collectionParsers() {
        auto playlist = parseSpotifyEmbed(fixture("spotify-playlist.html"));
        QCOMPARE(playlist["name"].toString(),QString("Night Drive"));
        auto items = playlist["items"].toArray(); QCOMPARE(items.size(),3);   // the podcast episode is skipped
        QCOMPARE(items[1].toObject()["artist"].toString(),QString("Polar, Low Tide"));
        QCOMPARE(items[1].toObject()["sourceUrl"].toString(),QString("https://open.spotify.com/track/2222222222222222222222"));
        QCOMPARE(items[0].toObject()["duration"].toDouble(),201.0);
        QCOMPARE(playlist["artworkUrl"].toString(),QString("https://image-cdn.example/playlist-640"));
        QVERIFY(!playlist["partial"].toBool());
        QCOMPARE(parseSpotifyEmbed(fixture("spotify-album.html"))["items"].toArray()[0].toObject()["album"].toString(),QString("Harbour Lights"));
        auto track = spotifyTrackMetadata(fixture("spotify-track.html"));
        QCOMPARE(track["artist"].toString(),QString("Aurora Lane, Polar")); QCOMPARE(track["date"].toString(),QString("2021-02-12"));
        QVERIFY_EXCEPTION_THROWN(parseSpotifyEmbed(fixture("spotify-track.html")),Error);
        QVERIFY_EXCEPTION_THROWN(parseSpotifyEmbed("<html>no data</html>"),Error);
        auto apple = parseItunesLookup(fixture("itunes-album.json"),"us");
        QCOMPARE(apple["name"].toString(),QString("Harbour Lights")); QCOMPARE(apple["items"].toArray().size(),2);
        auto first = apple["items"].toArray()[0].toObject();
        QCOMPARE(first["sourceUrl"].toString(),QString("https://music.apple.com/us/song/900000011"));
        QCOMPARE(first["trackNumber"].toString(),QString("1")); QCOMPARE(first["duration"].toDouble(),187.0);
        QVERIFY(first["artworkUrl"].toString().contains("600x600bb"));
        auto youtube = parseFlatPlaylist(fixture("youtube-playlist.json"),"youtube");
        QCOMPARE(youtube["items"].toArray().size(),2);   // private video skipped
        QCOMPARE(youtube["items"].toArray()[1].toObject()["sourceUrl"].toString(),QString("https://www.youtube.com/watch?v=ccccccccccc"));
    }
    void matching() {
        QJsonObject item{{"title","Glass Harbour - Remastered 2011"},{"artist","Polar, Low Tide"},{"duration",187.5}};
        QCOMPARE(searchQuery(item),QString("Polar Glass Harbour audio"));
        QJsonArray candidates{
            QJsonObject{{"id","aaaaaaaaaaa"},{"title","Glass Harbour (Live at Wembley)"},{"artist","Polar"},{"duration",240}},
            QJsonObject{{"id","bbbbbbbbbbb"},{"title","Glass Harbour"},{"artist","Polar - Topic"},{"duration",188}},
            QJsonObject{{"id","ccccccccccc"},{"title","Glass Harbour karaoke version"},{"artist","Sing Along"},{"duration",187}}};
        auto ranked = rankCandidates(item,candidates);
        QCOMPARE(ranked[0].toObject()["id"].toString(),QString("bbbbbbbbbbb"));
        QCOMPARE(matchConfidence(ranked),QString("high"));
        QCOMPARE(matchConfidence(rankCandidates(item,{candidates[0]})),QString("low"));
        QCOMPARE(matchConfidence({}),QString("none"));
        QCOMPARE(compareVersions("2024.04.09","2026.01.03"),-1);
        QCOMPARE(compareVersions("v0.2.0","0.2"),0);
        QCOMPARE(compareVersions("2025.10.22","2025.9.30"),1);
    }
    void collections() {
        auto executable = QDir(QCoreApplication::applicationDirPath()).filePath("fake_downloader");
#ifdef Q_OS_WIN
        executable += ".exe";
#endif
        qputenv("LOCALMUSIC_YT_DLP",executable.toUtf8());
        QTemporaryDir dir, web;
        // Spotify embed pages served from disk: <endpoint>/playlist/<id>.
        QDir(web.path()).mkpath("playlist");
        QFile::copy(QString(FIXTURES) + "/spotify-playlist.html",web.filePath("playlist/0123456789012345678901"));
        qputenv("LOCALMUSIC_SPOTIFY_EMBED_URL",QUrl::fromLocalFile(web.path()).toString().toUtf8());
        Library library(dir.path()); Jobs jobs(library);
        auto get = [&](const QJsonValue &id) { return jobs.call("jobs.get",{{"id",id}}).toObject(); };

        // Spotify playlist: every song is listed and matched, and nothing downloads before confirmation.
        QJsonValue id = jobs.call("imports.add",{{"url","https://open.spotify.com/playlist/0123456789012345678901"}}).toObject()["id"];
        QTRY_COMPARE_WITH_TIMEOUT(get(id)["state"].toString(),QString("awaiting_confirmation"),10000);
        auto job = get(id); QCOMPARE(job["type"].toString(),QString("collection")); QCOMPARE(job["name"].toString(),QString("Night Drive"));
        auto items = job["items"].toArray(); QCOMPARE(items.size(),3);
        for (const auto &v : items) { QCOMPARE(v.toObject()["state"].toString(),QString("matched")); QVERIFY(!v.toObject()["candidates"].toArray().isEmpty()); }
        QCOMPARE(library.list({})["total"].toInt(),0);
        QVERIFY_EXCEPTION_THROWN(jobs.call("imports.confirmCollection",{{"id",id},{"selections",QJsonArray{QJsonObject{{"index",0}}}}}),Error);   // no match chosen
        QVERIFY_EXCEPTION_THROWN(jobs.call("imports.confirmCollection",{{"id",id},{"selections",QJsonArray{QJsonObject{{"index",7},{"candidateId","abcdefghijk"}}}}}),Error);
        jobs.call("imports.searchItem",{{"id",id},{"index",2},{"query","Kites paper planes"}});
        QTRY_COMPARE_WITH_TIMEOUT(get(id)["items"].toArray()[2].toObject()["state"].toString(),QString("matched"),5000);
        QCOMPARE(get(id)["items"].toArray()[2].toObject()["query"].toString(),QString("Kites paper planes"));
        jobs.call("imports.confirmCollection",{{"id",id},{"selections",QJsonArray{QJsonObject{{"index",0},{"candidateId","abcdefghijk"}},QJsonObject{{"index",2},{"candidateId","abcdefghijk"}}}}});
        QTRY_COMPARE_WITH_TIMEOUT(get(id)["state"].toString(),QString("completed"),15000);
        items = get(id)["items"].toArray();
        QCOMPARE(items[0].toObject()["state"].toString(),QString("completed"));
        QCOMPARE(items[1].toObject()["state"].toString(),QString("skipped"));
        QCOMPARE(items[2].toObject()["state"].toString(),QString("completed"));
        QCOMPARE(library.list({})["total"].toInt(),2);
        auto first = library.track(items[0].toObject()["trackId"].toInteger());
        QCOMPARE(first["title"].toString(),QString("Northern Lights"));   // the playlist's metadata, not the video's
        QCOMPARE(first["artist"].toString(),QString("Aurora Lane"));

        // Importing it again: downloaded songs show as already in the library.
        id = jobs.call("imports.add",{{"url","https://open.spotify.com/playlist/0123456789012345678901"}}).toObject()["id"];
        QTRY_COMPARE_WITH_TIMEOUT(get(id)["state"].toString(),QString("awaiting_confirmation"),10000);
        QCOMPARE(get(id)["items"].toArray()[0].toObject()["state"].toString(),QString("in_library"));
        jobs.call("jobs.cancel",{{"id",id}});

        // YouTube playlist: no matching; one failing song does not fail the others.
        id = jobs.call("imports.add",{{"url","https://www.youtube.com/playlist?list=PLfixture000"}}).toObject()["id"];
        QTRY_COMPARE_WITH_TIMEOUT(get(id)["state"].toString(),QString("awaiting_confirmation"),10000);
        items = get(id)["items"].toArray(); QCOMPARE(items.size(),2);
        QCOMPARE(items[0].toObject()["state"].toString(),QString("ready")); QVERIFY(items[0].toObject()["selected"].toBool());
        jobs.call("imports.confirmCollection",{{"id",id},{"selections",QJsonArray{QJsonObject{{"index",0}},QJsonObject{{"index",1}}}}});
        QTRY_COMPARE_WITH_TIMEOUT(get(id)["state"].toString(),QString("completed"),15000);
        items = get(id)["items"].toArray();
        QCOMPARE(items[0].toObject()["state"].toString(),QString("completed"));
        QCOMPARE(items[1].toObject()["state"].toString(),QString("failed"));
        QCOMPARE(get(id)["failedCount"].toInt(),1);
        QCOMPARE(library.list({})["total"].toInt(),3);
        qunsetenv("LOCALMUSIC_YT_DLP"); qunsetenv("LOCALMUSIC_SPOTIFY_EMBED_URL");
    }
    void toolUpdates() {
#ifndef Q_OS_LINUX
        QSKIP("The fake yt-dlp release is a shell script");
#else
        QTemporaryDir dir, web; QDir root(web.path());
        auto asset = QSysInfo::currentCpuArchitecture() == "arm64" ? QString("yt-dlp_linux_aarch64") : QString("yt-dlp_linux");
        auto write = [&](const QString &name, const QByteArray &bytes) { root.mkpath(QFileInfo(root.filePath(name)).path()); QFile f(root.filePath(name)); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(bytes); };
        const QByteArray binary = "#!/bin/sh\necho 2099.01.01\n";
        write("files/" + asset, binary);
        auto sums = [&](const QByteArray &hash) { write("files/SHA2-256SUMS", hash + "  " + asset.toUtf8() + "\nabc  yt-dlp.exe\n"); };
        sums(QCryptographicHash::hash(binary,QCryptographicHash::Sha256).toHex());
        auto file = [&](const QString &name) { return QUrl::fromLocalFile(root.filePath("files/" + name)).toString(); };
        write("repos/yt-dlp/yt-dlp/releases/latest", QJsonDocument(QJsonObject{{"tag_name","2099.01.01"},{"assets",QJsonArray{
            QJsonObject{{"name",asset},{"browser_download_url",file(asset)}},QJsonObject{{"name","SHA2-256SUMS"},{"browser_download_url",file("SHA2-256SUMS")}}}}}).toJson());
        write("repos/someone/localmusic/releases/latest", QJsonDocument(QJsonObject{{"tag_name","v0.3.0"},{"name","0.3.0"},{"html_url","https://github.com/someone/localmusic/releases/tag/v0.3.0"}}).toJson());
        qputenv("LOCALMUSIC_GITHUB_API_URL",QUrl::fromLocalFile(web.path()).toString().toUtf8());
        qunsetenv("LOCALMUSIC_YT_DLP");
        Library library(dir.path()); Jobs jobs(library);
        auto finished = [&](const QJsonObject &job) -> QJsonObject {
            QJsonValue id = job["id"];
            if (!QTest::qWaitFor([&] { auto state = jobs.call("jobs.get",{{"id",id}}).toObject()["state"].toString(); return state == "completed" || state == "failed"; },10000))
                qWarning("tools job did not finish within 10 s");   // the state checks that follow then fail with the details
            return jobs.call("jobs.get",{{"id",id}}).toObject();
        };
        auto check = finished(jobs.call("tools.check",{{"repository","someone/localmusic"}}).toObject());
        QCOMPARE(check["state"].toString(),QString("completed"));
        QCOMPARE(check["ytDlp"].toObject()["latest"].toString(),QString("2099.01.01"));
        QCOMPARE(check["app"].toObject()["latest"].toString(),QString("v0.3.0"));
        if (check["ytDlp"].toObject()["source"] == "system") QVERIFY(check["ytDlp"].toObject()["outdated"].toBool());

        sums(QByteArray(64,'0'));   // a tampered or corrupted download is never installed
        auto bad = finished(jobs.call("tools.update",{}).toObject());
        QCOMPARE(bad["error"].toObject()["code"].toString(),QString("checksum_mismatch"));
        QVERIFY(!QFileInfo::exists(managedToolPath("yt-dlp")));

        sums(QCryptographicHash::hash(binary,QCryptographicHash::Sha256).toHex());
        auto good = finished(jobs.call("tools.update",{}).toObject());
        QCOMPARE(good["state"].toString(),QString("completed")); QCOMPARE(good["installed"].toString(),QString("2099.01.01"));
        QCOMPARE(locateTool("yt-dlp").source,QString("managed"));
        auto after = finished(jobs.call("tools.check",{}).toObject());
        QCOMPARE(after["ytDlp"].toObject()["installed"].toString(),QString("2099.01.01"));
        QVERIFY(!after["ytDlp"].toObject()["outdated"].toBool());
        QVERIFY(!after.contains("app"));
        qunsetenv("LOCALMUSIC_GITHUB_API_URL");
        setManagedToolDirectory({});
#endif
    }
    void outdatedDetection() {
        qputenv("LOCALMUSIC_YT_DLP",QDir(QCoreApplication::applicationDirPath()).filePath("fake_downloader").toUtf8());
        QTemporaryDir dir; Library library(dir.path()); Jobs jobs(library);
        QJsonValue id = jobs.call("imports.add",{{"url","https://youtu.be/outdatedxxx"}}).toObject()["id"];
        QTRY_COMPARE_WITH_TIMEOUT(jobs.call("jobs.get",{{"id",id}}).toObject()["state"].toString(),QString("failed"),5000);
        QCOMPARE(jobs.call("jobs.get",{{"id",id}}).toObject()["error"].toObject()["code"].toString(),QString("downloader_outdated"));
        qunsetenv("LOCALMUSIC_YT_DLP");
    }
    void database() {
        QTemporaryDir dir; auto path = dir.filePath("music ' unicode café.wav"); wav(path);
        qint64 id;
        {
            Library library(dir.path()); id = library.upsert(metadata(path));
            QCOMPARE(library.upsert(metadata(path)),id);
            QCOMPARE(library.list({})["total"].toInt(),1);
            library.call("library.like",{{"id",id},{"liked",true}});
            library.call("library.update",{{"id",id},{"fields",QJsonObject{{"title","Corrected title"}}}});
            library.upsert(metadata(path));
            QCOMPARE(library.track(id)["title"].toString(),QString("Corrected title"));
            QCOMPARE(library.list({{"liked",true}})["total"].toInt(),1);
            QCOMPARE(library.list({{"search","%"}})["total"].toInt(),0);
            auto playlist = library.call("playlists.create",{{"name","Favorites"}}).toObject();
            auto pid = playlist["id"];
            library.call("playlists.setTracks",{{"id",pid},{"tracks",QJsonArray{id,id}}});
            QVERIFY_EXCEPTION_THROWN(library.call("playlists.setTracks",{{"id",pid},{"tracks",QJsonArray{id,9999}}}),Error);
            QCOMPARE(library.call("playlists.get",{{"id",pid}}).toObject()["items"].toArray().size(),2);
        }
        {
            Library library(dir.path()); QCOMPARE(library.track(id)["liked"].toInt(),1);
            library.call("library.remove",{{"id",id}}); QVERIFY(QFileInfo::exists(path));
            QCOMPARE(library.rows("SELECT * FROM playlist_tracks").size(),0);
        }
    }
    void metadataParsing() {
        auto probe = QJsonObject{{"format",QJsonObject{{"duration","2.5"},{"tags",QJsonObject{{"TITLE","Tagged"},{"ARTIST","Someone"}}}}},
                                 {"streams",QJsonArray{QJsonObject{{"codec_type","audio"},{"codec_name","flac"}}}}};
        QCOMPARE(probeMetadata(probe,"/tmp/music.flac")["title"].toString(),QString("Tagged"));
        QVERIFY_EXCEPTION_THROWN(probeMetadata({},"x"),Error);
    }
    void scanAndPlayback() {
        QTemporaryDir data, media; auto first = media.filePath("one.wav"); auto second = media.filePath("two.wav"); wav(first); wav(second);
        QFile bad(media.filePath("broken.mp3")); QVERIFY(bad.open(QIODevice::WriteOnly)); bad.write("not music"); bad.close();
        Service service(data.path(),true);
        auto scan = service.call("library.scan",{{"path",media.path()}}).toObject(); QJsonValue jobId = scan["id"];
        QTRY_COMPARE_WITH_TIMEOUT(service.call("jobs.get",{{"id",jobId}}).toObject()["state"].toString(),QString("completed"),15000);
        auto result = service.call("jobs.get",{{"id",jobId}}).toObject(); QCOMPARE(result["imported"].toInt(),2); QCOMPARE(result["failed"].toInt(),1);
        auto tracks = service.call("library.list",{}).toObject()["items"].toArray(); QCOMPARE(tracks.size(),2);
        QJsonValue id = tracks[0].toObject()["id"], id2 = tracks[1].toObject()["id"];
        service.call("queue.set",{{"tracks",QJsonArray{id,id2}},{"play",true}});
        QTRY_COMPARE_WITH_TIMEOUT(service.call("player.state",{}).toObject()["status"].toString(),QString("playing"),5000);
        service.call("player.pause",{});
        QTRY_VERIFY(service.call("player.state",{}).toObject()["paused"].toBool());
        service.call("player.seek",{{"position",0.7}});
        QTRY_VERIFY(std::abs(service.call("player.state",{}).toObject()["position"].toDouble()-0.7) < 0.1);
        service.call("player.volume",{{"volume",35}});
        QCOMPARE(service.call("player.state",{}).toObject()["volume"].toInt(),35);
        QVERIFY_EXCEPTION_THROWN(service.call("player.volume",{{"volume",101}}),Error);
        service.call("player.shuffle",{{"enabled",true}}); service.call("player.shuffle",{{"enabled",false}});
        QCOMPARE(service.call("player.state",{}).toObject()["trackId"],id);
        service.call("queue.move",{{"from",0},{"to",1}});
        QCOMPARE(service.call("player.state",{}).toObject()["trackId"],id);
        QCOMPARE(service.call("player.state",{}).toObject()["queueIndex"].toInt(),1);
        service.call("queue.move",{{"from",1},{"to",0}});
        service.call("player.play",{});
        QTRY_COMPARE_WITH_TIMEOUT(service.call("player.state",{}).toObject()["trackId"],id2,6000);
        service.call("player.stop",{});
        scan = service.call("library.scan",{{"path",media.path()}}).toObject(); jobId = scan["id"];
        QTRY_COMPARE_WITH_TIMEOUT(service.call("jobs.get",{{"id",jobId}}).toObject()["state"].toString(),QString("completed"),15000);
        QCOMPARE(service.call("jobs.get",{{"id",jobId}}).toObject()["skipped"].toInt(),2);
        QVERIFY(QFile::remove(first));
        scan = service.call("library.scan",{{"path",media.path()}}).toObject(); jobId = scan["id"];
        QTRY_COMPARE_WITH_TIMEOUT(service.call("jobs.get",{{"id",jobId}}).toObject()["state"].toString(),QString("completed"),15000);
        QCOMPARE(service.call("library.list",{}).toObject()["total"].toInt(),1);
        QCOMPARE(service.call("library.list",{{"includeMissing",true}}).toObject()["total"].toInt(),2);
        service.call("queue.remove",{{"index",0}});
        QCOMPARE(service.call("player.state",{}).toObject()["queue"].toArray().size(),1);
        service.call("library.remove",{{"id",id2}});
        QCOMPARE(service.call("player.state",{}).toObject()["queue"].toArray().size(),0);
    }
    void confirmationAndRecovery() {
        QTemporaryDir dir;
        {
            Library library(dir.path());
            library.saveJob({{"id","pending"},{"type","import"},{"state","awaiting_confirmation"},{"url","https://open.spotify.com/track/0123456789012345678901"},{"candidates",QJsonArray{QJsonObject{{"id","abcdefghijk"},{"url","https://www.youtube.com/watch?v=abcdefghijk"}}}}});
            library.saveJob({{"id","running"},{"type","import"},{"state","downloading"}});
        }
        Library library(dir.path()); Jobs jobs(library);
        QCOMPARE(jobs.call("jobs.get",{{"id","running"}}).toObject()["state"].toString(),QString("interrupted"));
        QVERIFY_EXCEPTION_THROWN(jobs.call("imports.confirm",{{"id","pending"},{"candidateId","not-a-candidate"}}),Error);
        QCOMPARE(jobs.call("jobs.get",{{"id","pending"}}).toObject()["state"].toString(),QString("awaiting_confirmation"));
        jobs.call("jobs.cancel",{{"id","pending"}});
        QCOMPARE(jobs.call("jobs.get",{{"id","pending"}}).toObject()["state"].toString(),QString("cancelled"));
        QVERIFY_EXCEPTION_THROWN(jobs.call("imports.confirm",{{"id","pending"},{"candidateId","abcdefghijk"}}),Error);
    }
    void downloads() {
        auto executable = QDir(QCoreApplication::applicationDirPath()).filePath("fake_downloader");
#ifdef Q_OS_WIN
        executable += ".exe";
#endif
        qputenv("LOCALMUSIC_YT_DLP",executable.toUtf8());
        QTemporaryDir dir;
        Library library(dir.path());
        auto original = QJsonObject{{"id","spotify"},{"type","import"},{"state","awaiting_confirmation"},
            {"url","https://open.spotify.com/track/0123456789012345678901"},
            {"metadata",QJsonObject{{"title","Spotify Title"},{"artist","Spotify Artist"},{"duration",99}}},
            {"candidates",QJsonArray{QJsonObject{{"id","abcdefghijk"},{"url","https://www.youtube.com/watch?v=abcdefghijk"}}}}};
        library.saveJob(original); Jobs jobs(library);
        // Search produces candidates but must never add a library entry.
        jobs.call("imports.search",{{"id","spotify"},{"query","Refined artist title"}});
        QTRY_COMPARE_WITH_TIMEOUT(jobs.call("jobs.get",{{"id","spotify"}}).toObject()["state"].toString(),QString("awaiting_confirmation"),5000);
        QCOMPARE(library.list({})["total"].toInt(),0);
        jobs.call("imports.confirm",{{"id","spotify"},{"candidateId","abcdefghijk"}});
        QTRY_COMPARE_WITH_TIMEOUT(jobs.call("jobs.get",{{"id","spotify"}}).toObject()["state"].toString(),QString("completed"),10000);
        auto tracks = library.list({})["items"].toArray(); QCOMPARE(tracks.size(),1);
        auto track = tracks[0].toObject(); QCOMPARE(track["title"].toString(),QString("Spotify Title"));
        QCOMPARE(track["artist"].toString(),QString("Spotify Artist"));
        QCOMPARE(track["duration"].toDouble(),1.0); // Actual audio duration wins over match metadata.
        QVERIFY(QFileInfo::exists(track["path"].toString()));
        auto second = jobs.call("imports.add",{{"url","https://youtu.be/abcdefghijk"}}).toObject(); QJsonValue secondId = second["id"];
        QTRY_COMPARE_WITH_TIMEOUT(jobs.call("jobs.get",{{"id",secondId}}).toObject()["state"].toString(),QString("completed"),10000);
        auto duplicate = jobs.call("imports.add",{{"url","https://youtube.com/watch?v=abcdefghijk&t=3"}}).toObject();
        QCOMPARE(duplicate["state"].toString(),QString("completed")); QVERIFY(duplicate["duplicate"].toBool());
        QCOMPARE(library.list({})["total"].toInt(),2);
        auto failure = jobs.call("imports.add",{{"url","https://youtu.be/failfailfai"}}).toObject(); QJsonValue failureId = failure["id"];
        QTRY_COMPARE_WITH_TIMEOUT(jobs.call("jobs.get",{{"id",failureId}}).toObject()["state"].toString(),QString("failed"),5000);
        QCOMPARE(library.list({})["total"].toInt(),2);
        auto slow = jobs.call("imports.add",{{"url","https://youtu.be/slowslowslo"}}).toObject(); QJsonValue slowId = slow["id"];
        jobs.call("jobs.cancel",{{"id",slowId}});
        QTest::qWait(100);
        QCOMPARE(jobs.call("jobs.get",{{"id",slowId}}).toObject()["state"].toString(),QString("cancelled"));
        QCOMPARE(library.list({})["total"].toInt(),2);
        jobs.call("jobs.clear",{{"id",slowId}});
        QVERIFY_EXCEPTION_THROWN(jobs.call("jobs.get",{{"id",slowId}}),Error);
        jobs.call("jobs.clear",{{"id",secondId}});
        QCOMPARE(library.list({})["total"].toInt(),2);
        qunsetenv("LOCALMUSIC_YT_DLP");
    }
    void sessionRestore() {
        QTemporaryDir dir; auto path = dir.filePath("resume.wav"); wav(path,5);
        {
            Library library(dir.path()); auto id = library.upsert(metadata(path)); Player player(library,true);
            player.call("queue.set",{{"tracks",QJsonArray{id}},{"play",true}});
            QTRY_COMPARE_WITH_TIMEOUT(player.state()["status"].toString(),QString("playing"),5000);
            player.call("player.seek",{{"position",1.0}}); player.call("player.pause",{});
            QTRY_VERIFY(player.state()["position"].toDouble() >= 0.9);
            player.call("player.volume",{{"volume",23}}); player.call("player.repeat",{{"mode","all"}});
        }
        {
            Library library(dir.path()); Player player(library,true);
            QTRY_COMPARE_WITH_TIMEOUT(player.state()["status"].toString(),QString("paused"),5000);
            QTRY_VERIFY(player.state()["position"].toDouble() >= 0.9);
            QCOMPARE(player.state()["volume"].toInt(),23); QCOMPARE(player.state()["repeat"].toString(),QString("all"));
        }
    }
    void spectrum() {
        QTemporaryDir dir; auto tone = dir.filePath("tone.wav"), silence = dir.filePath("silence.wav");
        wav(tone,6); wav(silence,6,0);
        Library library(dir.path()); auto toneId = library.upsert(metadata(tone)), silenceId = library.upsert(metadata(silence));
        Player player(library,true); Spectrum spectrum(library,player);
        auto empty = spectrum.call("analysis.enable",{{"enabled",true}}).toObject();
        QCOMPARE(empty["energy"].toDouble(),0.0); QCOMPARE(empty["bands"].toArray().size(),48);
        player.call("queue.set",{{"tracks",QJsonArray{toneId}},{"play",true}});
        QTRY_VERIFY_WITH_TIMEOUT(spectrum.call("analysis.state",{}).toObject()["ready"].toBool(),5000);
        QTRY_VERIFY(spectrum.call("analysis.state",{}).toObject()["energy"].toDouble() > 0);
        auto levels = spectrum.call("analysis.state",{}).toObject()["bands"].toArray();
        int peak = 0; for (int i = 1; i < levels.size(); ++i) if (levels[i].toDouble() > levels[peak].toDouble()) peak = i;
        double low = 30*std::pow(16000.0/30,double(peak)/48);
        double high = 30*std::pow(16000.0/30,double(peak+1)/48);
        QVERIFY2(low < 470 && high > 410,"FFT peak must be near the generated 440 Hz tone");
        player.call("player.pause",{});
        QCOMPARE(spectrum.call("analysis.state",{}).toObject()["energy"].toDouble(),0.0);
        player.call("player.seek",{{"position",1.0}});
        QTRY_VERIFY(player.state()["position"].toDouble() >= 0.9);
        QCOMPARE(spectrum.call("analysis.state",{}).toObject()["energy"].toDouble(),0.0);
        player.call("queue.set",{{"tracks",QJsonArray{silenceId}},{"play",true}});
        QTRY_VERIFY_WITH_TIMEOUT(spectrum.call("analysis.state",{}).toObject()["complete"].toBool(),5000);
        QCOMPARE(spectrum.call("analysis.state",{}).toObject()["energy"].toDouble(),0.0);
        player.call("player.stop",{});
        QCOMPARE(spectrum.call("analysis.state",{}).toObject()["energy"].toDouble(),0.0);
        spectrum.call("analysis.enable",{{"enabled",false}});
        QVERIFY(!spectrum.call("analysis.state",{}).toObject()["enabled"].toBool());
    }
    void embeddedArtwork() {
        QTemporaryDir dir, media; auto source = media.filePath("source.wav"); wav(source);
        auto picture = media.filePath("cover.ppm"); QFile image(picture); QVERIFY(image.open(QIODevice::WriteOnly));
        image.write("P6\n2 2\n255\n"); image.write(QByteArray(12,char(127))); image.close();
        auto tagged = media.filePath("tagged.mp3");
        QProcess ffmpeg;
        ffmpeg.start(toolPath("ffmpeg"),{"-nostdin","-v","error","-i",source,"-i",picture,"-map","0:a","-map","1:v","-c:a","libmp3lame","-c:v","png","-disposition:v","attached_pic","-metadata","title=Artwork fixture","-y",tagged});
        QVERIFY(ffmpeg.waitForFinished(10000)); QCOMPARE(ffmpeg.exitCode(),0);
        Library library(dir.path()); Jobs jobs(library);
        auto scan = jobs.call("library.scan",{{"path",tagged}}).toObject(); QJsonValue scanId = scan["id"];
        QTRY_COMPARE_WITH_TIMEOUT(jobs.call("jobs.get",{{"id",scanId}}).toObject()["state"].toString(),QString("completed"),10000);
        auto row = library.list({})["items"].toArray()[0].toObject();
        QVERIFY(row["metadata"].toObject()["hasEmbeddedArtwork"].toBool());
        auto artwork = jobs.call("library.artwork",{{"id",row["id"]}}).toObject(); QJsonValue artworkId = artwork["id"];
        QTRY_COMPARE_WITH_TIMEOUT(jobs.call("jobs.get",{{"id",artworkId}}).toObject()["state"].toString(),QString("completed"),10000);
        auto path = jobs.call("jobs.get",{{"id",artworkId}}).toObject()["path"].toString();
        QFile result(path); QVERIFY(result.open(QIODevice::ReadOnly)); QCOMPARE(result.read(8),QByteArray::fromHex("89504e470d0a1a0a"));
        QCOMPARE(jobs.call("library.artwork",{{"id",row["id"]}}).toObject()["state"].toString(),QString("completed"));
    }
    void sourceArtwork() {
        // An import without embedded art shows its source's cover, cropped square and cached.
        QTemporaryDir dir, media; auto audio = media.filePath("import.wav"); wav(audio);
        auto picture = media.filePath("thumbnail.ppm"); QFile image(picture); QVERIFY(image.open(QIODevice::WriteOnly));
        image.write("P6\n32 18\n255\n"); image.write(QByteArray(32*18*3,char(90))); image.close();
        Library library(dir.path()); Jobs jobs(library);
        auto plain = library.upsert({{"path",audio},{"title","No cover"},{"duration",2.0}});
        QVERIFY_EXCEPTION_THROWN(jobs.call("library.artwork",{{"id",plain}}),Error);
        auto id = library.upsert({{"path",audio},{"title","Imported"},{"duration",2.0},{"artworkUrl",QUrl::fromLocalFile(picture).toString()}});
        QVERIFY_EXCEPTION_THROWN(jobs.call("library.artwork",{{"id",id}}),Error);   // only https outside tests
        qputenv("LOCALMUSIC_TEST_ARTWORK_FILES","1");
        auto artwork = jobs.call("library.artwork",{{"id",id}}).toObject(); QJsonValue artworkId = artwork["id"];
        QTRY_COMPARE_WITH_TIMEOUT(jobs.call("jobs.get",{{"id",artworkId}}).toObject()["state"].toString(),QString("completed"),10000);
        QFile result(jobs.call("jobs.get",{{"id",artworkId}}).toObject()["path"].toString()); QVERIFY(result.open(QIODevice::ReadOnly));
        auto png = result.readAll(); QCOMPARE(png.left(8),QByteArray::fromHex("89504e470d0a1a0a"));
        auto size = [&png](int at) { return qFromBigEndian<quint32>(png.constData()+at); };
        QCOMPARE(size(16),quint32(18)); QCOMPARE(size(20),quint32(18));   // IHDR width and height
        QCOMPARE(QDir(dir.filePath("artwork")).entryList(QDir::Files).size(),1);   // no leftover downloads
        QCOMPARE(jobs.call("library.artwork",{{"id",id}}).toObject()["state"].toString(),QString("completed"));   // cached
        qunsetenv("LOCALMUSIC_TEST_ARTWORK_FILES");
    }
};
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    initializeRuntime();
    CoreTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "core_tests.moc"
