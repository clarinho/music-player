# Handoff to the frontend/design phase

## User constraints

The user requested a lightweight local Spotify-style music player, with C++ functionality, Windows and Linux support from the start, and no UI or aesthetic work during this backend phase. Spotify links must present downloadable YouTube/SoundCloud matches for confirmation; never download an unconfirmed match. The implemented candidate search currently uses YouTube.

## Starting point

`HANDOFF.md` is the original visualizer brief. It is unchanged. The mentioned `particle-bg.js` and `preview.html` were absent from the provided directory. Recover those files before modifying the visualizer. No mock replacement or speculative visualizer implementation was created.

`src/` contains the headless C++20 implementation. `music_core` links Qt Core, Network, Sql, Concurrent, and libmpv, with no Qt Widgets, QML, or WebEngine. The `localmusic` executable is a small host with a loopback transport. Use [API.md](API.md) as the interface contract.

## Integration

1. Launch `localmusic` as a child process with the intended data directory. Read its single `ready` JSON line from stdout. Diagnostics go to stderr.
2. Connect to its random loopback port and authenticate using the startup token. Keep the token inside the native host, never renderer/web content.
3. Subscribe to events, then fetch the library, playlists, jobs, preferences, and player state. Correlate requests by ID; responses and events can interleave.
4. On shutdown, call `system.shutdown` and wait for the child to exit. If the host crashes, a later backend restart recovers the database and marks incomplete jobs interrupted.
5. Translate structured error codes and job states into the eventual UI. In particular, show missing dependencies, missing files, provider failures, and incomplete Spotify metadata accurately.

Alternatively, a native C++ host can link `music_core`. Call `music::initializeRuntime()` after constructing `QCoreApplication` and before constructing services or starting worker threads. This sets only `LC_NUMERIC` to `C`, as libmpv requires; do not subsequently reset it with `setlocale(LC_ALL, ...)`. Call `Service::call` on the Qt event-loop thread, consuming `Service::event`. Do not call the SQLite connection or QObject services from arbitrary threads.

## Playback and the visualizer

Audio is played by native libmpv. The original handoff assumes a browser `<audio>` element and an `AnalyserNode`. Those are different pipelines: **the existing JavaScript analyser wiring will not automatically receive native audio**. Do not play the file a second time in a hidden browser element to fake synchronization.

The backend supplies an optional `analysis.enable` / `analysis.state` API and `analysis.frame` events with 48 frequency bands aligned to the native playhead. Enable it only when the visualizer is used. It analyzes the same local file on a worker thread without opening another audio output. Paused/stopped/silent output is zero. See the frequency/timing contract in `API.md`; this is file-derived analysis and does not measure output-device latency.

The recovered particle module needs an external-band input adapter that bypasses its `AnalyserNode` read, accepts these raw magnitudes, and retains its existing sensitivity, normalization, smoothing, and beat detection. Do not treat the linear values as already-normalized 0..255 analyser bytes. This adapter cannot be completed against the missing module. Validate sync, silence behavior, reduced motion, and frame rate once that source is available. The backend tests verify a known sine-wave peak and pause/seek/silence resets, but cannot validate the absent renderer.

None of the original visualizer dropdown, particle-effect changes, saved visualizer presets, screen composition, layout, color, typography, or responsive rules have been implemented. General preferences can be stored via `settings.set`, but no visualizer schema was assumed.

## Verification

Linux Debug tests run locally with real FFprobe and libmpv decoding through a null output device. Network imports are tested with a deterministic compiled provider fixture, not claimed as live YouTube/SoundCloud integration tests. Physical speaker output has not been manually auditioned.

Windows uses the same Qt/QProcess/libmpv implementation, with a native UCRT64 CI job and build instructions. No Windows host was available for local execution. The CI configuration needs to run once this directory is placed in a GitHub repository. There was no repository or remote configured at the start of this work; nothing was pushed or published.

The final validation record is in `VALIDATION.md`. Future tests should retain the mandatory Spotify confirmation assertions, corruption/cancellation/recovery cases, and protocol isolation checks.

## Remaining boundaries

- No Windows installer, runtime DLL bundle, Linux packaging, OS media controls, or filesystem watcher.
- Single public track URLs only; no provider playlist/album expansion or shortened Spotify/SoundCloud redirect URLs.
- Optional Spotify bearer token has no OAuth acquisition/refresh flow. Public fallback is title-only.
- No fingerprint-based duplicate detection, remote artwork caching, or sample-accurate gapless guarantee.
- Local metadata corrections are database overrides, leaving source file tags intact.
- Failed staging content is removable through `jobs.clear`. Finished audio is never deleted by library/job removal.

Do not represent these as finished features in the frontend.
