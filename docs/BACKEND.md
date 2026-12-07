# Backend reference

The headless C++20 engine behind the desktop app. It has no UI of its own; the desktop app in `desktop/` starts it as a sidecar and talks to it over the protocol below. Installation for end users is in the [README](../README.md). The original visualizer brief is preserved in `HANDOFF.md`.

## Implemented

- Local audio playback through libmpv: play/pause, stop, seek, volume, automatic next track, previous, repeat one/all, shuffle, and editable queues.
- SQLite library with metadata, paginated search, artist/album listings, favorites, ordered playlists, play counts, missing-file tracking, and persistent metadata corrections.
- Background folder/file scans through FFprobe. Unchanged files are skipped; corrupt files are reported without failing the entire scan. Imported originals are never moved or deleted.
- YouTube and SoundCloud downloads into a managed library directory, with source metadata, progress, duplicate-source detection, cancellation, errors, and explicit retries.
- Spotify and Apple Music songs: metadata lookup, ranked YouTube candidates, optional refined search, and a mandatory confirmation step before downloading a selected match.
- Playlists and albums (Spotify, Apple Music albums, YouTube, YouTube Music, SoundCloud sets): every song is listed, matched where needed, and downloaded individually after the user picks which songs to keep.
- yt-dlp management: version check against the latest release, checksum-verified self-update into the data directory, and detection of failures caused by an outdated yt-dlp.
- Embedded cover extraction, persistent preferences, paused session restoration, durable job history, and recovery of interrupted jobs.
- Optional C++ frequency analysis for the future visualizer: 48 bands aligned to the native playback position, zero output while paused/stopped/silent, background FFT/decoding, and a bounded in-memory cache.
- An authenticated loopback JSON protocol and a reusable `music_core` library for the future frontend.

## Build on Linux

Ubuntu 24.04 or another distribution with Qt 6.4+ and libmpv:

```sh
sudo apt-get install cmake ninja-build g++ pkg-config qt6-base-dev libqt6sql6-sqlite libmpv-dev ffmpeg python3
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
./build/localmusic
```

