# Local Music

A lightweight desktop music player for the music on your own computer. It plays your folders and builds playlists. It can also bring in songs, playlists and albums from YouTube, SoundCloud, Spotify and Apple Music links. A particle visualizer reacts to whatever is playing.

![The library with a song playing and the visualizer behind it](docs/screenshots/library.png)

- **Your library.** Point it at your music folders and browse by song, album and artist. You can like songs, make playlists, and edit track info without touching the files.
- **Link imports.** Paste a link to a song, playlist or album. Every song shows up with a checkbox. Pick the ones you want and each one is saved as its own track.
- **Spotify and Apple Music.** Their audio can't be downloaded, so each song is matched to a YouTube upload. You see the title, the uploader and the difference in length, and confirm the match before anything downloads.
- **Visualizer.** A 3D particle field that pulses with the bass and the beat. It has presets and sliders; the *Debug* preset shows it off best.
- **Stays current.** At launch it checks for new versions of the app and of yt-dlp, the downloader it relies on. It can update yt-dlp itself.
- **Discord status.** Optionally shows what you're playing on your Discord profile.

| | |
|---|---|
| ![Choosing songs from a Spotify playlist, each matched to a YouTube upload](docs/screenshots/playlist-import.png) | ![Comparing YouTube matches for a Spotify song before downloading](docs/screenshots/song-match.png) |
| Pick songs from a playlist and check each match | Compare matches by uploader and length |
| ![The full-window now playing view](docs/screenshots/now-playing.png) | ![Visualizer settings: shapes, colours, presets and sliders](docs/screenshots/visualizer.png) |
| Now playing | Visualizer settings |

<sub>Screenshots use the made-up songs from the test suite.</sub>

> [!NOTE]
> Only Linux has been tested. The Windows engine builds in CI, but the desktop app has not been tested end to end on Windows yet.

## Contents

