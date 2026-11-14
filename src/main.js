// Focus Glasses: realistic through-the-glasses view of visual noise cancelling.
import { clamp, easeInOut, mk, loadImage, rrect, FILTER_OK, cheapBlur } from './util.js';
import { makeGlasses, drawPutOn } from './glasses.js';
import { drawHUD, drawTaskBrackets } from './hud.js';
import { MotionTracker, handGeom } from './tracking.js';

const $ = (s) => document.querySelector(s);
const canvas = $('#view');
const o = canvas.getContext('2d');

// file: full plate with its own table (used for your own video); far: only the room beyond the desk (demo).
// grade relights everything you keep so it belongs to the new room.
const SPACES = {
  library: { name: 'Reading room', file: 'assets/spaces/library.jpg', far: 'assets/spaces/far_library.jpg', tint: '#ffb070', tintA: 0.12, dark: 0.05,
    grade: { mul: '#ffd6ad', mulA: 0.5, glow: [0.22, 0.05, 0.75, 'rgba(255,190,120,0.22)'], screen: 0.55 } },
  window: { name: 'Window study', file: 'assets/spaces/window.jpg', far: 'assets/spaces/far_window.jpg', tint: '#fff3e0', tintA: 0.05, dark: 0,
    grade: { mul: '#eef3f9', mulA: 0.3, glow: [0.5, -0.1, 0.9, 'rgba(255,255,255,0.16)'], screen: 0.3 } },
  night: { name: 'Night study', file: 'assets/spaces/night.jpg', far: 'assets/spaces/far_night.jpg', tint: '#ff9a50', tintA: 0.16, dark: 0.3,
    grade: { mul: '#4d5672', mulA: 0.85, glow: [0.16, 0.78, 0.6, 'rgba(255,150,80,0.42)'], screen: 0.85 } },
};

const S = {
  mode: 'blur', space: 'library', strength: 0.9, hud: true, peek: false,
  wear: 0, wearTarget: 0, lastNow: performance.now(), wornAt: 0,
  held: 0, toast: null, flash: null,
  src: null, demo: null,
};

let W = 0, H = 0, G = null;
let raw, rawX, bg, bgX, fg, fgX, proc, procX, tmp, tmpX, grainPat = null;

/* ---------------- sizing ---------------- */
function resize() {
  const r = canvas.getBoundingClientRect();
  const dpr = Math.min(2, window.devicePixelRatio || 1);
  const w = Math.max(320, Math.min(1600, Math.round(r.width * dpr)));
  if (w === W) return;
  W = w; H = Math.round(W * 9 / 16);
  canvas.width = W; canvas.height = H;
  [raw, bg, fg, proc, tmp] = [mk(W, H), mk(W, H), mk(W, H), mk(W, H), mk(W, H)];
  [rawX, bgX, fgX, procX, tmpX] = [raw, bg, fg, proc, tmp].map((c) => c.getContext('2d'));
  G = makeGlasses(W, H);
  const gc = mk(192, 192), gx = gc.getContext('2d'), id = gx.createImageData(192, 192);
  for (let i = 0; i < id.data.length; i += 4) { const v = 128 + (Math.random() - 0.5) * 90; id.data[i] = id.data[i + 1] = id.data[i + 2] = v; id.data[i + 3] = 255; }
  gx.putImageData(id, 0, 0);
  grainPat = o.createPattern(gc, 'repeat');
}
new ResizeObserver(resize).observe(canvas);

function coverMatrix(sw, sh, extra = 1, cyFrac = 0.5, t = 0, motion = false) {
  const s = Math.max(W / sw, H / sh) * extra;
  let dx = 0, dy = 0, rot = 0;
  if (motion) {
    dx = W * (0.005 * Math.sin(t * 0.37) + 0.0025 * Math.sin(t * 0.83 + 1));
    dy = H * (0.004 * Math.sin(t * 0.29 + 0.5) + 0.002 * Math.sin(t * 0.71));
    rot = 0.0022 * Math.sin(t * 0.23);
  }
  return new DOMMatrix().translate(W / 2 + dx, H / 2 + dy).rotate(rot * 180 / Math.PI).scale(s).translate(-sw / 2, -sh * cyFrac);
}

/* ---------------- demo source: real POV photo with precomputed object masks ---------------- */
const SW = 626, SH = 417;
const EVENTS = [
  { obj: 'phone', period: 13, offset: 6.5, dur: 3.4, title: 'Phone alert held', sub: 'Shown after session', cycle: -1 },
  { obj: 'monitor', period: 19, offset: 12, dur: 3.2, title: 'Chat alert held', sub: 'Shown after session', cycle: -1 },
];

