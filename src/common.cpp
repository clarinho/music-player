#include "common.h"
#include <cmath>
#include <clocale>

namespace music {
void initializeRuntime() {
    // Qt adopts the user's locale at startup. libmpv requires LC_NUMERIC=C
    // even for locales whose decimal separator happens to be a period.
    // Set only this category; keep the user's encoding and other locale settings.
    require(std::setlocale(LC_NUMERIC, "C") != nullptr,
            "Cannot initialize the numeric locale required by libmpv", "initialization_error");
}
void require(bool condition, const QString &message, const QString &code) {
    if (!condition) throw Error(code, message);
}
QString requiredString(const QJsonObject &obj, const QString &key) {
    require(obj[key].isString() && !obj[key].toString().trimmed().isEmpty(), key + " must be a non-empty string");
    return obj[key].toString().trimmed();
}
qint64 requiredId(const QJsonObject &obj, const QString &key) {
    double n = obj[key].toDouble(-1);
    require(std::isfinite(n) && n > 0 && n <= 9007199254740991.0 && std::floor(n) == n, key + " must be a positive integer");
    return static_cast<qint64>(n);
}
QString canonicalFile(const QString &path) {
    QFileInfo f(path);
    require(f.isFile() && f.isReadable(), "File is missing or unreadable: " + path, "file_unavailable");
    return f.canonicalFilePath();
}
Source parseSource(const QString &input) {
    QUrl u(input.trimmed(), QUrl::StrictMode);
    require(u.isValid() && u.scheme() == "https" && u.userInfo().isEmpty() && u.port() == -1, "Use an HTTPS YouTube, SoundCloud, Spotify, or Apple Music link");
    QString host = u.host().toLower(), path = u.path();
    if (host == "open.spotify.com") {
        auto m = QRegularExpression("^/(?:intl-[a-zA-Z-]+/)?(track|playlist|album)/([A-Za-z0-9]{22})/?$").match(path);
        require(m.hasMatch(), "Use a Spotify track, playlist, or album link");
        auto kind = m.captured(1);
        return {"spotify", "https://open.spotify.com/" + kind + "/" + m.captured(2), m.captured(2), kind};
    }
    if (host == "music.apple.com") {
        auto m = QRegularExpression("^/([a-zA-Z]{2})/(album|song|playlist)/(?:[^/]+/)?([^/]+)/?$").match(path);
        require(m.hasMatch(), "Use an Apple Music song or album link");
        require(m.captured(2) != "playlist", "Apple Music playlists aren't supported yet; use an album or song link", "unsupported_source");
        auto country = m.captured(1).toLower(), id = m.captured(3);
        auto song = QUrlQuery(u).queryItemValue("i");   // album/.../ID?i=SONG is a single song on that album
        if (m.captured(2) == "song" || !song.isEmpty()) {
            if (m.captured(2) == "album") id = song;
            require(QRegularExpression("^[0-9]{1,15}$").match(id).hasMatch(), "Invalid Apple Music song link");
            return {"apple", "https://music.apple.com/" + country + "/song/" + id, id, "track", country};
        }
        require(QRegularExpression("^[0-9]{1,15}$").match(id).hasMatch(), "Invalid Apple Music album link");
        return {"apple", "https://music.apple.com/" + country + "/album/" + id, id, "album", country};
    }
    if (host == "youtube.com" || host == "www.youtube.com" || host == "music.youtube.com" || host == "m.youtube.com" || host == "youtu.be") {
        if (path == "/playlist" || path == "/playlist/") {
            auto list = QUrlQuery(u).queryItemValue("list");
            require(QRegularExpression("^[A-Za-z0-9_-]{10,64}$").match(list).hasMatch(), "Invalid YouTube playlist link");
            // YouTube Music albums are playlists too (OLAK5uy_...); one canonical form for both sites.
            return {"youtube", "https://www.youtube.com/playlist?list=" + list, list, list.startsWith("OLAK5uy_") ? "album" : "playlist"};
        }
        QString id;
        if (host == "youtu.be") id = path.mid(1);
        else if (path == "/watch") id = QUrlQuery(u).queryItemValue("v");
        else {
            auto m = QRegularExpression("^/(?:shorts|embed)/([^/]+)/?$").match(path);
            if (m.hasMatch()) id = m.captured(1);
        }
        require(QRegularExpression("^[A-Za-z0-9_-]{11}$").match(id).hasMatch(), "Use an individual YouTube video link");
        return {"youtube", "https://www.youtube.com/watch?v=" + id, id};
    }
    if (host == "soundcloud.com" || host == "www.soundcloud.com") {
        auto parts = path.split('/', Qt::SkipEmptyParts);
        if (parts.size() == 3 && parts[1] == "sets" && parts[0] != "discover") {
            u.setHost("soundcloud.com"); u.setQuery(QString()); u.setFragment(QString()); u.setPath("/" + parts.join('/'));
            return {"soundcloud", u.toString(), parts.join('/'), "playlist"};
        }
        const QSet<QString> sections{"sets","tracks","albums","likes","reposts","popular-tracks","comments","followers","following"};
        require(parts.size() == 2 && parts[0] != "discover" && parts[0] != "search" && !sections.contains(parts[1]), "Use an individual public SoundCloud track link");
        u.setHost("soundcloud.com"); u.setQuery(QString()); u.setFragment(QString());
        return {"soundcloud", u.toString(), parts.join('/')};
    }
    throw Error("unsupported_source", "Unsupported source; use a full YouTube, SoundCloud, Spotify, or Apple Music link");
}
QJsonObject probeMetadata(const QJsonObject &probe, const QString &path) {
    QJsonObject audio; bool artwork = false; int artworkStream = -1;
    for (const auto &s : probe["streams"].toArray()) {
        auto stream = s.toObject();
        if (stream["codec_type"] == "audio" && audio.isEmpty()) audio = stream;
        if (stream["codec_type"] == "video" && stream["disposition"].toObject()["attached_pic"].toInt()) { artwork = true; artworkStream = stream["index"].toInt(-1); }
    }
    require(!audio.isEmpty(), "No decodable audio stream", "invalid_media");
    auto format = probe["format"].toObject();
    QJsonObject tags;
    for (auto object : {audio["tags"].toObject(), format["tags"].toObject()})
        for (auto it = object.begin(); it != object.end(); ++it) tags[it.key().toLower()] = it.value();
    auto title = tags["title"].toString().trimmed();
    bool ok = false;
    double duration = format["duration"].toVariant().toDouble(&ok);
    if (!ok) duration = audio["duration"].toVariant().toDouble();
    require(std::isfinite(duration) && duration > 0, "Audio duration is unavailable", "invalid_media");
    return {{"path", path}, {"title", title.isEmpty() ? QFileInfo(path).completeBaseName() : title},
            {"artist", tags["artist"].toString()}, {"album", tags["album"].toString()},
            {"albumArtist", tags["album_artist"].toString()}, {"genre", tags["genre"].toString()},
            {"date", tags["date"].toString()}, {"trackNumber", tags["track"].toString()},
            {"duration", duration}, {"codec", audio["codec_name"]},
            {"sampleRate", audio["sample_rate"].toVariant().toInt()}, {"channels", audio["channels"]}, {"hasEmbeddedArtwork",artwork}, {"artworkStreamIndex",artworkStream}};
}
namespace { QString managedToolDirectory; }
void setManagedToolDirectory(const QString &directory) { managedToolDirectory = directory; }
QString managedToolPath(const QString &name) {
    if (managedToolDirectory.isEmpty()) return {};
#ifdef Q_OS_WIN
    return QDir(managedToolDirectory).filePath(name + ".exe");
#else
    return QDir(managedToolDirectory).filePath(name);
#endif
}
ToolLocation locateTool(const QString &name) {
    // An explicit override wins, then the copy this app keeps up to date, then PATH.
    auto override = qEnvironmentVariable(("LOCALMUSIC_" + name.toUpper().replace('-', '_')).toUtf8().constData());
    if (!override.isEmpty()) return {override, "override"};
    auto managed = managedToolPath(name);
    if (!managed.isEmpty() && QFileInfo(managed).isExecutable()) return {managed, "managed"};
    auto system = QStandardPaths::findExecutable(name);
    return {system, system.isEmpty() ? "missing" : "system"};
}
QString toolPath(const QString &name) {
    auto result = locateTool(name).path;
    require(!result.isEmpty() && QFileInfo(result).isExecutable(), "Executable not found: " + name, "missing_dependency");
    return result;
}
}
