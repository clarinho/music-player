# Backend API, protocol version 1

UTF-8 newline-delimited JSON over TCP, bound to IPv4 loopback only. No UI or HTTP server is provided. A request is limited to 1 MiB. The first request on each connection must include the per-process `token` from the backend's startup line. Subsequent requests on the same connection can omit it. Unauthenticated connections expire after 10 seconds. Slow consumers are disconnected if outgoing data exceeds 1 MiB.

```json
{"id":"request-1","token":"TOKEN","method":"library.list","params":{}}
{"id":"request-1","result":{"total":0,"items":[]}}
```

Errors use the same request ID:

```json
{"id":"request-1","error":{"code":"invalid_argument","message":"limit must be 1..500 and offset nonnegative"}}
```

IDs are strings or numbers. Track and playlist IDs are positive integers; job IDs are UUID strings. Arrays and objects in the tables below are actual JSON values, not strings containing JSON. Except for background jobs, mutations complete before returning. Playback commands are asynchronous; use `player.changed` for the resulting engine state. Events can arrive before a request's response, so clients must correlate responses by `id` and handle events independently.

## System and events

| Method | Parameters | Result |
|---|---|---|
| `system.info` | none | Version, protocol version, platform, data directory, executable availability |
| `system.shutdown` | none | `true`; checkpoints session and exits |
| `events.subscribe` | none | `true`; subscribe this connection |
| `events.unsubscribe` | none | `true` |

Events have shape `{"event":"NAME","data":{...}}`. Names: `player.changed`, `player.error`, `job.changed`, `library.changed`, `analysis.frame`. Player notifications are coalesced to at most 10 per second. Optional spectrum events are emitted about 30 times per second while enabled. Events are not durable; after reconnecting, fetch current player state, library data, and job status. `library.changed` also covers playlist mutations.

## Library

| Method | Parameters | Result |
|---|---|---|
| `library.scan` | `path` absolute file/directory, optional `force: true` | Background scan job |
| `library.list` | Optional `search`, `artist`, `album`, `liked`, `includeMissing`, `sort`, `limit`, `offset` | `{total,items}` |
| `library.track` | `id` | Full track |
| `library.like` | `id`, boolean `liked` | Updated track |
| `library.update` | `id`, object `fields` | Updated track; corrections survive rescans |
| `library.remove` | `id` | `true`; removes library/playlist/queue references, never the audio file |
| `library.albums` | none | Album/artist groups with counts and duration |
| `library.artists` | none | Artist groups with track counts |
| `library.artwork` | `id` | Background job; completed `path` points to a cached PNG. Embedded art is used when present; otherwise the track's https `metadata.artworkUrl` (an import's source cover) is downloaded once, cropped square and cached. `not_found` if the track has neither |

`library.list` defaults to 100 items, offset 0, title order, hiding missing files. Maximum page size is 500. `sort` accepts `title`, `artist`, `album`, `recent`, `played`. Search treats `%` and `_` literally. SQLite's built-in case-insensitive comparison covers ASCII; full Unicode transliteration/fuzzy search is not implemented. Albums are grouped by album title and track artist.

Editable `fields`: `title`, `artist`, `album`, `albumArtist`, `genre`, `date`, `trackNumber`. Values are strings, at most 1000 characters each; title must be nonempty. These edit the library metadata, not on-disk tags.

A track includes `id`, canonical `path`, `title`, `artist`, `album`, `duration` (seconds), `liked` and `missing` (SQLite 0/1), `play_count`, `last_played`, `added_at`, `size`, `modified` (milliseconds since epoch), `source_url`, and a `metadata` object. Metadata includes codec, sample rate, channels, optional tag details, `hasEmbeddedArtwork`, and optional import attribution/thumbnail URL. Missing tag values are empty strings. `play_count` counts unpaused track loads, not a listening-time threshold.

Scans recurse through readable files without following symlink directories. A rescan preserves IDs, favorites, playlists, imported source metadata, and user corrections. Size/mtime determine whether probing can be skipped. Use `force: true` to re-probe. Missing files are flagged rather than removed. A removed folder cannot be scanned; remove its entries explicitly or restore the folder and rescan.

## Playlists

| Method | Parameters | Result |
|---|---|---|
| `playlists.list` | none | Playlists with track counts |
| `playlists.create` | `name` | `{id,name}` |
| `playlists.get` | `id` | Playlist and ordered `items` |
| `playlists.rename` | `id`, `name` | `true` |
| `playlists.delete` | `id` | `true`; audio/library entries remain |
| `playlists.setTracks` | `id`, array `tracks` of track IDs | `true`; atomically replaces order |

Names are nonempty and at most 200 characters. Up to 10,000 entries per playlist; repeated tracks are allowed. `setTracks` handles append, remove, and reorder by sending the desired array. If any ID is invalid, the old playlist remains intact.

