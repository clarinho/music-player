import { call, onEvent } from '../bridge';
import './particle-bg.js'; // the original module; registers window.ParticleBackground

// ---- the module's API (see particle-bg.js / HANDOFF.md) ------------------------------
export type ColorMode = 'white' | 'solid' | 'gradient' | 'rainbow';
export interface Colors { mode: ColorMode; color: string; color2: string }
export interface Spec { value: number; min: number; max: number; step: number; label: string; group: string; release?: boolean }
interface Engine {
  shape: string;
  level: { bass: number; energy: number; beat: boolean };
  setShape(shape: string): void;
  setColors(colors: Partial<Colors>): void;
  setOption(key: string, value: number | boolean): void;
  getOption(key: string): number;
  applyPreset(name: string): void;
  setAnalyser(analyser: unknown): void;
  burst(): void;
  destroy(): void;
  onShapeChange: ((shape: string) => void) | null;
}
interface Module {
  create(canvas: HTMLCanvasElement, options: Record<string, unknown>): Engine;
  tuning: Record<string, Omit<Spec, 'group'>>;
  presets: Record<string, Record<string, number>>;
  shapes: string[];
}
const PB = (window as unknown as { ParticleBackground: Module }).ParticleBackground;

const GROUPS: Record<string, string> = {
  sensitivity: 'Levels', threshold: 'Levels', autoLevel: 'Levels', smoothing: 'Levels', blend: 'Levels',
  beatSense: 'Beats', eject: 'Beats', spray: 'Beats', ejectForce: 'Beats', hangTime: 'Beats', returnPull: 'Beats', flash: 'Beats',
  pulse: 'Motion', ripple: 'Motion', spinBoost: 'Motion', drift: 'Motion', driftSpeed: 'Motion',
};
// Options the module accepts but does not list in `tuning` (HANDOFF.md task 5 ranges).
const BASICS: Record<string, Spec> = {
  count: { value: 0, min: 1000, max: 20000, step: 500, label: 'Particles', group: 'Basics', release: true },
  size: { value: 2, min: 1, max: 4, step: 0.5, label: 'Particle size', group: 'Basics' },
  radius: { value: 0.3, min: 0.15, max: 0.5, step: 0.01, label: 'Shape size', group: 'Basics' },
  spin: { value: 0.6, min: 0, max: 2, step: 0.05, label: 'Rotation', group: 'Basics' },
  repelStrength: { value: 28, min: 0, max: 60, step: 1, label: 'Pointer push', group: 'Basics' },
  repelRadius: { value: 90, min: 0, max: 250, step: 5, label: 'Pointer radius', group: 'Basics' },
};
export const tuning: Record<string, Spec> = {
  ...Object.fromEntries(Object.entries(PB.tuning).map(([k, v]) => [k, { ...v, group: GROUPS[k] ?? 'Other' }])),
  ...BASICS,
};
const defaults = () => Object.fromEntries(Object.entries(tuning).map(([k, v]) => [k, v.value]));
const BASIC_KEYS = Object.keys(BASICS);

/**
 * App-level preset: every reaction near its maximum so beats and bass are unmistakable.
 * Full auto-level normalises each band to its own recent range (quiet or loud tracks both
 * drive it); a higher floor and fast release let bass fall back between kicks, so each kick
 * is a separate pump (measured: bass ~0.07 between kicks, 1.0 on them) instead of a shape
 * that stays inflated. Hard suck-back so the burst re-forms quickly.
 * Eject stays moderate so the shape bursts and re-forms instead of scattering.
 */
const DEBUG: Record<string, number> = {
  sensitivity: 1.4, threshold: 0.35, autoLevel: 1, smoothing: 0.15, blend: 0.4,
  beatSense: 1, eject: 0.45, spray: 0.2, ejectForce: 30, hangTime: 0.15, returnPull: 2.8, flash: 1,
  pulse: 0.32, ripple: 0.2, spinBoost: 2, drift: 900, driftSpeed: 4,
};

// ---- backend spectrum -> AnalyserNode-shaped input ----------------------------------
const BANDS = 48, MIN_HZ = 30, MAX_HZ = 16000, SAMPLE_RATE = 48000, FFT = 2048;

/**
 * Serves the backend's 48 linear band magnitudes (30 Hz–16 kHz, log-spaced) as the byte
 * spectrum an AnalyserNode would produce, so the module's own noise floor, auto-level,
 * smoothing, blending and beat detection run unchanged. Values are converted to decibels
 * and mapped over the analyser's default −100…−30 dB range; they are never passed through
 * as if they were already 0…255 bytes.
 *
 * Bins outside 30 Hz–16 kHz take the nearest band. That matters: the module's six bass
 * bands all read the lowest bins (~23–47 Hz), so leaving them silent would remove beats.
 */