class DemoSource {
  constructor(a) {
    Object.assign(this, a);
    this.kind = 'demo'; this.w = SW; this.h = SH; this.shadowAlpha = 0; this.bases = {};
    this.keep = new Set(['hands', 'laptop']);
    this.keepC = mk(SW, SH); this.shadowC = mk(SW, SH);
    this.alpha = {};
    this.rebuild();
  }
  matrix(t) { return coverMatrix(SW, SH, 1.06, 0.53, t, true); }
  eventAlpha(ev, t) {
    const k = t - ev.offset; if (k < 0) return 0;
    const p = k % ev.period; if (p > ev.dur) return 0;
    return Math.min(1, p / 0.25, (ev.dur - p) / 0.4);
  }
  update(now, t) {
    for (const ev of EVENTS) {
      const k = t - ev.offset; if (k < 0) continue;
      const cyc = Math.floor(k / ev.period);
      if (cyc !== ev.cycle && k % ev.period < 0.5) {
        ev.cycle = cyc;
        if (S.wear > 0.95 && !this.keep.has(ev.obj)) { S.held++; S.toast = { title: ev.title, sub: ev.sub, t0: now }; }
      }
    }
  }
  drawDistractions(x, t) {
    const pa = this.eventAlpha(EVENTS[0], t), ma = this.eventAlpha(EVENTS[1], t);
    if (pa > 0) {
      x.save(); x.translate(498.5, 181.5); x.rotate(0.02);
      x.fillStyle = `rgba(255,255,255,${0.2 * pa})`; rrect(x, -17, -29, 34, 58, 3); x.fill();
      x.fillStyle = `rgba(248,248,250,${0.95 * pa})`; rrect(x, -15, -26, 30, 12, 2.5); x.fill();
      x.fillStyle = `rgba(52,199,89,${pa})`; rrect(x, -13.5, -24, 5.5, 5.5, 1.2); x.fill();
      x.fillStyle = `rgba(30,30,34,${0.85 * pa})`; x.fillRect(-6, -23.6, 17, 2.1);
      x.fillStyle = `rgba(110,110,118,${0.8 * pa})`; x.fillRect(-6, -20.2, 12, 1.8);
      x.restore();
    }
    if (ma > 0) {
      x.fillStyle = `rgba(30,32,38,${0.96 * ma})`; rrect(x, 384, 21, 54, 20, 2.5); x.fill();
      x.strokeStyle = `rgba(255,255,255,${0.25 * ma})`; x.lineWidth = 0.6; x.stroke();
      x.fillStyle = `rgba(124,92,255,${ma})`; x.beginPath(); x.arc(390.5, 31, 3.2, 0, 7); x.fill();
      x.fillStyle = `rgba(255,255,255,${0.9 * ma})`; x.fillRect(396, 25.5, 30, 2.2);
      x.fillStyle = `rgba(170,170,180,${0.85 * ma})`; x.fillRect(396, 30.5, 36, 1.8); x.fillRect(396, 34.5, 24, 1.8);
    }
  }
  drawRaw(x, t) { x.drawImage(this.desk, 0, 0, SW, SH); this.drawDistractions(x, t); }
  drawBlur(x, level, t) {
    const L = [this.desk, ...this.blurs], lv = clamp(level) * 3, i = Math.min(2, Math.floor(lv)), f = lv - i;
    x.drawImage(L[i], 0, 0, SW, SH);
    if (f > 0) { const ga = x.globalAlpha; x.globalAlpha = ga * f; x.drawImage(L[i + 1], 0, 0, SW, SH); x.globalAlpha = ga; }
    // what the blurred background still lets through: a soft glow when a screen lights up
    const pa = this.eventAlpha(EVENTS[0], t), ma = this.eventAlpha(EVENTS[1], t);
    for (const [a, cx, cy, r] of [[pa, 498, 176, 34], [ma, 411, 31, 30]]) {
      if (a <= 0 || this.keep.has(a === pa ? 'phone' : 'monitor')) continue;
      const g = x.createRadialGradient(cx, cy, 0, cx, cy, r);
      g.addColorStop(0, `rgba(255,255,255,${0.32 * a})`); g.addColorStop(1, 'rgba(255,255,255,0)');
      x.fillStyle = g; x.fillRect(cx - r, cy - r, r * 2, r * 2);
    }
  }
  drawPeriph(x) { x.drawImage(this.blurs[0], 0, 0, SW, SH); }
  // the real desk with the clutter removed, and the room beyond its far edge swapped for the space
  drawPlate(x, plate, name) {
    if (!plate.far) return;
    if (!this.bases[name]) {
      const c = mk(this.clean.width, this.clean.height), cx = c.getContext('2d');
      const r = mk(c.width, c.height), rx = r.getContext('2d');
      rx.drawImage(plate.far, 0, 0, r.width, r.height);
      rx.globalCompositeOperation = 'destination-in'; rx.drawImage(this.far, 0, 0, r.width, r.height);
      cx.drawImage(this.clean, 0, 0); cx.drawImage(r, 0, 0);
      this.bases[name] = c;
    }
    x.drawImage(this.bases[name], 0, 0, SW, SH);
  }
  screenQuad() { return this.keep.has('laptop') ? [[260, 132], [430, 132], [432, 226], [259, 228]] : null; }
  rebuild() {
    const k = this.keepC.getContext('2d');
    k.clearRect(0, 0, SW, SH);
    for (const id of this.keep) k.drawImage(this.masks[id], 0, 0);
    const d = k.getImageData(0, 0, SW, SH).data; let s = 0;
    for (let i = 3; i < d.length; i += 4) s += d[i];
    this.keepArea = s / 255 / (SW * SH);
    const sh = this.shadowC.getContext('2d');
    sh.clearRect(0, 0, SW, SH);
    if (FILTER_OK) sh.filter = 'blur(7px)';
    sh.drawImage(this.keepC, 3, 7);
    sh.filter = 'none';
    sh.globalCompositeOperation = 'source-in'; sh.fillStyle = '#000'; sh.fillRect(0, 0, SW, SH); sh.globalCompositeOperation = 'source-over';
  }
  blockedText() { return String(this.meta.filter((m) => m.id !== 'hands' && !this.keep.has(m.id)).length); }
  taskQuad(M) {
    if (!this.keep.has('laptop')) return null;
    return [[259, 131], [431, 131], [434, 234], [257, 236]].map(([px, py]) => { const p = M.transformPoint(new DOMPoint(px, py)); return [p.x, p.y]; });
  }
  hit(px, py) {
    const ix = Math.round(px), iy = Math.round(py);
    if (ix < 0 || iy < 0 || ix >= SW || iy >= SH) return null;
    let best = null;
    for (const m of this.meta) {
      if (this.alpha[m.id][iy * SW + ix] > 110 && (!best || this.area[m.id] < this.area[best])) best = m.id;
    }
    return best;
  }
  tap(px, py, now) {
    const id = this.hit(px, py);
    if (!id) return;
    const m = this.meta.find((q) => q.id === id);
    if (m.locked) { notice('Hands always stay'); S.flash = { id, t0: now }; return; }
    if (this.keep.has(id)) this.keep.delete(id); else this.keep.add(id);
    this.rebuild();
    S.flash = { id, t0: now };
    notice(`${m.label} · ${this.keep.has(id) ? 'kept' : 'removed'}`);
  }
}

