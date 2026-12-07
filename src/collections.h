#pragma once
#include "common.h"

// Pure parsers and ranking for playlist/album imports. No network or processes here,
// so each piece is testable with saved fixtures.
namespace music {
// Largest collection accepted from one link; longer ones are imported up to this and marked partial.
constexpr int kMaxCollectionItems = 300;
// Each returns {name, artworkUrl?, partial?, items:[{title, artist, album?, duration?, sourceUrl, artworkUrl?, date?, trackNumber?}]}.
QJsonObject parseSpotifyEmbed(const QByteArray &html);            // open.spotify.com/embed/{playlist|album|track}/ID
QJsonObject parseItunesLookup(const QByteArray &json, const QString &country);
QJsonObject parseFlatPlaylist(const QByteArray &json, const QString &provider);  // yt-dlp --flat-playlist --dump-single-json
// Single-track metadata from a Spotify embed page (title, artist, duration, date), for the per-song flow.
QJsonObject spotifyTrackMetadata(const QByteArray &html);

// Candidates sorted best first, each with a "score"; item needs title/artist/duration.
QJsonArray rankCandidates(const QJsonObject &item, const QJsonArray &candidates);
// "high", "low" or "none" for the best candidate of a ranked list.
QString matchConfidence(const QJsonArray &ranked);
// Candidates from one yt-dlp search result object ({"entries":[...]}), unranked.
QJsonArray searchCandidates(const QJsonObject &result);
QString searchQuery(const QJsonObject &item);
// Numeric comparison of dotted versions ("2024.04.09" < "2026.1.3", "v0.2.0" == "0.2"): -1, 0 or 1.
int compareVersions(const QString &a, const QString &b);
}
