#include "collections.h"

namespace music {
namespace {
QJsonObject spotifyEntity(const QByteArray &html) {
    // The public embed page carries its data as Next.js JSON; no login or API token is needed.
    static const QRegularExpression re(R"re(<script id="__NEXT_DATA__" type="application/json">(.*?)</script>)re",
                                       QRegularExpression::DotMatchesEverythingOption);
    auto m = re.match(QString::fromUtf8(html));
    require(m.hasMatch(), "Spotify's page format changed; the track list could not be read", "invalid_response");
    QJsonParseError error; auto doc = QJsonDocument::fromJson(m.captured(1).toUtf8(), &error);
    require(error.error == QJsonParseError::NoError && doc.isObject(), "Spotify returned unreadable page data", "invalid_response");
    auto entity = doc.object()["props"].toObject()["pageProps"].toObject()["state"].toObject()["data"].toObject()["entity"].toObject();
    require(!entity.isEmpty(), "This Spotify link is private, removed, or unavailable in your region", "not_found");
    return entity;
}
QJsonValue largestImage(const QJsonArray &images) {
    QString best; int width = -1;
    for (const auto &v : images) {
        auto image = v.toObject(); int w = image["maxWidth"].toInt(image["width"].toInt(0));
        if (image["url"].isString() && w > width) { width = w; best = image["url"].toString(); }
    }
    return best.isEmpty() ? QJsonValue() : QJsonValue(best);
}
QJsonValue spotifyImage(const QJsonObject &entity) {
    auto images = entity["visualIdentity"].toObject()["image"].toArray();
    if (images.isEmpty()) images = entity["coverArt"].toObject()["sources"].toArray();
    return largestImage(images);
}
QString spotifyTrackUrl(const QString &uri) {
    static const QRegularExpression re("^spotify:track:([A-Za-z0-9]{22})$");
    auto m = re.match(uri);
    return m.hasMatch() ? "https://open.spotify.com/track/" + m.captured(1) : QString();
}
QString plain(QString text) { return text.replace(QChar(0x00A0), ' ').simplified(); }
QJsonValue seconds(double ms) { return ms > 0 ? QJsonValue(ms / 1000.0) : QJsonValue(); }

// Lowercase, accents removed, punctuation as spaces: "Beyoncé – Halo (Live)" -> "beyonce halo live".
QString normalized(const QString &text) {
    QString out;
    for (auto c : text.normalized(QString::NormalizationForm_KD)) {
        if (c.category() == QChar::Mark_NonSpacing) continue;
        out += c.isLetterOrNumber() ? c.toLower() : QChar(' ');
    }
    return out.simplified();
}
QStringList words(const QString &text) {
    static const QSet<QString> filler{"the","a","an","and","feat","ft","featuring","with","official","audio","video","lyrics","lyric","music","hd","hq","version","remastered","remaster","mono","stereo"};
    QStringList out;
    for (const auto &w : normalized(text).split(' ', Qt::SkipEmptyParts)) if (!filler.contains(w)) out << w;
    return out;
}
double coverage(const QStringList &wanted, const QSet<QString> &have) {
    if (wanted.isEmpty()) return 0.5;
    int hit = 0; for (const auto &w : wanted) if (have.contains(w)) ++hit;
    return double(hit) / wanted.size();
}
QString youtubeUrl(const QString &id) { return "https://www.youtube.com/watch?v=" + id; }
bool youtubeId(const QString &id) { static const QRegularExpression re("^[A-Za-z0-9_-]{11}$"); return re.match(id).hasMatch(); }
}

QJsonObject parseSpotifyEmbed(const QByteArray &html) {
    auto entity = spotifyEntity(html);
    auto type = entity["type"].toString();
    require(type == "playlist" || type == "album", "This Spotify link is not a playlist or album", "invalid_response");
    auto name = entity["name"].toString(entity["title"].toString());
    auto image = spotifyImage(entity);
    QJsonArray items;
    for (const auto &v : entity["trackList"].toArray()) {
        auto t = v.toObject(); auto url = spotifyTrackUrl(t["uri"].toString());
        if (url.isEmpty() || t["title"].toString().trimmed().isEmpty()) continue;   // podcasts episodes, local files
        QJsonObject item{{"title", t["title"].toString().trimmed()}, {"artist", plain(t["subtitle"].toString())},
                         {"duration", seconds(t["duration"].toDouble())}, {"sourceUrl", url}};
        if (type == "album") { item["album"] = name; item["artworkUrl"] = image; }
        items.append(item);
    }
    require(!items.isEmpty(), "This Spotify " + type + " has no songs that can be imported", "not_found");
    // The embed page lists at most 100 songs; longer playlists are cut off there.
    bool partial = items.size() >= 100 && type == "playlist";
    return {{"name", name}, {"artist", plain(entity["subtitle"].toString())}, {"artworkUrl", image}, {"partial", partial}, {"items", items}};
}

QJsonObject spotifyTrackMetadata(const QByteArray &html) {
    auto entity = spotifyEntity(html);
    require(entity["type"].toString() == "track", "This Spotify link is not a track", "invalid_response");
    QStringList artists;
    for (const auto &a : entity["artists"].toArray()) artists << a.toObject()["name"].toString();
    auto date = entity["releaseDate"].toObject()["isoString"].toString().left(10);
    return {{"title", requiredString(entity, "name")}, {"artist", artists.join(", ")}, {"duration", seconds(entity["duration"].toDouble())},
            {"date", date.isEmpty() ? QJsonValue() : QJsonValue(date)}, {"artworkUrl", spotifyImage(entity)}, {"metadataQuality", "spotify_embed"}};
}

QJsonObject parseItunesLookup(const QByteArray &json, const QString &country) {
    QJsonParseError error; auto doc = QJsonDocument::fromJson(json, &error);
    require(error.error == QJsonParseError::NoError && doc.isObject(), "Apple Music returned unreadable data", "invalid_response");
    QJsonObject collection; QJsonArray items;
    for (const auto &v : doc.object()["results"].toArray()) {
        auto r = v.toObject();
        if (r["wrapperType"] == "collection") { collection = r; continue; }
        if (r["wrapperType"] != "track" || r["kind"] != "song") continue;
        auto art = r["artworkUrl100"].toString().replace("100x100bb", "600x600bb");
        QJsonObject item{{"title", r["trackName"].toString()}, {"artist", r["artistName"].toString()}, {"album", r["collectionName"].toString()},
                         {"duration", seconds(r["trackTimeMillis"].toDouble())},
                         {"sourceUrl", "https://music.apple.com/" + country + "/song/" + QString::number(r["trackId"].toInteger())},
                         {"artworkUrl", art.isEmpty() ? QJsonValue() : QJsonValue(art)}};
        auto date = r["releaseDate"].toString().left(10); if (!date.isEmpty()) item["date"] = date;
        if (r["trackNumber"].toInt() > 0) item["trackNumber"] = QString::number(r["trackNumber"].toInt());
        items.append(item);
    }
    require(!items.isEmpty(), "Apple Music returned no songs for this link (it may be unavailable in this country)", "not_found");
    auto art = collection["artworkUrl100"].toString().replace("100x100bb", "600x600bb");
    return {{"name", collection["collectionName"].toString(items[0].toObject()["album"].toString())},
            {"artist", collection["artistName"].toString(items[0].toObject()["artist"].toString())},
            {"artworkUrl", art.isEmpty() ? QJsonValue() : QJsonValue(art)}, {"partial", false}, {"items", items}};
}

QJsonObject parseFlatPlaylist(const QByteArray &json, const QString &provider) {
    QJsonParseError error; auto doc = QJsonDocument::fromJson(json, &error);
    require(error.error == QJsonParseError::NoError && doc.isObject(), "yt-dlp returned unreadable playlist data", "invalid_response");
    auto data = doc.object(); QJsonArray items; bool partial = false;
    for (const auto &v : data["entries"].toArray()) {
        auto e = v.toObject(); QString url;
        if (provider == "youtube") {
            if (!youtubeId(e["id"].toString())) continue;
            url = youtubeUrl(e["id"].toString());
        } else {
            url = e["url"].toString(e["webpage_url"].toString());
            try { auto s = parseSource(url); if (s.provider != provider || s.kind != "track") continue; url = s.url; } catch (const Error &) { continue; }
        }
        auto title = e["title"].toString().trimmed();
        if (title == "[Private video]" || title == "[Deleted video]") continue;
        if (title.isEmpty()) title = QUrl(url).path().section('/', -1).replace('-', ' ');   // SoundCloud flat entries may lack titles
        if (items.size() >= kMaxCollectionItems) { partial = true; break; }
        items.append(QJsonObject{{"title", title}, {"artist", e["channel"].toString(e["uploader"].toString())},
                                 {"duration", e["duration"].isDouble() ? e["duration"] : QJsonValue()}, {"sourceUrl", url}});
    }
    require(!items.isEmpty(), "This playlist has no public songs that can be imported", "not_found");
    return {{"name", data["title"].toString("Playlist")}, {"artist", data["channel"].toString(data["uploader"].toString())},
            {"artworkUrl", QJsonValue()}, {"partial", partial}, {"items", items}};
}

QJsonArray searchCandidates(const QJsonObject &result) {
    QJsonArray candidates;
    for (const auto &v : result["entries"].toArray()) {
        auto e = v.toObject(); auto id = e["id"].toString();
        if (!youtubeId(id)) continue;
        candidates.append(QJsonObject{{"id", id}, {"url", youtubeUrl(id)}, {"title", e["title"]},
                                      {"artist", e["channel"].isString() ? e["channel"] : e["uploader"]}, {"duration", e["duration"]}});
    }
    return candidates;
}

QString searchQuery(const QJsonObject &item) {
    auto custom = item["query"].toString().trimmed();
    if (!custom.isEmpty()) return custom;
    // "Song - Remastered 2011" / "Song (2015 Remaster)" search worse than the plain title.
    static const QRegularExpression edition(R"((\s+-\s+.*(remaster|version|edit|mix).*$)|(\s*[\(\[][^\)\]]*(remaster|version)[^\)\]]*[\)\]]))",
                                            QRegularExpression::CaseInsensitiveOption);
    auto title = item["title"].toString(); title.remove(edition);
    auto artist = item["artist"].toString().section(',', 0, 0).trimmed();
    return (artist + " " + title.trimmed() + " audio").trimmed();
}

QJsonArray rankCandidates(const QJsonObject &item, const QJsonArray &candidates) {
    const auto wantedTitle = words(item["title"].toString());
    const auto wantedArtist = words(item["artist"].toString().section(',', 0, 0));
    const auto contextWords = words(item["title"].toString() + " " + item["album"].toString());
    const QSet<QString> context(contextWords.begin(), contextWords.end());   // "Live" in the title is not a penalty
    static const QStringList variants{"live","cover","remix","karaoke","instrumental","slowed","reverb","sped","nightcore","8d","acoustic","reaction","tutorial","lesson","loop","hour","bass","boosted","piano"};
    const double target = item["duration"].toDouble(0);
    QList<QJsonObject> ranked;
    for (const auto &v : candidates) {
        auto c = v.toObject();
        auto uploader = c["artist"].toString();
        auto haystack = words(c["title"].toString() + " " + uploader);
        QSet<QString> have(haystack.begin(), haystack.end());
        double score = 50 * coverage(wantedTitle, have) + 25 * coverage(wantedArtist, have);
        double length = c["duration"].toDouble(0);
        if (target > 0 && length > 0) { double d = std::abs(length - target); score += d <= 3 ? 25 : std::max(0.0, 25 * (1 - (d - 3) / 27)); }
        else score += 8;
        int penalties = 0;
        for (const auto &w : variants) if (have.contains(w) && !context.contains(w)) ++penalties;
        score -= std::min(2, penalties) * 25;
        if (uploader.endsWith(" - Topic")) score += 10;   // YouTube Music's official audio uploads
        auto title = normalized(c["title"].toString());
        if (title.contains("official audio") || title.contains("provided to youtube")) score += 5;
        c["score"] = std::clamp(qRound(score), 0, 100);
        ranked.append(c);
    }
    std::stable_sort(ranked.begin(), ranked.end(), [](const QJsonObject &a, const QJsonObject &b) { return a["score"].toInt() > b["score"].toInt(); });
    QJsonArray out; for (const auto &c : ranked) out.append(c);
    return out;
}

QString matchConfidence(const QJsonArray &ranked) {
    if (ranked.isEmpty()) return "none";
    int best = ranked[0].toObject()["score"].toInt(), second = ranked.size() > 1 ? ranked[1].toObject()["score"].toInt() : 0;
    return (best >= 88 || (best >= 75 && best - second >= 5)) ? "high" : "low";
}

int compareVersions(const QString &a, const QString &b) {
    static const QRegularExpression digits("\\d+");
    QList<qint64> x, y;
    for (auto it = digits.globalMatch(a); it.hasNext();) x << it.next().captured().toLongLong();
    for (auto it = digits.globalMatch(b); it.hasNext();) y << it.next().captured().toLongLong();
    for (int i = 0; i < std::max(x.size(), y.size()); ++i) {
        qint64 p = i < x.size() ? x[i] : 0, q = i < y.size() ? y[i] : 0;
        if (p != q) return p < q ? -1 : 1;
    }
    return 0;
}
}