async function loadDemo() {
  const [desk, b1, b2, b3, clean, farImg, meta] = await Promise.all([
    loadImage('assets/demo/desk.jpg'), loadImage('assets/demo/desk_blur1.jpg'), loadImage('assets/demo/desk_blur2.jpg'), loadImage('assets/demo/desk_blur3.jpg'),
    loadImage('assets/demo/desk_clean.jpg'), loadImage('assets/demo/far.png'),
    fetch('assets/demo/masks/objects.json').then((r) => r.json()),
  ]);
  const far = mk(SW, SH), fx = far.getContext('2d', { willReadFrequently: true });
  fx.drawImage(farImg, 0, 0, SW, SH);
  const fd = fx.getImageData(0, 0, SW, SH);
  for (let i = 0; i < fd.data.length; i += 4) { fd.data[i + 3] = fd.data[i]; fd.data[i] = fd.data[i + 1] = fd.data[i + 2] = 255; }
  fx.putImageData(fd, 0, 0);
  const masks = {}, alpha = {}, area = {};
  await Promise.all(meta.map(async (m) => {
    const img = await loadImage(`assets/demo/masks/${m.id}.png`);
    const c = mk(SW, SH), x = c.getContext('2d', { willReadFrequently: true });
    x.drawImage(img, 0, 0, SW, SH);
    const id = x.getImageData(0, 0, SW, SH), a = new Uint8Array(SW * SH); let s = 0;
    for (let i = 0; i < a.length; i++) { const v = id.data[i * 4]; a[i] = v; s += v; id.data[i * 4] = id.data[i * 4 + 1] = id.data[i * 4 + 2] = 255; id.data[i * 4 + 3] = v; }
    x.putImageData(id, 0, 0);
    masks[m.id] = c; alpha[m.id] = a; area[m.id] = s;
  }));
  const d = new DemoSource({ desk, blurs: [b1, b2, b3], clean, far, meta, masks });
  d.alpha = alpha; d.area = area;
  return d;
}

/* ---------------- media source: uploaded photo/video or live camera ---------------- */
let landmarker = null, lmLoading = null, lastTs = 0;
function loadLandmarker() {
  if (lmLoading) return lmLoading;
  lmLoading = (async () => {
    try {
      setStatus('Loading hand tracking model');
      const base = new URL('./', document.baseURI).href;
      const { HandLandmarker } = await import('../vendor/mediapipe/vision_bundle.js');
      const { default: b64 } = await import('../vendor/mediapipe/hand_landmarker.js');
      const bin = atob(b64), model = new Uint8Array(bin.length);
      for (let i = 0; i < bin.length; i++) model[i] = bin.charCodeAt(i);
      const fileset = { wasmLoaderPath: base + 'vendor/mediapipe/wasm/vision_wasm_internal.js', wasmBinaryPath: base + 'vendor/mediapipe/wasm/vision_wasm_internal.wasm' };
      const opts = (delegate) => ({ baseOptions: { modelAssetBuffer: model, delegate }, runningMode: 'VIDEO', numHands: 2 });
      try { landmarker = await HandLandmarker.createFromOptions(fileset, opts('GPU')); }
      catch (e) { landmarker = await HandLandmarker.createFromOptions(fileset, opts('CPU')); }
      setStatus('Hand tracking on · drag to set the work area');
    } catch (e) {
      console.error(e);
      setStatus('Could not load hand tracking. Drag to set the work area');
    }
  })();
  return lmLoading;
}

