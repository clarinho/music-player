# Validation record

## Locale startup regression fix

The initial test environment used a C-compatible numeric locale and missed a
libmpv startup requirement. Launching with `LC_ALL=en_US.UTF-8` reproduced the
reported failure in both test suites: libmpv rejected the numeric locale before
creating the player, and the protocol test then attempted to parse empty stdout.

Startup now calls `music::initializeRuntime()` after Qt application construction
and before services/worker threads. It sets only `LC_NUMERIC` to `C`. The test
entry point uses the same initialization, a regression test checks numeric-locale
normalization and preservation of `LC_TIME`, and the protocol harness reports
early-exit stderr instead of an unrelated JSON decoding exception. Linux CI now
runs with `LC_ALL=en_US.UTF-8`.

Rebuilt `build/localmusic` and ran
`LC_ALL=en_US.UTF-8 ctest --test-dir build --output-on-failure`: **2/2 suites
passed**, 5.30 seconds. The earlier validation below describes the original
implementation before this startup correction.

Date: December 7, 2026. Environment: Linux x86-64, GCC 13.3, Qt 6.4.2, libmpv client API 2.2.0, FFmpeg/FFprobe 6.1.1, Python 3.12.3.

## Executed

| Check | Result |
|---|---|
| Release build (`build-release`) | Passed, warning-free |
| Release core test executable | 11 passed, 0 failed (includes QtTest initialization/cleanup) |
| Release process/protocol integration | Passed |
| Release CTest total | 2/2 suites passed, 5.29 seconds |
| AddressSanitizer + UndefinedBehaviorSanitizer build | Passed |
| Sanitized CTest total | 2/2 suites passed, 6.09 seconds; no sanitizer reports |

Sanitizers were built with `-fsanitize=address,undefined -fno-omit-frame-pointer`. Leak detection was disabled (`ASAN_OPTIONS=detect_leaks=0`); this run does not establish leak freedom in either the backend or linked third-party libraries.

Core coverage includes URL validation/canonicalization; metadata parsing; database persistence; metadata overrides; favorites; atomic playlist replacement and invalid-ID rollback; actual FFprobe scanning; corrupt files; incremental rescans; missing files; libmpv pause/seek/volume/EOF navigation; shuffle and queue reorder/removal; paused session restoration; interrupted-job recovery; Spotify confirmation enforcement; process-backed successful/failed/cancelled imports; duplicate source detection; job cleanup; actual embedded artwork extraction/cache reuse; and FFT peak/silence/seek/pause behavior.

Protocol coverage launches the real backend and exercises authentication rejection, split message framing, malformed JSON, unknown methods, event/response interleaving, library scans, data-directory locking, preferences/playlist persistence, and graceful shutdown/restart.

Tests create their own WAV files and cover image. Import tests use `fake_downloader`, a compiled subprocess fixture, followed by real FFprobe indexing. No third-party tracks are downloaded by the test suite. The spectrum test verifies that the largest band is near a generated 440 Hz tone and that paused/stopped/silent output is zero.

## Local performance observations

- 100 playback-state RPCs during a 20-file folder scan: median **0.03 ms**, maximum **6.40 ms**.
- Idle Release process, empty temporary library, spectrum disabled, null audio device: **59,892 KiB RSS** (about 58.5 MiB), five threads, zero CPU ticks during a one-second observation.
- Release executable: approximately **469 KiB**, dynamically linked. This excludes Qt/libmpv/codec libraries and is not the installed package size.

These are short observations on the development machine, not sustained-load benchmarks or guarantees for large libraries, slow disks, other machines, Windows, or physical audio devices. Folder scans, imports, and optional spectrum analysis run asynchronously; database operations remain on the host event-loop thread.

## Not executed / not established

- Native Windows build/run. The UCRT64 workflow is configured but has not run from this directory, which has no GitHub remote.
- Live Spotify lookup, YouTube/SoundCloud extraction, or provider authentication. Network failures are surfaced, but live extractor compatibility requires a current yt-dlp installation and provider smoke tests. The preinstalled yt-dlp is old (2024.04.09).
- Physical speaker audition, device-switch testing, long-duration/large-library stress testing, packaging/installers, or output-device latency calibration.
- Visualizer rendering, shape/effect controls, reduced-motion behavior, 60-fps performance, or mobile layout. The visualizer source files were absent; no UI was created.

The original visualizer handoff is unchanged. Its native spectrum adapter and rendering tests require the missing `particle-bg.js` and `preview.html` files.