- [What you need](#what-you-need)
- [Install on Linux](#install-on-linux)
- [Install on Windows](#install-on-windows)
- [Using it](#using-it)
- [Updates](#updates)
- [Discord status](#discord-status)
- [Troubleshooting](#troubleshooting)
- [Development](#development)

## What you need

| | Why | Needed |
|---|---|---|
| [Node.js](https://nodejs.org) 22 or newer | Builds the interface | To build |
| [Rust](https://rustup.rs) (stable) | Builds the desktop window | To build |
| CMake, Ninja, a C++20 compiler, Qt 6.4+, libmpv | Build the audio engine | To build |
| FFmpeg (`ffprobe`, `ffmpeg`) | Reads tags, lengths and cover art | Always |
| [yt-dlp](https://github.com/yt-dlp/yt-dlp) | Downloads from links | For imports (the app can install it) |
| [Deno](https://deno.com) | yt-dlp uses it for YouTube | Recommended |

## Install on Linux

These steps are tested on Ubuntu 24.04. On other distributions the steps are the same, but the package names differ.

**1. Install the build tools and libraries.**

Ubuntu, Debian, Mint, Pop!_OS:

```sh
sudo apt install build-essential cmake ninja-build pkg-config curl \
  qt6-base-dev libqt6sql6-sqlite libmpv-dev ffmpeg \
  libwebkit2gtk-4.1-dev libgtk-3-dev librsvg2-dev libssl-dev libxdo-dev
```

<details>
<summary>Fedora and Arch (package names only, not tested)</summary>

Fedora. Enable [RPM Fusion](https://rpmfusion.org/Configuration) first, for FFmpeg and mpv:

```sh
sudo dnf install gcc-c++ cmake ninja-build pkgconf-pkg-config curl \
  qt6-qtbase-devel mpv-libs-devel ffmpeg \
  webkit2gtk4.1-devel gtk3-devel librsvg2-devel openssl-devel libxdo-devel
```

Arch, Manjaro:

```sh
sudo pacman -S --needed base-devel cmake ninja curl qt6-base mpv ffmpeg \
  webkit2gtk-4.1 gtk3 librsvg openssl xdotool
```

</details>

**2. Install Node.js and Rust** if you don't have them. Get Node 22 or newer from [nodejs.org](https://nodejs.org) or your package manager. Install Rust with:

```sh
curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh
```

**3. Get the code and build it.**

```sh
git clone https://github.com/clarinho/music-player.git
cd music-player/desktop
npm install
npm run desktop:build
```

The first build compiles everything and takes several minutes. When it finishes, the app is in `desktop/src-tauri/target/release/`. It is two files that must stay in the same folder: `localmusic-desktop` (the window) and `localmusic-backend` (the audio engine).

**4. Install it for your user** (optional). This copies the app to `~/.local/opt/local-music` and adds it to your app launcher:

```sh
mkdir -p ~/.local/opt/local-music ~/.local/share/applications
cp src-tauri/target/release/localmusic-desktop src-tauri/target/release/localmusic-backend \
   src-tauri/icons/icon.png ~/.local/opt/local-music/
printf '%s\n' '[Desktop Entry]' 'Type=Application' 'Name=Local Music' \
  "Exec=$HOME/.local/opt/local-music/localmusic-desktop" \
  "Icon=$HOME/.local/opt/local-music/icon.png" 'Categories=Audio;Music;Player;' \
  > ~/.local/share/applications/local-music.desktop
```

**5. yt-dlp and Deno.** You don't have to install yt-dlp yourself. If it's missing or out of date, the app offers to install its own copy when it starts. If you'd rather use your own copy, put a current [yt-dlp](https://github.com/yt-dlp/yt-dlp/wiki/Installation) on your `PATH`; the `apt` version is usually too old for YouTube. Also install Deno for reliable YouTube downloads:

```sh
curl -fsSL https://deno.land/install.sh | sh
```

## Install on Windows

> [!WARNING]
> These steps haven't been tested yet. If something goes wrong, please open an issue.

The audio engine is built with [MSYS2](https://www.msys2.org), which provides Qt, mpv and FFmpeg for Windows. The window is built with the normal Windows Rust toolchain.

**1. Install the tools.**

- [MSYS2](https://www.msys2.org), in its default location `C:\msys64`
- [Node.js](https://nodejs.org) 22 or newer
- [Rust](https://rustup.rs). When the installer asks, also install the Visual Studio C++ Build Tools ("Desktop development with C++").
- WebView2 already comes with Windows 10 and 11.

**2. Install the engine's libraries.** Open the **MSYS2 UCRT64** terminal and run:

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake \
  mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-pkgconf mingw-w64-ucrt-x86_64-qt6-base \
  mingw-w64-ucrt-x86_64-mpv mingw-w64-ucrt-x86_64-ffmpeg
```

**3. Build.** Open **PowerShell**. Add the MSYS2 tools to `PATH` for this window, then build:

```powershell
$env:PATH = "C:\msys64\ucrt64\bin;$env:PATH"
git clone https://github.com/clarinho/music-player.git
cd music-player\desktop
npm install
npm run desktop:build
```

The app is `desktop\src-tauri\target\release\localmusic-desktop.exe`, with `localmusic-backend.exe` in the same folder.

**4. Run it.** The engine needs the Qt, mpv and FFmpeg DLLs from `C:\msys64\ucrt64\bin`. There are two ways to give it access:

- Add that folder to your user `PATH` permanently: Settings → System → About → Advanced system settings → Environment Variables.
- Or start the app from a PowerShell window where you've set `$env:PATH` as in step 3.

There's no self-contained Windows installer yet.

yt-dlp works the same as on Linux: the app offers to install it the first time you launch it. For reliable YouTube downloads, install Deno with `irm https://deno.land/install.ps1 | iex`.

## Using it

**Add your music.** Click **Add folder** at the bottom of the sidebar and choose a folder. It's scanned in the background. MP3, FLAC, WAV, OGG, Opus, M4A/AAC, AIFF, WMA, APE and other formats are supported. Your files are never moved, renamed or edited. Rescan the folder after you add files to it.

**Import from a link.** Click **Import link** at the top right, paste a link and press **Import**.

| Link | What happens |
|---|---|
| YouTube video, SoundCloud track | Downloads right away |
| Spotify song, Apple Music song | Shows the best YouTube matches; pick one and it downloads |
| YouTube playlist, YouTube Music album, SoundCloud set | Lists every song; tick the ones you want |
| Spotify playlist or album, Apple Music album | Lists every song with its YouTube match. Tick the ones you want, change any match, then download |

How playlist imports behave:

- Only songs with a confident match start ticked.
- A **Check** label means the match is less certain. Click the match to compare alternatives or to search YouTube again.
- Songs already in your library are marked and skipped.

Downloads keep the source's original audio format, usually Opus or M4A. Songs from Spotify and Apple Music keep the title, artist and album from the link.

Limits:

- Without signing in, Spotify only shows the first 100 songs of a playlist. Longer playlists are cut off, and the app tells you when that happens.
- Apple Music playlists, private playlists and short share links (`spotify.link/…`) aren't supported.

**Keyboard.** <kbd>Space</kbd> play or pause · <kbd>Ctrl</kbd>+<kbd>→</kbd> / <kbd>Ctrl</kbd>+<kbd>←</kbd> next or previous · <kbd>/</kbd> or <kbd>Ctrl</kbd>+<kbd>F</kbd> search · <kbd>Esc</kbd> close.

**Visualizer.** The sparkle button in the player bar opens its settings: shape, colour, presets and fine-tuning. *Panel opacity* sets how much the panels cover it. The **Now playing** button next to it gives a full-window view.

Your library, downloads and settings are stored in `~/.local/share/LocalMusic/LocalMusic` on Linux, and in `%LOCALAPPDATA%\LocalMusic\LocalMusic` on Windows.

## Updates

Each time it launches, the app checks for updates in the background. A bar appears at the top of the window when there's something to update:

- **yt-dlp is out of date or missing.** Sites like YouTube change often, and an old yt-dlp is the usual reason downloads stop working. **Update** downloads the latest yt-dlp from its official GitHub releases, checks it against the published checksums, and installs it in the app's data folder. Any copy installed on your system is left alone.
- **A new version of Local Music is out.** **Update** opens the release page. Pull the code and rebuild, or download the new build from there.

If a download fails in a way that points to an outdated yt-dlp (for example *"Requested format is not available"*), the failed import shows an **Update yt-dlp and retry** button.

<details>
<summary>For maintainers: turning on app update checks</summary>

The app compares its version with the latest GitHub release of the repository set in `desktop/package.json`:

```json
"updateRepository": "clarinho/music-player"
```

If this is left empty, the app skips its own update check; yt-dlp is still checked. Tag releases with the version number, such as `v0.3.0`; it is compared with `version` in the same file. Keep `version` the same in `package.json`, `src-tauri/Cargo.toml` and `src-tauri/tauri.conf.json`.

</details>

## Discord status

The app can show what you're playing on your Discord profile, the way Spotify does. It shows the song title, artist, album (when you hover the cover), cover art, and a live progress bar with elapsed and total time. The status clears when playback is paused or stopped, and it follows seeks and track changes. Imported tracks also get a "Listen on YouTube/SoundCloud" button that other people can see.

The status appears as "Listening to **Local Music**" by default. To show a different name, create your own application at <https://discord.com/developers/applications> and give the app its **Application ID**, either when running it or when building it:

```sh
LOCALMUSIC_DISCORD_CLIENT_ID=123456789012345678 npm start              # when running
LOCALMUSIC_DISCORD_CLIENT_ID=123456789012345678 npm run desktop:build  # built into the app
```

Discord can only show cover images that are on the public web. Imported tracks use their source's thumbnail. For your own files, the app looks the cover up by artist and title in Apple's public iTunes Search API, which means the artist and title are sent to Apple. To turn that lookup off, set `LOCALMUSIC_DISCORD_COVER_LOOKUP=0`. To turn the Discord status off completely, set `LOCALMUSIC_DISCORD=0`. If Discord isn't running, the app tries again every 15 seconds.

## Troubleshooting

**"Requested format is not available", "Sign in to confirm", or HTTP 403.** Either yt-dlp is out of date or YouTube needs Deno. Click **Update yt-dlp and retry**, and install Deno (see the install steps).

**"Music engine unavailable".** The audio engine couldn't start. Make sure FFmpeg and libmpv are installed. On Windows, make sure the MSYS2 `ucrt64\bin` folder is on `PATH`. Only one copy of the app can use the library at a time, so close any other copies.

**"Another backend is using this data directory" with no other window open.** An engine from an earlier session is still running in the background. Older builds could leave one behind if the app was killed or crashed; the engine now quits with its window. Stop it, then click **Try again**:

```sh
pkill -f localmusic-backend        # Linux
```

```powershell
Stop-Process -Name localmusic-backend*   # Windows
```

**`npm run desktop:build` says it can't replace the backend.** Close Local Music and try again. Windows locks programs that are running.

**A Spotify match is the wrong song.** Before downloading, click the match to see alternatives or to search YouTube with your own words. If it's already downloaded, remove the track and import it again.

**An imported song shows the video's title instead of the song's.** YouTube and SoundCloud imports use the uploader's tags. Right-click the song and choose **Edit info** to fix it. The file itself isn't changed.

## Development

```sh
cd desktop
npm install
npm start          # builds the engine and runs the app with live reload
npm test           # interface tests (Chromium, real engine, no network)
npm run check      # type checks
npm run screenshots  # retakes the README screenshots (Linux)
```

`npm start` builds the C++ engine first, so it needs everything from the build requirements above. To run the engine's own tests:

```sh
cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build
```

More documentation:

- [Backend and configuration](docs/BACKEND.md)
- [Protocol API](docs/API.md)
- [Interface notes](docs/FRONTEND_HANDOFF.md)
- [Visualizer brief](HANDOFF.md)