class MediaSource {
  constructor(el, kind, w0, h0) {
    this.el = el; this.kind = kind;
    const s = 960 / Math.max(w0, h0);
    this.w = Math.round(w0 * Math.min(1, s)); this.h = Math.round(h0 * Math.min(1, s));
    this.srcC = mk(this.w, this.h); this.blurC = mk(this.w / 2, this.h / 2);
    this.mw = Math.round(this.w / 3); this.mh = Math.round(this.h / 3);
    this.keepC = mk(this.mw, this.mh); this.shadowC = mk(this.mw, this.mh);
    this.tracker = new MotionTracker(); this.tracker.resize(this.w, this.h);
    this.hands = []; this.handsT = 0; this.zone = null; this.autoZone = null; this.autoA = 0;
    this.env = { x: 0, y: 0 }; this.lastVT = -1; this.frames = 0; this.keepArea = 0.3; this.shadowAlpha = 0.42;
  }
  matrix() { return coverMatrix(this.w, this.h, 1, 0.5); }
  fresh() {
    if (this.kind === 'image') return this.frames < 3;
    const v = this.el; if (v.readyState < 2) return false;
    if (this.kind === 'camera') return true;
    if (v.currentTime === this.lastVT) return false;
    this.lastVT = v.currentTime; return true;
  }
  update(now) {
    if (!this.fresh()) return;
    this.frames++;
    this.srcC.getContext('2d').drawImage(this.el, 0, 0, this.w, this.h);
    if (landmarker) {
      const ts = Math.max(lastTs + 1, now); lastTs = ts;
      try {
        const res = landmarker.detectForVideo(this.srcC, ts);
        if (res && res.landmarks && res.landmarks.length) { this.hands = res.landmarks.map((l) => handGeom(l, this.w, this.h)); this.handsT = now; }
        else if (now - this.handsT > 350) this.hands = [];
      } catch (e) { /* keep last */ }
    }
    if (!this.zone) {
      if (this.hands.length) {
        let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity, sc = 0;
        for (const h of this.hands) { x0 = Math.min(x0, h.box.x); y0 = Math.min(y0, h.box.y); x1 = Math.max(x1, h.box.x + h.box.w); y1 = Math.max(y1, h.box.y + h.box.h); sc += h.scale; }
        const pad = sc / this.hands.length * 1.1, T = { x: x0 - pad, y: y0 - pad, w: x1 - x0 + 2 * pad, h: y1 - y0 + 2 * pad }, A = this.autoZone;
        this.autoZone = A ? { x: A.x + (T.x - A.x) * 0.25, y: A.y + (T.y - A.y) * 0.25, w: A.w + (T.w - A.w) * 0.25, h: A.h + (T.h - A.h) * 0.25 } : T;
        this.autoA = Math.min(1, this.autoA + 0.2);
      } else this.autoA = Math.max(0, this.autoA - 0.025);
    }
    if (this.kind !== 'image') {
      const rects = this.hands.map((h) => h.box);
      const z = this.zone || (this.autoA > 0.2 ? this.autoZone : null); if (z) rects.push(z);
      const m = this.tracker.update(this.srcC, rects);
      this.env.x += m.dx; this.env.y += m.dy;
      if (this.zone) { this.zone.x += m.dx; this.zone.y += m.dy; }
    }
    this.buildKeep();
  }
  buildKeep() {
    const k = this.keepC.getContext('2d', { willReadFrequently: true }), sx = this.mw / this.w, sy = this.mh / this.h;
    k.clearRect(0, 0, this.mw, this.mh);
    k.fillStyle = '#fff'; k.strokeStyle = '#fff'; k.lineCap = 'round'; k.lineJoin = 'round';
    const z = this.zone || (this.autoA > 0 ? this.autoZone : null);
    if (z) { k.globalAlpha = this.zone ? 1 : this.autoA; rrect(k, z.x * sx, z.y * sy, z.w * sx, z.h * sy, Math.min(z.w * sx, z.h * sy) * 0.2); k.fill(); k.globalAlpha = 1; }
    for (const h of this.hands) {
      k.lineWidth = h.scale * sx * 0.95; k.beginPath(); k.moveTo(h.arm[0] * sx, h.arm[1] * sy); k.lineTo(h.arm[2] * sx, h.arm[3] * sy); k.stroke();
      k.lineWidth = h.scale * sx * 0.45; k.beginPath(); h.hull.forEach((q, i) => (i ? k.lineTo(q.x * sx, q.y * sy) : k.moveTo(q.x * sx, q.y * sy))); k.closePath(); k.fill(); k.stroke();
    }
    if (this.frames % 15 === 1) {
      const d = k.getImageData(0, 0, this.mw, this.mh).data; let s = 0;
      for (let i = 3; i < d.length; i += 4) s += d[i];
      this.keepArea = s / 255 / (this.mw * this.mh);
    }
    const sh = this.shadowC.getContext('2d'); sh.clearRect(0, 0, this.mw, this.mh);
    if (FILTER_OK) sh.filter = 'blur(3px)';
    sh.drawImage(this.keepC, 1, 3); sh.filter = 'none';
    sh.globalCompositeOperation = 'source-in'; sh.fillStyle = '#000'; sh.fillRect(0, 0, this.mw, this.mh); sh.globalCompositeOperation = 'source-over';
  }
  drawRaw(x) { x.drawImage(this.srcC, 0, 0, this.w, this.h); }
  drawBlur(x, level) {
    x.drawImage(this.srcC, 0, 0, this.w, this.h);
    if (level <= 0) return;
    cheapBlur(this.srcC, this.blurC, 7);
    const ga = x.globalAlpha; x.globalAlpha = ga * clamp(level * 1.25); x.drawImage(this.blurC, 0, 0, this.w, this.h); x.globalAlpha = ga;
  }
  drawPeriph(x) { this.drawBlur(x, 0.35); }
  screenQuad() { return null; }
  drawPlate(x, plates) {
    const plate = plates.full; if (!plate) return;
    const m = 0.14, bw = this.w * (1 + 2 * m), bh = this.h * (1 + 2 * m);
    const s = Math.max(bw / plate.width, bh / plate.height), pw = plate.width * s, ph = plate.height * s;
    const ox = clamp(this.env.x, -m * this.w, m * this.w), oy = clamp(this.env.y, -m * this.h, m * this.h);
    x.drawImage(plate, (this.w - pw) / 2 + ox, (this.h - ph) / 2 + oy, pw, ph);
  }
  blockedText() { return 'all'; }
  taskQuad(M) {
    const z = this.zone || (this.autoA > 0.5 ? this.autoZone : null); if (!z) return null;
    return [[z.x, z.y], [z.x + z.w, z.y], [z.x + z.w, z.y + z.h], [z.x, z.y + z.h]].map(([px, py]) => { const p = M.transformPoint(new DOMPoint(px, py)); return [p.x, p.y]; });
  }
  tap(px, py) {
    const w = this.w * 0.42, h = this.h * 0.38;
    this.zone = { x: px - w / 2, y: py - h / 2, w, h };
    notice('Work area set');
  }
  setZone(r) { this.zone = r; notice('Work area set'); }
  dispose() {
    if (this.kind === 'camera' && this.el.srcObject) this.el.srcObject.getTracks().forEach((t) => t.stop());
    if (this.kind !== 'image') { this.el.pause(); this.el.remove(); }
    if (this.url) URL.revokeObjectURL(this.url);
  }
}

