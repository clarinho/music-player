# Handoff: particle visualizer as the background of a lightweight music player

## What this is

I'm building a lightweight Spotify-style music player. A music-reactive particle visualizer fills the background of the **entire app**, behind every screen (library, playlists, now playing). The visualizer already works as a standalone, dependency-free module. Your job is to:

1. Integrate it as the app-wide background.
2. Put all visualizer controls into **one dropdown** (see Task 1).
3. Add the new settings in Tasks 2–6.

Files in this folder:

| File | What it is |
|---|---|
| `particle-bg.js` | The visualizer module. Plain JS, no dependencies, one `<canvas>`, 2D context. Exposes `window.ParticleBackground` (also `module.exports`). |
| `preview.html` | Standalone preview/test page with the current controls (two panels: shape/colour on the left, "Music reaction" on the right). Reference only — the app's UI replaces it. |
| `HANDOFF.md` | This file. |

## How the visualizer works today

- **Spring particles** (idea from an OpenProcessing sketch I liked): ~9000 particles (4500 on small screens), each tied by a spring to a "home" point on a rotating 3D shape. The pointer pushes particles away; they spring back. Switching shape makes every particle fly to its new home, so shapes morph.
- **Shapes:** `sphere`, `torus`, `vinyl`, `note` (two beamed music notes), `wave` (a ribbon whose height is the live spectrum).
- **Colours:** `white`, `solid`, `gradient` (two colours), `rainbow` (cycling hues). Particles at the back of the shape are drawn dimmer for depth.
- **Audio pipeline** (per frame): `AnalyserNode` → 48 log-spaced bands → noise floor → blend of raw and auto-levelled values (`autoLevel`) → sensitivity → time smoothing (fast attack, `smoothing`-controlled release) → blur across neighbouring bands (`blend`). Bass = average of the lowest 6 smoothed bands. A beat = a sharp *rise* in bass (thresholds from `beatSense`).
- **Music reaction:** on beats some particles are launched outward along the shape's surface and springs suck them back (`eject`, `ejectForce`, `hangTime`, `returnPull`); `spray` launches a steady stream while bass is strong; `pulse` gently zooms the shape with bass; `ripple` deforms the surface by frequency (kept low by default); `flash` brightens on beats; `spinBoost` speeds rotation with energy; a layer of `drift` particles flies outward from the shape and speeds up with bass (`driftSpeed`).
- **Music-driven size changes are applied at draw time**, not through the springs. The springs (pull 0.01, friction 0.9 per 60 Hz step) take ~1 s to settle, which is too slow to follow a beat. Keep it that way.
- **Physics runs at a fixed 60 Hz step** (max 4 steps per frame), so speed is the same on 120 Hz screens.
- **Drawing:** solid background fill, then particles as crisp square `rect`s on whole pixels, batched into one path per (colour bucket × depth level) using a counting sort. No `shadowBlur`, filters, gradients-per-particle or `lighter` compositing: those made an earlier version slow and blurry.
- **Presets:** `Pulse` (default), `Calm`, `Bass blast`, `Fountain`, `Supernova`, `Liquid`, `Still`. They only change tuning options, never shape or colours.

### Current API

```js
const bg = ParticleBackground.create(canvas, { shape: 'sphere', colorMode: 'rainbow', /* any option */ });

bg.setShape('vinyl');                       // fires bg.onShapeChange(name)
bg.setColors({ mode: 'gradient', color: '#5ee0ff', color2: '#ff5fa2' });
bg.setOption('smoothing', 0.85);            // any option, live
bg.getOption('smoothing');
bg.applyPreset('Bass blast');
bg.burst();                                 // launch half the particles (e.g. on track change)
bg.setAnalyser(analyserNode);
bg.level;                                   // { bass, energy, beat } for other UI to react to
bg.destroy();

// Wire an <audio> element (call ONCE per element, from a user gesture):
const { context, analyser } = ParticleBackground.connectAudioElement(audioEl);

ParticleBackground.tuning   // { key: { value, min, max, step, label } } — build sliders from this
ParticleBackground.presets  // { name: { key: value, ... } }
ParticleBackground.shapes   // ['sphere', 'torus', 'vinyl', 'note', 'wave']
```

