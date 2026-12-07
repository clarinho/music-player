/*
 * Particle shapes — a music-reactive spring-particle background (NCS-style reaction).
 *
 * Each particle is tied by a spring to a "home" point on a rotating 3D shape.
 * The pointer pushes particles away; they spring back. Switching shape morphs.
 * Music: the spectrum is smoothed over time and across neighbouring frequencies,
 * then deforms the shape symmetrically; bass gently zooms the shape and speeds up
 * a field of particles drifting outward. With no music it only rotates.
 *
 * No dependencies. One <canvas>, 2D context, crisp square particles.
 *
 *   const bg = ParticleBackground.create(canvas, { shape: 'sphere', colorMode: 'rainbow' });
 *   bg.setShape('vinyl');               // 'sphere' | 'torus' | 'vinyl' | 'note' | 'wave'
 *   bg.setColors({ mode: 'gradient', color: '#5ee0ff', color2: '#ff5fa2' });
 *                                       // 'white' | 'solid' | 'gradient' | 'rainbow'
 *   bg.setAnalyser(analyser);           // from ParticleBackground.connectAudioElement(audioEl)
 *   bg.setOption('sensitivity', 1.2);   // any tuning option below, live
 *   bg.level                            // { bass, energy, beat } for the rest of your UI
 */