/* ---------------- plates ---------------- */
const plates = {};
async function plate(name) {
  if (!plates[name]) plates[name] = Promise.all([loadImage(SPACES[name].file), loadImage(SPACES[name].far)]).then(([full, far]) => ({ full, far }));
  return plates[name];
}
let plateImg = null;

/* ---------------- render ---------------- */
function render(now) {
  requestAnimationFrame(render);
  const src = S.src;
  if (!src || !W) return;
  const t = now / 1000;
  const dt = Math.min(0.05, (now - S.lastNow) / 1000); S.lastNow = now;
  const step = dt / 2.6;
  S.wear += clamp(S.wearTarget - S.wear, -step, step);
  if (S.wear >= 1 && !S.wornAt) S.wornAt = now;
  if (S.wear <= 0) S.wornAt = 0;
  const frameIn = easeInOut(clamp(S.wear / 0.35));
  const cancelIn = easeInOut(clamp((S.wear - 0.3) / 0.4));
  const hudIn = clamp((S.wear - 0.6) / 0.4);
  const level = cancelIn * S.strength;

  src.update(now, t);
  const M = src.matrix(t);
  const sw = src.w, sh = src.h;

  // 1. raw world
  rawX.setTransform(1, 0, 0, 1, 0, 0); rawX.fillStyle = '#000'; rawX.fillRect(0, 0, W, H);
  rawX.setTransform(M); src.drawRaw(rawX, t); rawX.setTransform(1, 0, 0, 1, 0, 0);

  // 2. cancelled background
  bgX.setTransform(1, 0, 0, 1, 0, 0);
  if (S.mode === 'blur') {
    bgX.setTransform(M); src.drawBlur(bgX, level, t); bgX.setTransform(1, 0, 0, 1, 0, 0);
    bgX.fillStyle = `rgba(8,10,14,${0.2 * level})`; bgX.fillRect(0, 0, W, H);
    bgX.globalCompositeOperation = 'saturation'; bgX.fillStyle = `rgba(128,128,128,${0.4 * level})`; bgX.fillRect(0, 0, W, H);
    bgX.globalCompositeOperation = 'source-over';
  } else {
    bgX.drawImage(raw, 0, 0);
    const k = clamp(S.strength / 0.9);
    if (plateImg && cancelIn > 0) {
      tmpX.setTransform(1, 0, 0, 1, 0, 0); tmpX.globalCompositeOperation = 'copy';
      tmpX.setTransform(M); src.drawPlate(tmpX, plateImg, S.space); tmpX.setTransform(1, 0, 0, 1, 0, 0);
      if (cancelIn < 1) {   // the new room settles in from the far wall toward you
        const y = (cancelIn * 1.35 - 0.2) * H;
        const gr = tmpX.createLinearGradient(0, y - 0.18 * H, 0, y + 0.02 * H);
        gr.addColorStop(0, 'rgba(0,0,0,1)'); gr.addColorStop(1, 'rgba(0,0,0,0)');
        tmpX.globalCompositeOperation = 'destination-in'; tmpX.fillStyle = gr; tmpX.fillRect(0, 0, W, H);
      }
      tmpX.globalCompositeOperation = 'source-over';
      bgX.globalAlpha = k; bgX.drawImage(tmp, 0, 0); bgX.globalAlpha = 1;
      if (src.shadowAlpha) {
        bgX.globalAlpha = src.shadowAlpha * cancelIn * k; bgX.setTransform(M);
        bgX.drawImage(src.shadowC, 0, 0, sw, sh);
        bgX.setTransform(1, 0, 0, 1, 0, 0); bgX.globalAlpha = 1;
      }
    }
  }

  // 3. kept foreground (task, hands and anything you chose to keep)
  fgX.setTransform(1, 0, 0, 1, 0, 0); fgX.globalCompositeOperation = 'copy';
  fgX.setTransform(M); fgX.drawImage(src.keepC, 0, 0, sw, sh); fgX.setTransform(1, 0, 0, 1, 0, 0);
  fgX.globalCompositeOperation = 'source-in'; fgX.drawImage(raw, 0, 0);
  if (S.mode === 'space' && src.kind !== 'demo') {
    const sp = SPACES[S.space];
    fgX.globalCompositeOperation = 'source-atop';
    fgX.globalAlpha = sp.tintA * cancelIn; fgX.fillStyle = sp.tint; fgX.fillRect(0, 0, W, H);
    if (sp.dark) { fgX.globalAlpha = sp.dark * cancelIn; fgX.fillStyle = '#000'; fgX.fillRect(0, 0, W, H); }
    fgX.globalAlpha = 1;
  }
  fgX.globalCompositeOperation = 'source-over';

  procX.globalCompositeOperation = 'source-over'; procX.globalAlpha = 1;
  procX.drawImage(bg, 0, 0);
  procX.drawImage(fg, 0, 0);
  // relight the whole view for the new room; the laptop screen keeps its own glow
  if (S.mode === 'space' && src.kind === 'demo' && cancelIn > 0) {
    const gr = SPACES[S.space].grade, k = cancelIn * clamp(S.strength / 0.9);
    procX.globalCompositeOperation = 'multiply'; procX.globalAlpha = gr.mulA * k; procX.fillStyle = gr.mul; procX.fillRect(0, 0, W, H);
    const [gx, gy, gr2, gc] = gr.glow, rg = procX.createRadialGradient(gx * W, gy * H, 0, gx * W, gy * H, gr2 * W);
    rg.addColorStop(0, gc); rg.addColorStop(1, 'rgba(0,0,0,0)');
    procX.globalCompositeOperation = 'screen'; procX.globalAlpha = k; procX.fillStyle = rg; procX.fillRect(0, 0, W, H);
    procX.globalCompositeOperation = 'source-over'; procX.globalAlpha = 1;
    const q = src.screenQuad();
    if (q) {
      procX.save(); procX.beginPath();
      q.forEach(([px, py], i) => { const p = M.transformPoint(new DOMPoint(px, py)); i ? procX.lineTo(p.x, p.y) : procX.moveTo(p.x, p.y); });
      procX.closePath(); procX.clip();
      procX.globalAlpha = gr.screen * k; procX.drawImage(raw, 0, 0);
      procX.restore(); procX.globalAlpha = 1;
    }
  }
  if (S.flash && src.masks) {
    const age = (now - S.flash.t0) / 1000;
    if (age < 1.2) {
      tmpX.setTransform(1, 0, 0, 1, 0, 0); tmpX.globalCompositeOperation = 'copy';
      tmpX.setTransform(M); tmpX.drawImage(src.masks[S.flash.id], 0, 0, sw, sh); tmpX.setTransform(1, 0, 0, 1, 0, 0);
      tmpX.globalCompositeOperation = 'source-in'; tmpX.fillStyle = '#59d0bf'; tmpX.fillRect(0, 0, W, H);
      tmpX.globalCompositeOperation = 'source-over';
      procX.globalAlpha = 0.45 * (1 - age / 1.2); procX.drawImage(tmp, 0, 0); procX.globalAlpha = 1;
    } else S.flash = null;
  }

  // 4. what reaches the eye: no lenses or frames to look at, only the processed view
  //    fading into raw reality at the far edges, plus the frames passing by while you put them on
  o.setTransform(1, 0, 0, 1, 0, 0); o.globalAlpha = 1; o.globalCompositeOperation = 'source-over';
  o.drawImage(raw, 0, 0);
  if (frameIn > 0 && !S.peek) {
    o.globalAlpha = 0.3 * frameIn; o.setTransform(M); src.drawPeriph(o); o.setTransform(1, 0, 0, 1, 0, 0); o.globalAlpha = 1;
    tmpX.setTransform(1, 0, 0, 1, 0, 0); tmpX.globalCompositeOperation = 'copy'; tmpX.drawImage(proc, 0, 0);
    tmpX.globalCompositeOperation = 'destination-in'; tmpX.drawImage(G.coverage, 0, 0);
    tmpX.globalCompositeOperation = 'source-over';
    o.globalAlpha = frameIn; o.drawImage(tmp, 0, 0);
    o.globalAlpha = frameIn; o.drawImage(G.residual, 0, 0); o.globalAlpha = 1;
  }
  const putP = clamp(S.wear / 0.42);
  if (putP > 0 && putP < 1) {
    o.fillStyle = `rgba(0,0,0,${0.1 * Math.sin(Math.PI * putP)})`; o.fillRect(0, 0, W, H);
    drawPutOn(o, G, putP);
  }
  if (hudIn > 0 && S.hud && !S.peek) {
    drawTaskBrackets(o, G, src.taskQuad(M), src.kind === 'demo' ? 'Task · Laptop' : 'Work area', easeInOut(clamp((hudIn - 0.2) / 0.5)));
    const el = S.wornAt ? Math.floor((now - S.wornAt) / 1000) : 0;
    let toast = null;
    if (S.toast) {
      const age = (now - S.toast.t0) / 1000;
      if (age > 3.4) S.toast = null;
      else toast = { ...S.toast, a: Math.min(1, age / 0.3, (3.4 - age) / 0.5) };
    }
    drawHUD(o, G, {
      a: hudIn,
      cleared: (1 - src.keepArea) * 100 * cancelIn * (S.mode === 'blur' ? S.strength : clamp(S.strength / 0.9)),
      blocked: src.blockedText(),
      held: S.held,
      session: `${String(Math.floor(el / 60)).padStart(2, '0')}:${String(el % 60).padStart(2, '0')}`,
      timeText: new Date().toLocaleTimeString('en-US', { hour: 'numeric', minute: '2-digit' }),
      place: S.mode === 'blur' ? `Blur · ${Math.round(S.strength * 100)}%` : SPACES[S.space].name,
      toast,
    });
  }
  if (S.drag) {
    const d = S.drag;
    o.setLineDash([8, 6]); o.strokeStyle = '#ffb547'; o.lineWidth = 2;
    o.strokeRect(Math.min(d.x0, d.x1), Math.min(d.y0, d.y1), Math.abs(d.x1 - d.x0), Math.abs(d.y1 - d.y0)); o.setLineDash([]);
  }
  // film grain ties the photo, plates and frames together
  if (grainPat) {
    o.save(); o.globalCompositeOperation = 'overlay'; o.globalAlpha = 0.06;
    o.translate(Math.random() * 192, Math.random() * 192); o.fillStyle = grainPat; o.fillRect(-192, -192, W + 192, H + 192);
    o.restore();
  }
}