class BandAnalyser {
  readonly fftSize = FFT;
  readonly frequencyBinCount = FFT / 2;
  readonly minDecibels = -100;
  readonly maxDecibels = -30;
  /** Backend magnitude 1.0 (a full-scale tone) ≈ −10 dB per bin in a Web Audio analyser. */
  static offsetDb = -10;
  bands = new Float32Array(BANDS);
  #bandOf = Uint8Array.from({ length: FFT / 2 }, (_, i) => {
    const hz = Math.min(MAX_HZ, Math.max(MIN_HZ, (i * SAMPLE_RATE) / FFT));
    return Math.min(BANDS - 1, Math.floor((BANDS * Math.log(hz / MIN_HZ)) / Math.log(MAX_HZ / MIN_HZ)));
  });
  getByteFrequencyData(out: Uint8Array) {
    const range = this.maxDecibels - this.minDecibels;
    for (let i = 0; i < out.length; i++) {
      const m = this.bands[this.#bandOf[i] ?? BANDS - 1];
      const db = m > 1e-7 ? 20 * Math.log10(m) + BandAnalyser.offsetDb : -Infinity;
      out[i] = db === -Infinity ? 0 : Math.max(0, Math.min(255, Math.round(((db - this.minDecibels) / range) * 255)));
    }
  }
}

// ---- host ---------------------------------------------------------------------------
interface Saved { panelOpacity: number; enabled: boolean; shape: string; colors: Colors; options: Record<string, number>; autoShape: boolean; preset: string; userPresets: Record<string, Record<string, number>> }
// v2: option scales changed when the original module replaced the stand-in renderer.
const KEY = 'localmusic.visualizer.v2';

export type Placement = 'library' | 'nowPlaying';
// Shape position per screen; `scale` multiplies the user's shape size.
const placements: Record<Placement, { centerX: number; centerY: number; scale: number }> = {
  library: { centerX: 0.6, centerY: 0.46, scale: 1 },
  nowPlaying: { centerX: 0.5, centerY: 0.39, scale: 0.92 },
};

class VisualizerHost {
  enabled = $state(true);
  /** Tint of the large panels over the visualizer, 0.15 (clear) … 0.9 (dark). */
  panelOpacity = $state(0.4);
  shape = $state('sphere');
  colors = $state<Colors>({ mode: 'white', color: '#5ee0ff', color2: '#ff5fa2' });
  options = $state<Record<string, number>>(defaults());
  autoShape = $state(false);
  preset = $state('Pulse');
  userPresets = $state<Record<string, Record<string, number>>>({});

  readonly tuning = tuning;
  readonly presets: Record<string, Record<string, number>> = { ...PB.presets, Debug: DEBUG };
  readonly shapes = PB.shapes;

  #engine: Engine | null = null;
  #canvas: HTMLCanvasElement | null = null;
  #analyser = new BandAnalyser();
  #placement: Placement = 'library';
  #analysisOn = false;
  #playing = false;

  constructor() {
    try {
      const saved: Partial<Saved> = JSON.parse(localStorage.getItem(KEY) ?? '{}');
      if (typeof saved.enabled === 'boolean') this.enabled = saved.enabled;
      if (typeof saved.panelOpacity === 'number') this.panelOpacity = Math.min(0.9, Math.max(0.15, saved.panelOpacity));
      if (saved.shape && this.shapes.includes(saved.shape)) this.shape = saved.shape;
      if (saved.colors) this.colors = { ...this.colors, ...saved.colors };
      if (saved.options) this.options = { ...this.options, ...pick(saved.options, Object.keys(tuning)) };
      if (typeof saved.autoShape === 'boolean') this.autoShape = saved.autoShape;
      if (typeof saved.preset === 'string') this.preset = saved.preset;
      if (saved.userPresets) this.userPresets = saved.userPresets;
    } catch { /* unreadable settings: start from defaults */ }
  }