## Player and queue

| Method | Parameters |
|---|---|
| `player.state` | none |
| `queue.set` | `tracks` array, optional `index` (default 0), `play` (default false) |
| `queue.append` | `trackId` |
| `queue.remove` | zero-based `index` in the canonical queue |
| `queue.move` | zero-based `from`, `to`; preserves current playback |
| `player.play` | optional canonical queue `index`; otherwise resume |
| `player.pause` | none |
| `player.stop` | none; clears position but retains queue |
| `player.seek` | `position` in seconds, within current duration |
| `player.volume` | `volume` from 0 to 100 |
| `player.next` | none |
| `player.previous` | none; after three seconds, restarts current track |
| `player.shuffle` | boolean `enabled` |
| `player.repeat` | `mode`: `off`, `one`, or `all` |

These return player state. Queue capacity is 10,000. State contains `status` (`stopped`, `loading`, `playing`, `paused`, `error`), `paused`, `position`, `duration`, `volume`, `shuffle`, `repeat`, `queue` (track IDs in canonical order), `playOrder` (indices into `queue`), `queueIndex` (-1 if none), and nullable `trackId`.

Shuffle preserves the current track and changes the upcoming order. Turning it off restores canonical order. Repeat-one applies at EOF; manual next still advances. Missing files are skipped during next-track navigation. Decoder/output errors generate `player.error` and halt playback. A new process restores queue/position/volume/repeat while **paused**, never auto-playing audio. The shuffled order is regenerated on restart. A stopped queue is restored loaded and paused if a current entry was retained.

## Imports and jobs

| Method | Parameters | Result |
|---|---|---|
| `imports.add` | `url` | Existing or new import job |
| `imports.confirm` | job `id`, `candidateId` from that job | Job, with download started |
| `imports.search` | awaiting-confirmation job `id`, `query` | Same job searching again |
| `imports.confirmCollection` | collection job `id`, `selections: [{index, candidateId?}]` | Job, downloading the selected songs |
| `imports.searchItem` | collection job `id`, item `index`, `query` | Same job; that item searches again |
| `tools.check` | optional `repository` (`owner/name` on GitHub) | A `tools` job reporting yt-dlp and app release status |
| `tools.update` | none | A `tools` job installing the latest yt-dlp |
| `jobs.get` | job `id` | Current job |
| `jobs.list` | none | Latest 200 jobs |
| `jobs.cancel` | active job `id` | Cancelled job |
| `jobs.retry` | failed/cancelled/interrupted job `id`, or a completed collection with failed songs | A new job; Spotify, Apple Music and collections require a fresh confirmation |
| `jobs.clear` | terminal job `id` | `true`; deletes job history and its staging directory |

Generic job fields: `id`, `type`, `state`, `createdAt`, `updatedAt`, optional `error: {code,message}`. Types are `scan`, `import`, `collection`, `artwork` and `tools`. States include `queued`, `discovering`, `scanning`, `resolving`, `searching`, `matching`, `awaiting_confirmation`, `downloading`, `indexing`, `extracting`, `completed`, `failed`, `cancelled`, `interrupted`.

Scan jobs additionally expose `path`, `total`, `processed`, `imported`, `skipped`, `failed` (count), `currentFile`, and up to 100 detailed `errors`. `processed` includes the file currently being probed. Import jobs expose `url`, `provider`, optional Spotify `metadata`, `candidates`, `selectedUrl`, byte progress, and completed `trackId`. Progress byte totals may be unknown. Successful duplicates have `duplicate: true`.

Each Spotify candidate includes `id`, `url`, `title`, `artist` (provider uploader, not guaranteed performer), and optional `duration`. `imports.confirm` accepts only an ID actually returned for that job. Refining search invalidates the old candidate selection. Nothing downloads while the job is `awaiting_confirmation`. Original Spotify metadata and actual downloaded media duration are kept separately; the actual duration controls playback.

### Links

`imports.add` accepts single songs (YouTube video, SoundCloud track, Spotify track, Apple Music song, including `album/...?i=SONG`) and collections (Spotify playlist or album, Apple Music album, YouTube playlist or YouTube Music album, SoundCloud set). Apple Music playlists are rejected with `unsupported_source`. Spotify and Apple Music single songs follow the same confirmation flow as before; their metadata comes from the public Spotify embed page (oEmbed title as fallback, or the Web API when `LOCALMUSIC_SPOTIFY_TOKEN` is set) and the iTunes Lookup API. Candidates are ranked and carry a 0–100 `score`; the job carries `confidence: "high" | "low" | "none"`.

### Collections