/* ---------------- UI ---------------- */
let noticeTimer = 0;
function notice(text) {
  const n = $('#notice'); n.textContent = text; n.classList.add('show');
  clearTimeout(noticeTimer); noticeTimer = setTimeout(() => n.classList.remove('show'), 1600);
}
function setStatus(text) { $('#status').textContent = text; }

function setWear(on) {
  S.wearTarget = on ? 1 : 0;
  $('#wearBtn').textContent = on ? 'Take off' : 'Put on';
  $('#wearBtn').setAttribute('aria-pressed', String(on));
}
$('#wearBtn').addEventListener('click', () => setWear(S.wearTarget < 1));

document.querySelectorAll('#modeSeg button').forEach((b) => b.addEventListener('click', async () => {
  S.mode = b.dataset.mode;
  document.querySelectorAll('#modeSeg button').forEach((x) => x.setAttribute('aria-pressed', String(x === b)));
  $('#spaceRow').hidden = S.mode !== 'space';
  if (S.mode === 'space') plateImg = await plate(S.space);
}));
document.querySelectorAll('#spaceSeg button').forEach((b) => b.addEventListener('click', async () => {
  S.space = b.dataset.space;
  document.querySelectorAll('#spaceSeg button').forEach((x) => x.setAttribute('aria-pressed', String(x === b)));
  plateImg = await plate(S.space);
}));
$('#strength').addEventListener('input', (e) => { S.strength = e.target.value / 100; $('#strengthOut').textContent = e.target.value + '%'; });
$('#hudChk').addEventListener('change', (e) => { S.hud = e.target.checked; });
const peekOn = (e) => { e.preventDefault(); S.peek = true; $('#peekBtn').setAttribute('aria-pressed', 'true'); };
const peekOff = () => { S.peek = false; $('#peekBtn').setAttribute('aria-pressed', 'false'); };
$('#peekBtn').addEventListener('pointerdown', peekOn);
['pointerup', 'pointerleave', 'pointercancel'].forEach((ev) => $('#peekBtn').addEventListener(ev, peekOff));
$('#peekBtn').addEventListener('keydown', (e) => { if (e.key === ' ' || e.key === 'Enter') peekOn(e); });
$('#peekBtn').addEventListener('keyup', peekOff);
$('#fsBtn').addEventListener('click', async () => {
  const st = $('#stage');
  try {
    if (document.fullscreenElement) await document.exitFullscreen();
    else { await st.requestFullscreen(); try { await screen.orientation.lock('landscape'); } catch (e) { /* not supported */ } }
  } catch (e) { notice('Full screen is not available here'); }
});