Remote imports need yt-dlp. Local playback and scanning work without it. `tools.update` installs a verified copy into the data directory, or install a [release](https://github.com/yt-dlp/yt-dlp#installation) yourself. Current yt-dlp also uses a JavaScript runtime ([Deno](https://deno.com)) for YouTube.

## Build on Windows

Use the **MSYS2 UCRT64** environment, keeping the compiler, Qt, and libmpv on the same ABI. [MSYS2 provides Qt6](https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-qt6-base) and [libmpv](https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-mpv).

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-pkgconf mingw-w64-ucrt-x86_64-qt6-base mingw-w64-ucrt-x86_64-mpv mingw-w64-ucrt-x86_64-ffmpeg mingw-w64-ucrt-x86_64-python
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
./build/localmusic.exe
```

yt-dlp can be installed by `tools.update`, put on `PATH`, or set with `LOCALMUSIC_YT_DLP`. Run inside UCRT64 during development so that Qt, libmpv, FFmpeg, and their runtime DLLs can be found. A distributable Windows installer/DLL bundle is not included. Native Windows compilation and tests are configured in `.github/workflows/build.yml`; they have not been executed in the Linux development environment.

## Run and connect

```sh
./build/localmusic --data-dir /absolute/path/to/app-data
```

The only standard-output startup line is a JSON object:

```json
{"event":"ready","host":"127.0.0.1","port":49152,"token":"random-per-process-token","protocolVersion":1}
```

The port is chosen automatically unless `--port` is supplied. Connect with a native TCP client and send one JSON object per line. Include the startup token on the first request. The protocol is **not HTTP**; browser JavaScript needs a native host/preload bridge. Do not expose the token to web pages or log it. Multiple clients can connect, with up to 16 simultaneous connections.

```json
{"id":1,"token":"TOKEN_FROM_STARTUP","method":"library.scan","params":{"path":"/home/me/Music"}}
{"id":2,"method":"library.list","params":{"limit":100}}
{"id":3,"method":"queue.set","params":{"tracks":[1,2],"play":true}}
{"id":4,"method":"events.subscribe"}
```

See [the full API contract](docs/API.md) and [the frontend handoff](docs/FRONTEND_HANDOFF.md).

The default data directory comes from Qt's `AppLocalDataLocation`. It contains `library.sqlite3`, managed `downloads/`, temporary `staging/`, extracted `artwork/`, `tools/` (the managed yt-dlp), and a single-instance lock. Use `system.shutdown` for graceful shutdown. Session position is also checkpointed every five seconds when it changes. After an abrupt termination, active jobs become `interrupted`; they do not silently restart. Spotify jobs awaiting confirmation survive restarts.

## Configuration

| Setting | Meaning |
|---|---|
| `--data-dir PATH` | Database, downloads, and cache location |
| `--port NUMBER` | Loopback port; default `0` chooses an available port |
| `--silent-output` | Null audio device for tests; decoding and queue logic still run |
| `LOCALMUSIC_FFPROBE` | Absolute FFprobe executable override |
| `LOCALMUSIC_FFMPEG` | Absolute FFmpeg executable override for cover extraction |
| `LOCALMUSIC_YT_DLP` | Absolute yt-dlp executable override |
| `LOCALMUSIC_SPOTIFY_TOKEN` | Optional Spotify Web API bearer token, read from the environment, never saved to the database |
| `LOCALMUSIC_SPOTIFY_EMBED_URL`, `LOCALMUSIC_SPOTIFY_OEMBED_URL`, `LOCALMUSIC_ITUNES_URL`, `LOCALMUSIC_GITHUB_API_URL` | Replace the public endpoints; the tests point them at fixtures on disk |

Without a Spotify token, the public embed page (`open.spotify.com/embed/...`) supplies title, artists, duration and cover for songs, and the track list of playlists and albums. It lists at most 100 songs of a playlist; longer playlists are marked `partial`. If it cannot be read, the [oEmbed endpoint](https://developer.spotify.com/documentation/embeds/reference/oembed) supplies a title only (`metadataQuality: "title_only"`); artist and album are not invented. Apple Music data comes from the public iTunes Lookup API. With a valid token, the [track endpoint](https://developer.spotify.com/documentation/web-api/reference/get-track) supplies richer metadata. Token acquisition/refresh is not implemented. An expired token produces a visible job error.

Downloads keep the provider's original audio container/codec to avoid a lossy conversion. Metadata is stored in SQLite; originals and downloaded audio tags are not rewritten. Embedded artwork can be extracted on demand; remote thumbnail URLs are stored but not fetched into an offline cache. Files are staged and probed before being moved into the managed library. Failed/cancelled staging files remain available for diagnosis and can be removed with `jobs.clear` once the job is terminal.

Only full, public URLs are accepted; short redirect links (`spotify.link`, `on.soundcloud.com`) are not expanded, and Apple Music playlists are not supported. A Spotify or Apple Music match may be a different recording; candidates deliberately require a human choice.

## Validation and current limits

`core_tests` creates its own WAV audio and verifies real FFprobe/libmpv behavior. A compiled downloader fixture exercises process invocation, metadata import, confirmation, duplicate detection, failures, and cancellation without depending on external services. `protocol_test.py` launches the actual executable and checks authentication, framing, persistence, the data-directory lock, and graceful shutdown. These tests do not establish that today's YouTube/SoundCloud extractors work against every live track.

Playback is native, so a browser `AnalyserNode` cannot observe the audio. The desktop app feeds the visualizer (`particle-bg.js`) from the C++ spectrum API through an adapter in `desktop/src/lib/visualizer/`.

Manual rescans are supported; filesystem watching is not yet implemented. End-of-track advance is supported, but this implementation does not promise sample-accurate gapless transitions. Platform media keys/MPRIS/Windows SMTC and installers are separate integration work.