A collection job lists every song, then waits for the user to choose. Fields: `url`, `provider`, `kind` (`playlist` or `album`), `name`, `artist`, `artworkUrl`, `partial` (the listing was cut off: Spotify's embed page lists at most 100 songs, and the backend at most 300), `items`, `current` (index being searched or downloaded), and on completion `completedCount` and `failedCount`.

Each item has `title`, `artist`, optional `album`, `duration`, `artworkUrl`, `date`, `trackNumber`, the song's own `sourceUrl`, and `state`:

| Item state | Meaning |
|---|---|
| `pending`, `searching` | Spotify/Apple songs waiting for or running their YouTube search |
| `matched`, `no_match` | Search finished; `candidates` (top 3, ranked), `confidence`, suggested `selectedId` |
| `ready` | YouTube/SoundCloud songs: downloadable as listed |
| `in_library` | Its `sourceUrl` is already in the library (`trackId`); not selectable |
| `queued`, `downloading`, `indexing` | Confirmed and in progress |
| `completed`, `duplicate`, `failed`, `skipped` | Final; failures carry `error` and do not fail the job |

`selected` is a suggestion only: high-confidence matches and all direct songs start selected. Job states: `resolving` (reading the list) → `matching` (Spotify/Apple only, one search at a time) → `awaiting_confirmation` → `downloading` → `completed`. Nothing downloads before `imports.confirmCollection`; for Spotify/Apple songs every selection must name a `candidateId` that this job returned for that item. Unselected songs become `skipped`. Each song is downloaded, probed and added as its own track, with the collection's title/artist/album metadata for matched songs.

### yt-dlp and app updates

`tools.check` completes with `ytDlp: {source, path, installed, latest, outdated, canUpdate, error?}`, `deno` (whether a Deno JavaScript runtime is on `PATH`), and, when `repository` was given and it has a release, `app: {latest, name, url, publishedAt}`. `source` is `override` (`LOCALMUSIC_YT_DLP`), `managed` (installed by `tools.update`), `system` (`PATH`) or `missing`. Network failures are reported in fields, not as a failed job.

`tools.update` downloads the platform's standalone yt-dlp from the latest GitHub release, verifies it against the release's `SHA2-256SUMS`, and installs it as `<data-dir>/tools/yt-dlp[.exe]`, which then takes precedence over `PATH`. A checksum mismatch fails with `checksum_mismatch` and changes nothing. It is refused when `LOCALMUSIC_YT_DLP` is set.

yt-dlp failures whose output matches known symptoms of an outdated extractor ("Requested format is not available", signature/nsig extraction failures, HTTP 403, and similar) are reported with code `downloader_outdated` instead of `process_error`.

Up to four jobs may run concurrently. Awaiting-confirmation jobs do not occupy a worker slot. Tool processes are spawned with an argument array, without a shell or user yt-dlp config. Probe timeout is 30 seconds; search 90 seconds; playlist listing 3 minutes; download 30 minutes. Provider/network failures are returned rather than silently substituted.

The same canonical source URL is deduplicated. A YouTube URL and a Spotify URL pointing to the same recording are distinct sources; there is no acoustic fingerprint deduplication. Retrying creates a new job and does not reuse an old partial download. Terminal-job cleanup never deletes a completed library audio file.

## Preferences

`settings.get` returns the stored preferences object. `settings.set` accepts `{value: {...}}` and replaces that object atomically. It is separate from the backend's playback session. The frontend can store its future preferences here; no visualizer-specific schema or UI defaults have been chosen.

## Audio spectrum

`analysis.enable` takes `{enabled: true|false}`. It defaults to off and is not persisted. `analysis.state` returns the latest spectrum. Enabling also produces `analysis.frame` events for subscribed clients; disabling cancels analysis and releases its cache.

Frames contain `trackId`, `position`, `enabled`, `ready`, `complete`, `bands` (48 linear magnitudes), `bass` (mean of first six bands), `energy` (mean of all bands), `minHz: 30`, `maxHz: 16000`, `frameSeconds: 0.032`, and `error`. Band edges are logarithmic: `30 * (16000/30)^(i/48)` for i=0..48. Magnitudes are approximately 0..1, scaled by the player volume. `ready: false` means analysis has not reached that playback position; bands remain zero rather than displaying stale audio. Paused, stopped, muted, disabled, or silent playback always yields zero levels.

The C++ worker decodes the same local file to mono 32 kHz PCM with FFmpeg, applies a 1024-sample Hann-window FFT, and caches quantized frames in memory (maximum 64 MiB for one track). It opens no second playback/output device. Frames are sampled using libmpv's current playhead, so seeking and queue changes select the corresponding analysis position. This is file-derived visualization data, not a capture of system output or a sample-accurate post-device PCM tap. Output-device latency is not calibrated; the future renderer may need to compensate during visual testing. Beats, visual smoothing, and particle effects remain the particle module's responsibility.