// taps and drags on the view
function toCanvas(e) { const r = canvas.getBoundingClientRect(); return { x: (e.clientX - r.left) * W / r.width, y: (e.clientY - r.top) * H / r.height }; }
canvas.addEventListener('pointerdown', (e) => { const p = toCanvas(e); S.down = { x0: p.x, y0: p.y, x1: p.x, y1: p.y }; canvas.setPointerCapture(e.pointerId); });
canvas.addEventListener('pointermove', (e) => {
  if (!S.down) return; const p = toCanvas(e); S.down.x1 = p.x; S.down.y1 = p.y;
  if (S.src && S.src.kind !== 'demo' && Math.hypot(p.x - S.down.x0, p.y - S.down.y0) > 12) S.drag = S.down;
});
canvas.addEventListener('pointerup', (e) => {
  const d = S.down; S.down = null; S.drag = null; if (!d || !S.src) return;
  const inv = S.src.matrix(performance.now() / 1000).inverse();
  const a = inv.transformPoint(new DOMPoint(d.x0, d.y0)), b = inv.transformPoint(new DOMPoint(d.x1, d.y1));
  if (Math.hypot(d.x1 - d.x0, d.y1 - d.y0) < 12) S.src.tap(a.x, a.y, performance.now());
  else if (S.src.setZone) S.src.setZone({ x: Math.min(a.x, b.x), y: Math.min(a.y, b.y), w: Math.abs(b.x - a.x), h: Math.abs(b.y - a.y) });
});
canvas.addEventListener('pointercancel', () => { S.down = null; S.drag = null; });

