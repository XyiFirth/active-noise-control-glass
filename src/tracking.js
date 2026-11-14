// Head-motion estimation (keyframe SAD + equiangular sub-pixel) and hand geometry helpers.
import { mk } from './util.js';

export function hull(pts) {
  const p = pts.slice().sort((a, b) => a.x - b.x || a.y - b.y);
  const cr = (o, a, b) => (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
  const lo = [], up = [];
  for (const q of p) { while (lo.length >= 2 && cr(lo[lo.length - 2], lo[lo.length - 1], q) <= 0) lo.pop(); lo.push(q); }
  for (let i = p.length - 1; i >= 0; i--) { const q = p[i]; while (up.length >= 2 && cr(up[up.length - 2], up[up.length - 1], q) <= 0) up.pop(); up.push(q); }
  up.pop(); lo.pop();
  return lo.concat(up);
}

/** Landmarks (normalized) -> geometry in source pixels: hull, scale, bbox, forearm segment. */
export function handGeom(lm, W, H) {
  const p = lm.map((q) => ({ x: q.x * W, y: q.y * H }));
  const scale = Math.max(12, Math.hypot(p[0].x - p[9].x, p[0].y - p[9].y));
  let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
  for (const q of p) { x0 = Math.min(x0, q.x); y0 = Math.min(y0, q.y); x1 = Math.max(x1, q.x); y1 = Math.max(y1, q.y); }
  const ux = (p[0].x - p[9].x) / scale, uy = (p[0].y - p[9].y) / scale, pad = scale * 0.6;
  return {
    p, hull: hull(p), scale,
    box: { x: x0 - pad, y: y0 - pad, w: x1 - x0 + pad * 2, h: y1 - y0 + pad * 2 },
    arm: [p[0].x, p[0].y, p[0].x + ux * scale * 5, p[0].y + uy * scale * 5],
  };
}

export class MotionTracker {
  constructor(gw = 160) { this.GW = gw; this.c = null; }

  resize(W, H) {
    this.W = W; this.H = H;
    this.GH = Math.max(8, Math.round(this.GW * H / W));
    this.c = mk(this.GW, this.GH);
    this.x = this.c.getContext('2d', { willReadFrequently: true });
    this.cur = new Float32Array(this.GW * this.GH);
    this.prev = null; this.ref = null; this.refT = { x: 0, y: 0 }; this.age = 0;
    this.T = { x: 0, y: 0 };
    this.excl = new Uint8Array(this.GW * this.GH);
    this.noise = 0;
  }

  /** rects: [{x,y,w,h}] in source px to exclude (the kept region). Returns {dx, dy} in source px. */
  update(src, rects) {
    const { GW, GH } = this;
    this.x.drawImage(src, 0, 0, GW, GH);
    const d = this.x.getImageData(0, 0, GW, GH).data, cur = this.cur;
    for (let i = 0, j = 0; i < cur.length; i++, j += 4) cur[i] = d[j] * 0.299 + d[j + 1] * 0.587 + d[j + 2] * 0.114;
    const ex = this.excl; ex.fill(0);
    const sx = GW / this.W, sy = GH / this.H;
    for (const r of rects) {
      const x0 = Math.max(0, Math.floor(r.x * sx) - 1), x1 = Math.min(GW, Math.ceil((r.x + r.w) * sx) + 1);
      const y0 = Math.max(0, Math.floor(r.y * sy) - 1), y1 = Math.min(GH, Math.ceil((r.y + r.h) * sy) + 1);
      for (let y = y0; y < y1; y++) if (x1 > x0) ex.fill(1, y * GW + x0, y * GW + x1);
    }
    let inc = { x: 0, y: 0 };
    if (!this.ref) { this.ref = new Float32Array(cur); this.refT = { ...this.T }; this.age = 0; }
    else {
      const m = this.estimate(this.ref, cur);
      let T;
      if (m.edge) { T = { ...this.T }; this.ref.set(cur); this.refT = { ...T }; this.age = 0; }
      else {
        T = { x: this.refT.x + m.dx, y: this.refT.y + m.dy }; this.age++;
        if (Math.abs(m.dx) > 4 || Math.abs(m.dy) > 4 || this.age > 120) { this.ref.set(cur); this.refT = { ...T }; this.age = 0; }
      }
      inc = { x: T.x - this.T.x, y: T.y - this.T.y }; this.T = T;
      if (this.prev) {
        const v = Math.min(100, this.moving(this.prev, cur, Math.round(inc.x), Math.round(inc.y)) * 1400);
        this.noise += (v - this.noise) * 0.2;
      }
    }
    if (!this.prev) this.prev = new Float32Array(cur.length);
    this.prev.set(cur);
    return { dx: inc.x * this.W / GW, dy: inc.y * this.H / GH };
  }

  estimate(A, B) {
    const { GW, GH } = this, ex = this.excl;
    const R = 8, st = 2, n1 = 2 * R + 1, cost = new Float32Array(n1 * n1);
    let best = Infinity, bx = 0, by = 0;
    for (let dy = -R; dy <= R; dy++) for (let dx = -R; dx <= R; dx++) {
      let s = 0, n = 0;
      for (let y = R; y < GH - R; y += st) {
        const row = y * GW, prow = (y - dy) * GW - dx;
        for (let x = R; x < GW - R; x += st) { if (ex[row + x]) continue; s += Math.abs(B[row + x] - A[prow + x]); n++; }
      }
      const c = n > 60 ? s / n : 1e9; cost[(dy + R) * n1 + dx + R] = c;
      if (c < best) { best = c; bx = dx; by = dy; }
    }
    const at = (dx, dy) => cost[(dy + R) * n1 + dx + R];
    const sub = (a, b, c) => { const den = 2 * (Math.max(a, c) - b); return den > 1e-6 ? Math.max(-0.5, Math.min(0.5, (a - c) / den)) : 0; };
    if (Math.abs(bx) === R || Math.abs(by) === R || best > 1e8) return { dx: 0, dy: 0, edge: true };
    return { dx: bx + sub(at(bx - 1, by), best, at(bx + 1, by)), dy: by + sub(at(bx, by - 1), best, at(bx, by + 1)), edge: false };
  }

  moving(P, C, ix, iy) {
    const { GW, GH } = this, ex = this.excl;
    ix = Math.max(-8, Math.min(8, ix)); iy = Math.max(-8, Math.min(8, iy));
    const M = Math.max(Math.abs(ix), Math.abs(iy)) + 2;
    let mv = 0, n = 0;
    for (let y = M; y < GH - M; y++) {
      const row = y * GW;
      for (let x = M; x < GW - M; x++) {
        if (ex[row + x]) continue; n++;
        const c = C[row + x]; let b = 1e9;
        for (let ny = -1; ny <= 1; ny++) { const pr = (y - iy + ny) * GW + x - ix; for (let nx = -1; nx <= 1; nx++) { const v = Math.abs(c - P[pr + nx]); if (v < b) b = v; } }
        if (b > 22) mv++;
      }
    }
    return n > 60 ? mv / n : 0;
  }
}