  get level() { return this.#engine?.level ?? { bass: 0, energy: 0, beat: false }; }

  mount(canvas: HTMLCanvasElement) {
    this.#canvas = canvas;
    this.setPanelOpacity(this.panelOpacity);
    onEvent(event => {
      if (event.event !== 'analysis.frame') return;
      const f = event.data;
      if (f.enabled && f.ready && f.bands?.length === BANDS) this.#analyser.bands.set(f.bands);
      else this.#analyser.bands.fill(0);
    });
    document.addEventListener('visibilitychange', () => this.#sync());
    this.#sync();
  }

  setPlaying(playing: boolean) { this.#playing = playing; this.#sync(); }
  trackChanged() { if (this.#playing) this.#engine?.burst(); }
  place(placement: Placement) { this.#placement = placement; this.#applyLayout(); }

  setPanelOpacity(value: number) {
    this.panelOpacity = value;
    document.documentElement.style.setProperty('--pane-alpha', String(value));
    this.#save();
  }
  setEnabled(enabled: boolean) { this.enabled = enabled; this.#save(); this.#sync(); }
  setShape(shape: string) { this.shape = shape; this.#engine?.setShape(shape); this.#save(); }
  setColors(colors: Partial<Colors>) { this.colors = { ...this.colors, ...colors }; this.#engine?.setColors(this.colors); this.#save(); }
  setAutoShape(on: boolean) { this.autoShape = on; this.#engine?.setOption('autoShape', on); this.#save(); }
  setOption(key: string, value: number) {
    this.options[key] = value;
    if (!BASIC_KEYS.includes(key)) this.preset = 'Custom';
    this.#push(key, value);
    this.#save();
  }
  applyPreset(name: string) {
    const user = this.userPresets[name];
    const values = user ? { ...this.options, ...user }
      : this.presets[name] ? { ...this.options, ...Object.fromEntries(Object.entries(PB.tuning).map(([k, v]) => [k, this.presets[name][k] ?? v.value])) }
      : null;
    if (!values) return;
    this.options = values;
    for (const [k, v] of Object.entries(values)) this.#push(k, v);
    this.preset = name;
    this.#save();
  }
  savePreset(name: string) {
    const clean = name.trim().slice(0, 40);
    if (!clean || this.presets[clean] || clean === 'Custom') return false;
    this.userPresets = { ...this.userPresets, [clean]: { ...this.options } };
    this.preset = clean; this.#save(); return true;
  }
  renamePreset(from: string, to: string) {
    const clean = to.trim().slice(0, 40);
    if (!clean || clean === from || this.presets[clean] || this.userPresets[clean] || !this.userPresets[from]) return false;
    const { [from]: value, ...rest } = this.userPresets;
    this.userPresets = { ...rest, [clean]: value };
    if (this.preset === from) this.preset = clean;
    this.#save(); return true;
  }
  deletePreset(name: string) {
    const { [name]: _, ...rest } = this.userPresets;
    this.userPresets = rest;
    if (this.preset === name) this.preset = 'Custom';
    this.#save();
  }
  reset() {
    this.options = defaults();
    for (const [k, v] of Object.entries(this.options)) this.#push(k, v);
    this.preset = 'Pulse';
    this.setAutoShape(false);
    this.setColors({ mode: 'white' });
  }
  settingsJson() { return JSON.stringify({ shape: this.shape, colors: this.colors, autoShape: this.autoShape, ...this.options }, null, 2); }

  /** Sends one option to the module; `radius` is scaled for the current screen. */
  #push(key: string, value: number) {
    if (!this.#engine) return;
    if (key === 'radius') this.#applyLayout();
    else if (key === 'count') this.#engine.setOption('count', value || 0);
    else this.#engine.setOption(key, value);
  }
  #applyLayout() {
    if (!this.#engine) return;
    const p = placements[this.#placement];
    this.#engine.setOption('centerX', p.centerX);
    this.#engine.setOption('centerY', p.centerY);
    this.#engine.setOption('radius', (this.options.radius || 0.3) * p.scale);
  }
  #save() {
    try {
      const value: Saved = { panelOpacity: this.panelOpacity, enabled: this.enabled, shape: this.shape, colors: this.colors, options: this.options, autoShape: this.autoShape, preset: this.preset, userPresets: this.userPresets };
      localStorage.setItem(KEY, JSON.stringify(value));
    } catch { /* storage unavailable: settings last for this session */ }
  }

  /** Create/destroy the engine; request backend analysis only while visible and playing. */
  #sync() {
    const visible = this.enabled && !document.hidden && !!this.#canvas;
    if (visible && !this.#engine) {
      this.#engine = PB.create(this.#canvas!, {
        ...this.options, count: this.options.count || 0, shape: this.shape,
        colorMode: this.colors.mode, color: this.colors.color, color2: this.colors.color2, autoShape: this.autoShape,
      });
      this.#engine.setAnalyser(this.#analyser);
      this.#engine.onShapeChange = (shape: string) => { this.shape = shape; this.#save(); };
      this.#applyLayout();
    }
    if (!this.enabled && this.#engine) {
      this.#engine.destroy(); this.#engine = null;
      const ctx = this.#canvas?.getContext('2d');
      if (ctx && this.#canvas) { ctx.fillStyle = '#000'; ctx.fillRect(0, 0, this.#canvas.width, this.#canvas.height); }
    }
    const want = visible && this.#playing;
    if (want !== this.#analysisOn) {
      this.#analysisOn = want;
      if (!want) this.#analyser.bands.fill(0);
      call('analysis.enable', { enabled: want }).catch(() => { this.#analysisOn = false; });
    }
  }
}

function pick(source: Record<string, number>, keys: string[]) {
  return Object.fromEntries(keys.filter(k => typeof source[k] === 'number').map(k => [k, source[k]]));
}

export const visualizer = new VisualizerHost();
// Test hook (e2e builds only): read the module's live level without touching the UI.
if (import.meta.env.MODE === 'e2e') (window as unknown as { __visualizer: VisualizerHost }).__visualizer = visualizer;