function useSource(src, label) {
  if (S.src && S.src !== S.demo && S.src.dispose) S.src.dispose();
  S.src = src; S.held = 0; S.toast = null;
  document.querySelectorAll('#srcRow [data-src]').forEach((b) => b.setAttribute('aria-pressed', String(b.dataset.src === label)));
  $('#tapHint').textContent = src.kind === 'demo'
    ? 'Tap an object in the view to keep or remove it. Try keeping the phone or a monitor.'
    : 'Drag on the view to set the work area. Without one, the area around your hands is kept automatically.';
  setWear(false); S.wear = 0;
  setTimeout(() => setWear(true), 450);
}
$('#srcDemo').addEventListener('click', () => { if (S.demo) { useSource(S.demo, 'demo'); setStatus('Demo: real first-person photo with precomputed object masks'); } });
$('#file').addEventListener('change', (e) => {
  const f = e.target.files && e.target.files[0]; if (!f) return; e.target.value = '';
  const url = URL.createObjectURL(f);
  loadLandmarker();
  if (f.type.startsWith('image/')) {
    const img = new Image();
    img.onload = () => { const s = new MediaSource(img, 'image', img.naturalWidth, img.naturalHeight); s.url = url; useSource(s, 'file'); };
    img.onerror = () => notice('This photo format cannot be opened. Try JPG or PNG');
    img.src = url;
  } else {
    const v = document.createElement('video');
    v.muted = true; v.loop = true; v.playsInline = true; v.setAttribute('playsinline', ''); v.className = 'vh';
    document.body.appendChild(v);
    v.onloadedmetadata = () => { const s = new MediaSource(v, 'video', v.videoWidth, v.videoHeight); s.url = url; useSource(s, 'file'); v.play().catch(() => notice('Tap the view once to start playback')); };
    v.onerror = () => notice('This video format cannot be opened. Try MP4 (H.264)');
    v.src = url;
  }
});
$('#camBtn').addEventListener('click', async () => {
  try {
    if (!navigator.mediaDevices || !navigator.mediaDevices.getUserMedia) throw new Error('no camera api');
    const stream = await navigator.mediaDevices.getUserMedia({ video: { facingMode: { ideal: 'environment' }, width: { ideal: 1280 } }, audio: false });
    const v = document.createElement('video');
    v.muted = true; v.playsInline = true; v.setAttribute('playsinline', ''); v.className = 'vh'; v.srcObject = stream;
    document.body.appendChild(v);
    await v.play();
    loadLandmarker();
    useSource(new MediaSource(v, 'camera', v.videoWidth || 1280, v.videoHeight || 720), 'camera');
  } catch (err) {
    notice('Camera unavailable here. It works on a local server or GitHub Pages');
    setStatus('Camera blocked in this page environment');
  }
});

/* ---------------- boot ---------------- */
(async () => {
  resize();
  try { await Promise.race([Promise.all(['300', '400', '500', '600'].map((w) => document.fonts.load(`${w} 20px "IBM Plex Sans KR"`))), new Promise((r) => setTimeout(r, 2500))]); } catch (e) { /* fallback fonts */ }
  try {
    S.demo = await loadDemo();
    plate('library'); plate('window'); plate('night');
    useSource(S.demo, 'demo');
    setStatus('Demo: real first-person photo with precomputed object masks');
    requestAnimationFrame(render);
  } catch (e) {
    console.error(e);
    setStatus('Could not load the demo images. Please reload');
  }
})();