Other options passed to `create`: `count`, `size`, `radius`, `centerX`, `centerY`, `spin`, `attraction`, `damping`, `repelRadius`, `repelStrength`, `interactive`, `autoShape`, `rainbowSpeed`, `maxDpr`, `bg`.

## My preferences — please keep these

- **Smooth and appealing, not sporadic.** Reference: NoCopyrightSounds (NCS) visualizers — one coherent shape that breathes with the music.
- **Shoot-out and suck-back on beats/bass** over squiggly, wobbling edges. `ripple` stays low by default.
- **No pulsing when no music is playing** (nothing loaded, paused, or silent). It should only rotate, at the original speed (`spin: 0.6` rad/s ≈ 0.01 rad per frame). There is no simulated "idle" beat any more; don't add one back.
- **Crisp particles, solid 60 fps.** No blur.
- **Everything tunable**, with presets for quick picks.
- The pointer-repel interaction from the original sketch stays.

## Tasks

### Task 1 — One dropdown for everything (required)

Replace the preview's two separate panels with **a single dropdown/popover** in the app (e.g. a "Visualizer" button in the top bar or player bar). Inside it, in this order:

1. **Shape** — segmented buttons for the 5 shapes.
2. **Colour** — White / Solid / Gradient / Rainbow, with colour pickers shown only for Solid (1) and Gradient (2).
3. **Presets** — built-in presets plus my saved presets (Task 6).
4. **Music reaction** — the sliders, generated from `ParticleBackground.tuning`, grouped under small headings, e.g. *Levels* (sensitivity, noise floor, auto-level, smoothing, band blending), *Beats* (beat sensitivity, eject, spray, force, hang time, suck-back, flash), *Motion* (bass zoom, ripple, spin with music, drift, drift with bass), plus the new settings below.
5. **Reset** and **Copy settings** (copy JSON of all options).

Requirements: scrolls internally if taller than the window; closes on outside click and Esc; keyboard accessible (focus trap while open, visible focus); works on phones (full-width sheet from the bottom is fine). Any slider change switches the preset highlight to "Custom". All settings persist in `localStorage` (wrap in try/catch).

### Task 2 — Screen shake on bass

A short jolt of the whole visualizer (not the app UI) on strong beats, NCS-style.

- Options: `shake` (0–1, default 0.15) — strength; `shakeDecay` optional internal constant (~0.85 per step).
- Implementation: on a beat, set a shake amount proportional to beat strength × `shake`; each frame offset the drawing origin (`cx`, `cy`) by a small random or noise-based vector (max ~12 CSS px at `shake: 1`) that decays. Apply to shape and drift particles together.
- Off under `prefers-reduced-motion`. No shake with no music.

### Task 3 — Colour that reacts to the music

- `colorReact` (0–1, default 0.3): amount of hue shift / brightening driven by energy.
- `beatHue` (0–180°, default 30): hue jump on each beat that eases back. For white or solid colours, brighten/saturate instead of changing hue.
- `ejectColor`: optional separate colour for particles while they're airborne (launched by eject/spray). Use the existing per-particle `air` value: when `air > 0.02`, draw in the eject colour bucket. Off by default (follow the main colour).
- Keep colours bucketed (counting sort into a limited number of fill colours). Don't set a `fillStyle` per particle.

### Task 4 — Trails (optional, off by default)

- `trails` (0–1, default 0). At 0, rendering is exactly as now.
- **Do not** implement trails by drawing a translucent rectangle over the whole canvas each frame: that blurs everything, and I don't want blur.
- Do: store each particle's previous screen position and, for **airborne particles only** (`air > 0.02`), draw a 1-px line from the previous to the current position, batched per colour bucket, with length/alpha scaled by `trails`. Resting particles stay crisp squares.
- Check the frame rate with `Supernova` + trails at 1. If it drops below 60 fps, cap the number of trail segments.

### Task 5 — Basic settings

Expose these as sliders (most already exist as options; they need ranges and UI):