(function (global) {
  'use strict';

  var SHAPES = ['sphere', 'torus', 'vinyl', 'note', 'wave'];

  // Tuning options shown as sliders in the preview. min/max/step are for UI building.
  var TUNING = {
    sensitivity: { value: 1.0,  min: 0,   max: 3,    step: 0.05, label: 'Sensitivity' },
    threshold:   { value: 0.3,  min: 0,   max: 0.8,  step: 0.01, label: 'Noise floor' },
    autoLevel:   { value: 0.35, min: 0,   max: 1,    step: 0.05, label: 'Auto-level' },
    smoothing:   { value: 0.75, min: 0,   max: 0.98, step: 0.01, label: 'Smoothing' },
    blend:       { value: 0.6,  min: 0,   max: 1,    step: 0.05, label: 'Band blending' },
    beatSense:   { value: 0.5,  min: 0,   max: 1,    step: 0.05, label: 'Beat sensitivity' },
    eject:       { value: 0.3,  min: 0,   max: 1,    step: 0.05, label: 'Beat eject' },
    spray:       { value: 0.1,  min: 0,   max: 1,    step: 0.05, label: 'Bass spray' },
    ejectForce:  { value: 22,   min: 0,   max: 60,   step: 1,    label: 'Eject force' },
    hangTime:    { value: 0.5,  min: 0,   max: 1,    step: 0.05, label: 'Hang time' },
    returnPull:  { value: 1.0,  min: 0.2, max: 3,    step: 0.1,  label: 'Suck-back pull' },
    pulse:       { value: 0.08, min: 0,   max: 0.4,  step: 0.01, label: 'Bass zoom' },
    ripple:      { value: 0.06, min: 0,   max: 0.6,  step: 0.01, label: 'Shape ripple' },
    flash:       { value: 0.15, min: 0,   max: 1,    step: 0.05, label: 'Beat flash' },
    spinBoost:   { value: 0.6,  min: 0,   max: 3,    step: 0.1,  label: 'Spin with music' },
    drift:       { value: 500,  min: 0,   max: 2000, step: 50,   label: 'Drift particles' },
    driftSpeed:  { value: 1.0,  min: 0,   max: 4,    step: 0.1,  label: 'Drift with bass' }
  };

  // Reaction presets: they only change the tuning options, not shape or colours.
  var PRESETS = {
    'Pulse':      {},   // the defaults
    'Calm':       { sensitivity: 0.8, smoothing: 0.9, blend: 0.8, beatSense: 0.3, eject: 0.08, spray: 0, ejectForce: 12, hangTime: 0.3, returnPull: 0.7, pulse: 0.06, ripple: 0.05, flash: 0, spinBoost: 0.3, drift: 300, driftSpeed: 0.5 },
    'Bass blast': { sensitivity: 1.2, smoothing: 0.6, beatSense: 0.6, eject: 0.45, spray: 0.05, ejectForce: 34, hangTime: 0.2, returnPull: 2.6, pulse: 0.12, ripple: 0, flash: 0.35, spinBoost: 0.8, drift: 700, driftSpeed: 2 },
    'Fountain':   { sensitivity: 1.1, smoothing: 0.7, beatSense: 0.4, eject: 0.15, spray: 0.8, ejectForce: 26, hangTime: 0.85, returnPull: 0.5, pulse: 0.05, ripple: 0, flash: 0.1, spinBoost: 0.5, drift: 400, driftSpeed: 1 },
    'Supernova':  { sensitivity: 1.3, smoothing: 0.55, beatSense: 0.75, eject: 1, spray: 0.3, ejectForce: 60, hangTime: 0.7, returnPull: 1.2, pulse: 0.15, ripple: 0, flash: 0.6, spinBoost: 1.5, drift: 1200, driftSpeed: 3 },
    'Liquid':     { sensitivity: 1.0, smoothing: 0.85, blend: 0.9, beatSense: 0.4, eject: 0, spray: 0, pulse: 0.1, ripple: 0.4, flash: 0.1, spinBoost: 0.6, drift: 500, driftSpeed: 1 },
    'Still':      { sensitivity: 0, eject: 0, spray: 0, pulse: 0, ripple: 0, flash: 0, spinBoost: 0, drift: 200, driftSpeed: 0 }
  };

  var DEFAULTS = {
    shape: 'sphere',
    colorMode: 'white',
    color: '#ffffff',
    color2: '#7a5cff',
    bg: '#000000',
    count: 0,            // 0 = auto (9000 desktop, 4500 small screens)
    size: 2,             // particle size in CSS px
    radius: 0.3,         // shape radius as a fraction of the smaller screen side
    centerX: 0.5,
    centerY: 0.5,
    spin: 0.6,           // rotation speed with no music (rad/s), same as the original sketch
    attraction: 0.01,
    damping: 0.9,
    repelRadius: 90,
    repelStrength: 28,
    interactive: true,
    autoShape: false,
    rainbowSpeed: 50,
    maxDpr: 2
  };
  for (var tk in TUNING) DEFAULTS[tk] = TUNING[tk].value;

  var TILT = { sphere: 0.3, torus: 1.05, vinyl: 1.15, note: 0, wave: 0.5 };
  var BINS = 48, HUES = 36, GRADS = 24, DEPTHS = 3;

  function hexToRgb(h) {
    var n = parseInt(String(h).replace('#', ''), 16);
    return [(n >> 16) & 255, (n >> 8) & 255, n & 255];
  }
  function clamp01(v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

  function create(canvas, options) {
    options = options || {};
    var o = {}, k;
    for (k in DEFAULTS) o[k] = DEFAULTS[k];
    for (k in options) o[k] = options[k];

    var ctx = canvas.getContext('2d', { alpha: false });
    var reduce = global.matchMedia && global.matchMedia('(prefers-reduced-motion: reduce)').matches;

    var W = 1, H = 1, cssW = 1, cssH = 1, dpr = 1;
    var N = 0, px, py, vx, vy, hx, hy, hz, sz, hue, gk, fk, qx, qy, bk, order, counts;
    var shape = SHAPES.indexOf(o.shape) >= 0 ? o.shape : 'sphere';
    var angle = 0, time = 0, acc = 0, last = performance.now(), raf = 0, running = true;
    var mouseX = -1e9, mouseY = -1e9, mouseOn = false;
    var analyser = o.analyser || null, freq = null;
    var raw = new Float32Array(BINS), lv = new Float32Array(BINS), lvS = new Float32Array(BINS);
    var peak = new Float32Array(BINS).fill(0.2), floorA = new Float32Array(BINS);
    var bass = 0, bassZoom = 0, energy = 0, lastBeat = -9, lastAuto = 0, kick = 0, flashV = 0;
    var bassHist = [0, 0, 0, 0], air, R_ = 1;
    var palette = [], nColors = 1;
    var DM = 0, dx_, dy_, da_, dd_, dl_;   // drift particles
    var seed = 987654321;
    function rnd() { seed ^= seed << 13; seed ^= seed >>> 17; seed ^= seed << 5; return (seed >>> 0) / 4294967296; }

    // ---------- shapes ----------
    var notePixels = null;
    function getNotePixels() {
      if (notePixels) return notePixels;
      var S = 220, c = document.createElement('canvas');
      c.width = c.height = S;
      var g = c.getContext('2d');
      g.fillStyle = '#fff';
      function head(x, y) { g.save(); g.translate(x, y); g.rotate(-0.42); g.beginPath(); g.ellipse(0, 0, 27, 19, 0, 0, Math.PI * 2); g.fill(); g.restore(); }
      head(62, 168); head(162, 148);
      g.fillRect(80, 40, 13, 128); g.fillRect(180, 20, 13, 128);
      g.beginPath(); g.moveTo(80, 40); g.lineTo(193, 20); g.lineTo(193, 52); g.lineTo(80, 72); g.closePath(); g.fill();
      var d = g.getImageData(0, 0, S, S).data, pts = [];
      for (var y = 0; y < S; y++) for (var x = 0; x < S; x++) if (d[(y * S + x) * 4 + 3] > 128) pts.push(x, y);
      notePixels = { pts: pts, S: S };
      return notePixels;
    }

    function buildHomes() {
      var i, u, v, r;
      if (shape === 'sphere') {
        for (i = 0; i < N; i++) {
          var y = 1 - 2 * (i + 0.5) / N; r = Math.sqrt(1 - y * y);
          var th = i * 2.399963;
          hx[i] = Math.cos(th) * r; hy[i] = y; hz[i] = Math.sin(th) * r;
        }
      } else if (shape === 'torus') {
        var R = 0.7, rr = 0.3;
        for (i = 0; i < N; i++) {
          u = (i / N) * Math.PI * 2; v = ((i * 0.6180339887 * 37) % 1) * Math.PI * 2;
          hx[i] = (R + rr * Math.cos(v)) * Math.cos(u); hy[i] = rr * Math.sin(v); hz[i] = (R + rr * Math.cos(v)) * Math.sin(u);
        }
      } else if (shape === 'vinyl') {
        var label = Math.floor(N * 0.1);
        for (i = 0; i < N; i++) {
          u = rnd() * Math.PI * 2;
          if (i < label) r = 0.05 + Math.sqrt(rnd()) * 0.17;
          else { r = 0.3 + 0.7 * Math.sqrt(rnd()); r = Math.round(r * 30) / 30 + (rnd() - 0.5) * 0.006; }
          hx[i] = Math.cos(u) * r; hy[i] = (rnd() - 0.5) * 0.01; hz[i] = Math.sin(u) * r;
        }
      } else if (shape === 'note') {
        var np = getNotePixels(), cnt = np.pts.length / 2, half = np.S / 2;
        for (i = 0; i < N; i++) {
          var j = Math.floor(rnd() * cnt) * 2;
          hx[i] = (np.pts[j] + rnd() - half) / half * 0.95;
          hy[i] = (np.pts[j + 1] + rnd() - half) / half * 0.95;
          hz[i] = (rnd() - 0.5) * 0.1;
        }
      } else {
        var cols = Math.ceil(Math.sqrt(N * 3)), rows = Math.ceil(N / cols);
        for (i = 0; i < N; i++) {
          hx[i] = ((i % cols) / (cols - 1) - 0.5) * 2.4;
          hz[i] = (Math.floor(i / cols) / Math.max(1, rows - 1) - 0.5) * 1.0;
          hy[i] = 0;
        }
      }
      var lo = 1e9, hi = -1e9;
      for (i = 0; i < N; i++) {
        hue[i] = Math.atan2(hz[i], hx[i]) / (Math.PI * 2) * 360 + hy[i] * 80;
        gk[i] = shape === 'vinyl' ? Math.sqrt(hx[i] * hx[i] + hz[i] * hz[i]) : hy[i];
        if (gk[i] < lo) lo = gk[i]; if (gk[i] > hi) hi = gk[i];
      }
      var span = hi - lo || 1;
      for (i = 0; i < N; i++) {
        gk[i] = (gk[i] - lo) / span;
        // frequency position 0..1 (bass..highs), mirrored so the shape deforms symmetrically
        var key;
        if (shape === 'sphere') key = Math.abs(hy[i]);                                   // equator bass, poles highs
        else if (shape === 'torus') key = Math.abs(Math.atan2(hz[i], hx[i])) / Math.PI;  // mirrored around the ring
        else if (shape === 'vinyl') key = gk[i];                                         // centre bass, rim highs
        else if (shape === 'note') key = 1 - gk[i];                                      // heads bass, beam highs
        else key = 0;
        fk[i] = clamp01(key) * 0.85;
      }
    }

    function sampleLevel(f) { // f 0..1 -> smoothed level, interpolated between bins
      var x = f * (BINS - 1), b = x | 0, t = x - b;
      return b >= BINS - 1 ? lvS[BINS - 1] : lvS[b] * (1 - t) + lvS[b + 1] * t;
    }

    function waveHeights(t) {
      for (var i = 0; i < N; i++) {
        var x = hx[i], z = hz[i];
        var f = Math.abs(x / 1.2) * 0.85;   // mirrored: bass in the middle, highs at both ends
        hy[i] = -(sampleLevel(f) * o.ripple * 3.2 * Math.exp(-z * z * 7)) - 0.05 * Math.sin(x * 4 + t * 1.2 + z * 5) + 0.15;
      }
    }

    // ---------- colours ----------
    function buildPalette() {
      palette = [];
      var m = o.colorMode;
      if (m === 'rainbow') {
        for (var h = 0; h < HUES; h++) palette.push('hsl(' + Math.round(h * 360 / HUES) + ',95%,64%)');
      } else if (m === 'gradient') {
        var a = hexToRgb(o.color), b = hexToRgb(o.color2);
        for (var gI = 0; gI < GRADS; gI++) {
          var t = gI / (GRADS - 1);
          palette.push('rgb(' + Math.round(a[0] + (b[0] - a[0]) * t) + ',' + Math.round(a[1] + (b[1] - a[1]) * t) + ',' + Math.round(a[2] + (b[2] - a[2]) * t) + ')');
        }
      } else palette.push(m === 'solid' ? o.color : '#ffffff');
      nColors = palette.length;
      counts = new Uint32Array(nColors * DEPTHS + 1);
    }

    // ---------- setup ----------
    function alloc() {
      var want = o.count || (Math.min(cssW, cssH) < 600 ? 4500 : 9000);
      if (want !== N) {
        N = want;
        px = new Float32Array(N); py = new Float32Array(N); vx = new Float32Array(N); vy = new Float32Array(N);
        hx = new Float32Array(N); hy = new Float32Array(N); hz = new Float32Array(N);
        sz = new Float32Array(N); hue = new Float32Array(N); gk = new Float32Array(N); fk = new Float32Array(N);
        qx = new Float32Array(N); qy = new Float32Array(N); air = new Float32Array(N);
        bk = new Uint16Array(N); order = new Uint32Array(N);
        buildHomes();
        for (var i = 0; i < N; i++) { var a = rnd() * 6.283, d = rnd() * 40; px[i] = Math.cos(a) * d; py[i] = Math.sin(a) * d; }
      }
      allocDrift();
    }

    function spawnDrift(i, anywhere) {
      var a = rnd() * 6.2832, R = Math.min(cssW, cssH) * o.radius;
      var d = anywhere ? R * (0.9 + rnd() * 2.5) : R * (0.9 + rnd() * 0.4);
      dx_[i] = Math.cos(a) * d; dy_[i] = Math.sin(a) * d; da_[i] = a; dd_[i] = 0.4 + rnd() * 1.2; dl_[i] = anywhere ? 1 : 0;
    }
    function allocDrift() {
      var want = Math.round(o.drift);
      if (want === DM) return;
      DM = want;
      dx_ = new Float32Array(DM); dy_ = new Float32Array(DM); da_ = new Float32Array(DM); dd_ = new Float32Array(DM); dl_ = new Float32Array(DM);
      for (var i = 0; i < DM; i++) spawnDrift(i, true);
    }

    function resize() {
      dpr = Math.min(o.maxDpr, global.devicePixelRatio || 1);
      cssW = Math.max(1, canvas.clientWidth); cssH = Math.max(1, canvas.clientHeight);
      W = Math.round(cssW * dpr); H = Math.round(cssH * dpr);
      canvas.width = W; canvas.height = H;
      alloc();
    }

    // ---------- audio ----------
    var blurTmp = new Float32Array(BINS);
    function listen(t) {
      var silent = true;
      if (analyser) {
        var n = analyser.frequencyBinCount;
        if (!freq || freq.length !== n) freq = new Uint8Array(n);
        analyser.getByteFrequencyData(freq);
        var top = n * 0.7, tot = 0;
        for (var b = 0; b < BINS; b++) {
          var lo = Math.floor(Math.pow(top, b / BINS)), hi = Math.max(lo + 1, Math.floor(Math.pow(top, (b + 1) / BINS)));
          var s = 0; for (var i = lo; i < hi; i++) s += freq[i];
          raw[b] = s / (hi - lo) / 255; tot += raw[b];
        }
        silent = tot / BINS < 0.02;
      }

      var thr = o.threshold, sens = o.sensitivity, al = o.autoLevel;
      var release = 0.5 - o.smoothing * 0.48, attack = Math.min(1, release * 2.5 + 0.1);
      for (var q = 0; q < BINS; q++) {
        var v = 0;
        if (!silent) {
          var g = clamp01((raw[q] - thr) / (1 - thr));
          peak[q] = Math.max(g, peak[q] * 0.998, 0.12);
          floorA[q] = Math.min(g, floorA[q] + 0.002);
          var nl = clamp01((g - floorA[q]) / Math.max(0.08, peak[q] - floorA[q]));
          v = clamp01(sens * ((1 - al) * g + al * nl));
        }
        lv[q] += (v - lv[q]) * (v > lv[q] ? attack : release);
      }
      // blend neighbouring bands (gaussian-ish blur), so the shape bends smoothly
      var rad = Math.round(o.blend * 6);
      if (rad > 0) {
        for (var c = 0; c < BINS; c++) {
          var ws = 0, sum = 0;
          for (var d = -rad; d <= rad; d++) {
            var j = c + d; if (j < 0 || j >= BINS) continue;
            var w = 1 - Math.abs(d) / (rad + 1); ws += w; sum += lv[j] * w;
          }
          blurTmp[c] = sum / ws;
        }
        lvS.set(blurTmp);
      } else lvS.set(lv);

      var bs = 0, all = 0;
      for (var z = 0; z < BINS; z++) { all += lvS[z]; if (z < 6) bs += lvS[z]; }
      bass = bs / 6;
      energy += (all / BINS - energy) * 0.1;
      bassZoom += (bass - bassZoom) * (bass > bassZoom ? 0.35 : 0.12);

      var rise = bass - Math.min(bassHist[0], bassHist[1], bassHist[2], bassHist[3]);
      bassHist.shift(); bassHist.push(bass);
      var bsn = o.beatSense;
      if (rise > 0.34 - bsn * 0.28 && bass > 0.6 - bsn * 0.45 && t - lastBeat > 0.22) {
        lastBeat = t;
        if (!reduce) { flashV = 1; eject(o.eject * (0.5 + bass * 0.7), 1); }
        if (o.autoShape && t - lastAuto > 8 && bass > 0.6) {
          lastAuto = t;
          api.setShape(SHAPES[(SHAPES.indexOf(shape) + 1) % SHAPES.length]);
        }
      }
    }

    // ---------- shoot particles out along the shape; springs suck them back ----------
    function launch(i, force) {
      var dx = qx[i] / R_, dy = qy[i] / R_;           // projected surface direction (front-facing points move less: looks 3D)
      dx += (rnd() - 0.5) * 0.35; dy += (rnd() - 0.5) * 0.35;
      var v = force * (0.55 + rnd() * 0.9);
      vx[i] += dx * v; vy[i] += dy * v; air[i] = 1;
    }
    function eject(amount, scale) {
      if (amount <= 0 || o.ejectForce <= 0) return;
      for (var i = 0; i < N; i++) if (rnd() < amount * (1.15 - fk[i] * 0.6)) launch(i, o.ejectForce * scale);
    }

    // ---------- simulation step (fixed 60 Hz) ----------
    function step(R, cosA, sinA, cosT, sinT) {
      var rr = o.repelRadius, rr2 = rr * rr, rs = o.repelStrength, att = o.attraction * o.returnPull, damp = o.damping;
      var hang = 0.9 + 0.085 * o.hangTime;
      var kv = kick * 1.4;
      R_ = R;
      if (!reduce && o.spray > 0 && bass > 0.15) {       // continuous spray, follows the bass
        var nS = o.spray * bass * bass * N * 0.006;
        nS = Math.floor(nS) + (rnd() < nS % 1 ? 1 : 0);
        for (var sI = 0; sI < nS; sI++) launch(Math.floor(rnd() * N), o.ejectForce * 0.6);
      }
      for (var i = 0; i < N; i++) {
        var x = hx[i], y = hy[i], z = hz[i];
        var x1 = x * cosA + z * sinA, z1 = -x * sinA + z * cosA;
        var y2 = y * cosT - z1 * sinT, z2 = y * sinT + z1 * cosT;
        var p = 3 / (3 + z2);
        var homeX = x1 * R * p, homeY = y2 * R * p;
        sz[i] = z2; qx[i] = homeX; qy[i] = homeY;
        var ax = (homeX - px[i]) * att, ay = (homeY - py[i]) * att;
        if (mouseOn) {
          var dx = px[i] - mouseX, dy = py[i] - mouseY, d2 = dx * dx + dy * dy;
          if (d2 > 0.1 && d2 < rr2) { var d = Math.sqrt(d2), f = rs * (1 - d / rr) / d; ax += dx * f; ay += dy * f; }
        }
        if (kv > 0.01) {
          var l = Math.sqrt(px[i] * px[i] + py[i] * py[i]) + 1, kk = kv * (0.4 + ((i * 7919) % 100) / 100);
          ax += px[i] / l * kk; ay += py[i] / l * kk;
        }
        var dmp = damp;
        if (air[i] > 0.02) { dmp = hang + (damp - hang) * (1 - air[i]); air[i] *= 0.96; }
        vx[i] = (vx[i] + ax) * dmp; vy[i] = (vy[i] + ay) * dmp;
        px[i] += vx[i]; py[i] += vy[i];
      }
    }

    // ---------- frame ----------
    function frame(now) {
      if (!running) return;
      raf = requestAnimationFrame(frame);
      var dt = Math.min(0.1, (now - last) / 1000); last = now;
      time += dt;
      listen(time);

      var tilt = TILT[shape];
      var R = Math.min(cssW, cssH) * o.radius;
      if (shape === 'wave') waveHeights(time);

      acc += dt;
      var steps = 0;
      while (acc >= 1 / 60 && steps < 4) {
        acc -= 1 / 60; steps++;
        if (!reduce) angle += o.spin * (1 + energy * o.spinBoost) / 60;
        var a = (shape === 'note' || shape === 'wave') ? Math.sin(angle * 0.8) * (shape === 'note' ? 0.7 : 0.35) : angle;
        step(R, Math.cos(a), Math.sin(a), Math.cos(tilt), Math.sin(tilt));
        kick *= 0.86; flashV *= 0.88;
      }
      if (steps === 4) acc = 0;

      // colour + depth buckets (counting sort)
      var nb = nColors * DEPTHS, i, b;
      for (b = 0; b <= nb; b++) counts[b] = 0;
      var m = o.colorMode, shift = time * o.rainbowSpeed;
      for (i = 0; i < N; i++) {
        var ci = 0;
        if (m === 'rainbow') { var h = (hue[i] + shift) % 360; if (h < 0) h += 360; ci = Math.floor(h / 360 * HUES) % HUES; }
        else if (m === 'gradient') { var gy = shape === 'wave' ? (0.25 - hy[i]) / 0.85 : gk[i]; ci = Math.max(0, Math.min(GRADS - 1, Math.floor(gy * GRADS))); }
        var di = sz[i] < -0.25 ? 0 : sz[i] < 0.3 ? 1 : 2;
        b = ci * DEPTHS + di; bk[i] = b; counts[b + 1]++;
      }
      for (b = 1; b <= nb; b++) counts[b] += counts[b - 1];
      for (i = 0; i < N; i++) order[counts[bk[i]]++] = i;

      ctx.globalAlpha = 1;
      ctx.fillStyle = o.bg;
      ctx.fillRect(0, 0, W, H);
      var gsz = Math.max(1, Math.round(o.size * dpr)), off = gsz / 2;
      var cx = cssW * o.centerX * dpr, cy = cssH * o.centerY * dpr;
      var zoom = reduce ? 0 : bassZoom * o.pulse;

      // drift particles: fly outward from the shape, faster with bass
      if (DM) {
        var dsp = (18 + bassZoom * bassZoom * 260 * o.driftSpeed) * dt;
        var maxD = Math.hypot(cssW, cssH) * 0.6;
        ctx.fillStyle = m === 'rainbow' ? 'hsl(' + Math.round(shift % 360) + ',90%,70%)' : m === 'white' ? '#ffffff' : o.color;
        for (var pass = 0; pass < 2; pass++) {
          ctx.globalAlpha = pass ? 0.75 : 0.3;
          ctx.beginPath();
          for (var q2 = 0; q2 < DM; q2++) {
            if (pass === 0) { // move once
              var sp = dsp * dd_[q2];
              dx_[q2] += Math.cos(da_[q2]) * sp; dy_[q2] += Math.sin(da_[q2]) * sp;
              dl_[q2] = Math.min(1, dl_[q2] + dt * 1.5);
              if (Math.abs(dx_[q2]) > cssW * 0.6 || Math.abs(dy_[q2]) > cssH * 0.6 || Math.hypot(dx_[q2], dy_[q2]) > maxD) spawnDrift(q2, false);
            }
            var bright = dd_[q2] > 1 ? 1 : 0;
            if (bright !== pass || dl_[q2] < 0.3) continue;
            var ds = (dd_[q2] > 1 ? 2 : 1.5) * dpr;
            ctx.rect((cx + dx_[q2] * (1 + zoom) * dpr) | 0, (cy + dy_[q2] * (1 + zoom) * dpr) | 0, Math.round(ds), Math.round(ds));
          }
          ctx.fill();
        }
      }

      var fl = flashV * o.flash * 0.6;
      var alphas = [1, Math.min(1, 0.72 + fl), Math.min(1, 0.42 + fl)];
      var rip = reduce || shape === 'wave' ? 0 : o.ripple, vinylLift = shape === 'vinyl';
      var start = 0;
      for (b = 0; b < nb; b++) {
        var end = counts[b];
        if (end > start) {
          ctx.fillStyle = palette[Math.floor(b / DEPTHS)];
          ctx.globalAlpha = alphas[b % DEPTHS];
          ctx.beginPath();
          for (var q = start; q < end; q++) {
            var pI = order[q], l1 = rip ? sampleLevel(fk[pI]) : 0, ex, ey;
            if (vinylLift) { ex = qx[pI] * zoom; ey = qy[pI] * zoom - l1 * rip * R * 0.8; }
            else { var mm = (1 + l1 * rip) * (1 + zoom) - 1; ex = qx[pI] * mm; ey = qy[pI] * mm; }
            ctx.rect((cx + (px[pI] + ex) * dpr - off) | 0, (cy + (py[pI] + ey) * dpr - off) | 0, gsz, gsz);
          }
          ctx.fill();
        }
        start = end;
      }
      ctx.globalAlpha = 1;
    }

    // ---------- pointer ----------
    function onMove(e) {
      if (!o.interactive) return;
      var r = canvas.getBoundingClientRect();
      mouseX = e.clientX - r.left - cssW * o.centerX;
      mouseY = e.clientY - r.top - cssH * o.centerY;
      mouseOn = true;
    }
    function onUp(e) { if (e.pointerType !== 'mouse') mouseOn = false; }
    function onLeave() { mouseOn = false; }
    global.addEventListener('pointermove', onMove, { passive: true });
    global.addEventListener('pointerdown', onMove, { passive: true });
    global.addEventListener('pointerup', onUp);
    global.addEventListener('pointercancel', onLeave);
    document.addEventListener('pointerleave', onLeave);
    global.addEventListener('blur', onLeave);

    buildPalette();
    var ro = new ResizeObserver(resize);
    resize();
    ro.observe(canvas);
    raf = requestAnimationFrame(frame);

    var api = {
      shapes: SHAPES.slice(),
      get shape() { return shape; },
      get level() { return { bass: bass, energy: energy, beat: flashV > 0.5 }; },
      getOption: function (key) { return o[key]; },
      setShape: function (name) {
        if (SHAPES.indexOf(name) < 0 || name === shape) return;
        shape = name; buildHomes();
        if (api.onShapeChange) api.onShapeChange(name);
      },
      onShapeChange: null,
      setColors: function (c) {
        if (c.mode) o.colorMode = c.mode;
        if (c.color) o.color = c.color;
        if (c.color2) o.color2 = c.color2;
        buildPalette();
      },
      setAnalyser: function (a) { analyser = a || null; },
      burst: function () { eject(0.5, 1); },
      applyPreset: function (name) {
        var pr = PRESETS[name]; if (!pr) return;
        for (var key in TUNING) o[key] = key in pr ? pr[key] : TUNING[key].value;
        allocDrift();
      },
      setOption: function (key, value) {
        o[key] = value;
        if (key === 'count') { N = 0; alloc(); }
        if (key === 'drift') allocDrift();
        if (key === 'maxDpr') resize();
        if (key === 'color' || key === 'color2' || key === 'colorMode') buildPalette();
      },
      destroy: function () {
        running = false; cancelAnimationFrame(raf); ro.disconnect();
        global.removeEventListener('pointermove', onMove);
        global.removeEventListener('pointerdown', onMove);
        global.removeEventListener('pointerup', onUp);
        global.removeEventListener('pointercancel', onLeave);
        global.removeEventListener('blur', onLeave);
        document.removeEventListener('pointerleave', onLeave);
      }
    };
    return api;
  }

  // Wires an <audio>/<video> element to an AnalyserNode. Call once per element,
  // from a user gesture (play button / file pick) so the AudioContext may start.
  function connectAudioElement(el, opts) {
    opts = opts || {};
    var AC = global.AudioContext || global.webkitAudioContext;
    var context = new AC();
    var source = context.createMediaElementSource(el);
    var analyser = context.createAnalyser();
    analyser.fftSize = opts.fftSize || 2048;
    analyser.smoothingTimeConstant = opts.smoothing != null ? opts.smoothing : 0.6;
    source.connect(analyser);
    analyser.connect(context.destination);
    return { context: context, analyser: analyser };
  }

  var exported = { create: create, connectAudioElement: connectAudioElement, shapes: SHAPES.slice(), tuning: TUNING, presets: PRESETS };
  if (typeof module === 'object' && module.exports) module.exports = exported;
  global.ParticleBackground = exported;
})(typeof window !== 'undefined' ? window : this);