| Option | Range | Default | Notes |
|---|---|---|---|
| `count` | 1000–20000 | auto (9000 / 4500) | Reallocates arrays. Apply on slider release, not on every input event. |
| `size` | 1–4 CSS px | 2 | |
| `radius` | 0.15–0.5 | 0.3 | Shape size as a fraction of the smaller screen side. |
| `spin` | 0–2 rad/s | 0.6 | Base rotation with no music. |
| `repelStrength` | 0–60 | 28 | Pointer push. |
| `repelRadius` | 0–250 CSS px | 90 | Pointer push radius. |

### Task 6 — Save my own presets

- "Save as preset" asks for a name in an inline field (no `prompt()`), then stores `{ name: { ...all tuning + basic options } }` in `localStorage`.
- My presets appear after the built-in ones with rename and delete actions. Built-ins can't be deleted.
- Add `bg.getSettings()` (returns all current tuning/basic options) and `bg.applySettings(obj)` to the module, so presets work without the UI.
- Optional: import/export presets as JSON (copy/paste box).

## Integrating into the music player

- **Layering:** one `<canvas>` with `position: fixed; inset: 0; z-index: 0`, and the app UI above it. The visualizer listens for pointer events on `window`, so the canvas does **not** need pointer events (`pointer-events: none` is fine) and buttons on top still work. Make the app's panels translucent (e.g. dark with ~70% opacity + `backdrop-filter: blur()`) so the visualizer shows through. If `backdrop-filter` costs too much with the canvas animating underneath, fall back to plain translucent panels.
- **Centre the shape** where it looks best per screen with `setOption('centerX'/'centerY'/'radius')`, e.g. behind the album art on the now-playing view, and smaller/offset on library views. Animate between positions only if it stays smooth.
- **Audio:** use a single `AudioContext` and one `<audio>` element for the whole app. Call `connectAudioElement` once (calling `createMediaElementSource` twice on the same element throws) on the first user-initiated play, then `bg.setAnalyser(analyser)`. Call `context.resume()` on play.
- **CORS:** if audio files come from another origin, set `audioEl.crossOrigin = 'anonymous'` and serve them with CORS headers, otherwise the analyser returns all zeros and the visualizer won't react at all.
- **Spotify itself can't drive this.** Spotify's Web Playback SDK and preview streams are DRM-protected or cross-origin without CORS, so their audio can't be analysed. The player must play audio files it can access (local files, own server with CORS, etc.).
- **Track change:** optionally call `bg.burst()` for a transition. Paused/stopped must produce no pulses (the module already treats silence as zero; keep it that way).
- **Performance:** keep the rest of the app light while the visualizer runs. Avoid layout thrash on every frame; if other UI reacts to `bg.level`, update with CSS variables or transforms.
- **Hidden tab:** `requestAnimationFrame` pauses automatically; make sure resuming doesn't cause a jump (dt is already clamped).

## How to test

- **Test track:** generate a WAV with a 120 bpm kick, hi-hats and a swelling chord (numpy + `wave` works). Play it in headless Chrome with `--autoplay-policy=no-user-gesture-required` and load it via `set_input_files` on a file input.
- **No-music check:** downscale the canvas each 50 ms for 1.5 s and measure the mean radius of lit pixels. With nothing playing, or paused, the swing should be ~2–3% (rotation noise only). With the test track it should clearly pulse on each kick.
- **Beat check:** poll `bg.level.beat` while the test track plays. It should fire on every kick (every 0.5 s) and not on hi-hats.
- **Frame rate:** count `requestAnimationFrame` calls over 2 s at device pixel ratio 2. Target: 60 fps with the default preset and with Supernova.
- **Screenshots** of each shape × colour mode on a beat and between beats, at desktop width and at 390 px wide.

## Acceptance checklist

- [ ] Visualizer fills the background of every screen of the app; UI stays readable on top.
- [ ] One dropdown holds shape, colour, presets and every reaction setting.
- [ ] Screen shake, colour reaction, trails, basic settings and saved presets work and persist.
- [ ] No pulses, shakes, flashes or ejects with no music or when paused; rotation continues.
- [ ] 60 fps on a typical laptop with the default settings; particles stay crisp.
- [ ] `prefers-reduced-motion` turns off shake, ejecting, zoom and flashes.
- [ ] Works on a 390 px-wide phone screen.
