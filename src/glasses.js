// Glasses frame, lens openings and static lens effects, all drawn procedurally for any canvas size.
import { mk, FILTER_OK } from './util.js';

// Lens outline in local coords: u in [-1, 1] (+1 = nose side), v in [0, 1] (top -> bottom).
const SHAPE = [
  ['M', -0.9, 0.0],
  ['C', -0.4, -0.035, 0.4, -0.03, 0.88, 0.01],
  ['Q', 1.0, 0.03, 1.0, 0.17],
  ['C', 1.01, 0.32, 1.0, 0.46, 0.95, 0.56],
  ['C', 0.9, 0.76, 0.8, 0.92, 0.6, 0.96],
  ['C', 0.28, 1.025, -0.3, 1.025, -0.64, 0.97],
  ['C', -0.9, 0.93, -1.0, 0.74, -1.0, 0.55],
  ['C', -1.0, 0.36, -0.99, 0.2, -0.97, 0.11],
  ['Q', -0.96, 0.0, -0.9, 0.0],
];

function lensPath(p, cx, top, bottom, hw, side, grow = 0, growTop = 0, growBottom = 0) {
  const X = (u) => cx + side * u * (hw + grow);
  const Y = (v) => top - growTop + v * (bottom - top + growTop + growBottom);
  for (const s of SHAPE) {
    if (s[0] === 'M') p.moveTo(X(s[1]), Y(s[2]));
    else if (s[0] === 'Q') p.quadraticCurveTo(X(s[1]), Y(s[2]), X(s[3]), Y(s[4]));
    else p.bezierCurveTo(X(s[1]), Y(s[2]), X(s[3]), Y(s[4]), X(s[5]), Y(s[6]));
  }
  p.closePath();
  return p;
}

export function makeGlasses(W, H) {
  const g = {
    W, H,
    cxL: 0.224 * W, cxR: 0.776 * W, hw: 0.176 * W,
    top: 0.215 * H, bottom: 0.785 * H,
    rimSide: 0.017 * W, rimTop: 0.042 * H, rimBottom: 0.03 * H,
  };
  g.left = lensPath(new Path2D(), g.cxL, g.top, g.bottom, g.hw, 1);
  g.right = lensPath(new Path2D(), g.cxR, g.top, g.bottom, g.hw, -1);
  g.lenses = new Path2D(); g.lenses.addPath(g.left); g.lenses.addPath(g.right);
  // lens boxes for HUD layout
  g.boxL = { x0: g.cxL - g.hw, x1: g.cxL + g.hw, y0: g.top, y1: g.bottom };
  g.boxR = { x0: g.cxR - g.hw, x1: g.cxR + g.hw, y0: g.top, y1: g.bottom };
  g.gapMask = renderGapMask(g);
  g.frame = renderFrame(g);
  g.overlay = renderLensOverlay(g);
  return g;
}

function renderFrame(g) {
  const { W, H } = g;
  const c = mk(W, H), x = c.getContext('2d');
  const outer = new Path2D();
  lensPath(outer, g.cxL, g.top, g.bottom, g.hw, 1, g.rimSide, g.rimTop, g.rimBottom);
  lensPath(outer, g.cxR, g.top, g.bottom, g.hw, -1, g.rimSide, g.rimTop, g.rimBottom);
  // bridge: thick arched bar between the lenses
  const bt = g.top - g.rimTop, nx = 0.5 * W;
  const br = new Path2D();
  br.moveTo(g.cxL + g.hw * 0.78, bt + 0.004 * H);
  br.bezierCurveTo(nx - 0.06 * W, bt + 0.05 * H, nx + 0.06 * W, bt + 0.05 * H, g.cxR - g.hw * 0.78, bt + 0.004 * H);
  br.lineTo(g.cxR - g.hw * 1.0 - g.rimSide * 0.9, g.top + 0.2 * H);
  br.bezierCurveTo(g.cxR - g.hw * 1.02 - 0.02 * W, g.top + 0.12 * H, nx + 0.03 * W, g.top + 0.115 * H, nx, g.top + 0.115 * H);
  br.bezierCurveTo(nx - 0.03 * W, g.top + 0.115 * H, g.cxL + g.hw * 1.02 + 0.02 * W, g.top + 0.12 * H, g.cxL + g.hw * 1.0 + g.rimSide * 0.9, g.top + 0.2 * H);
  br.closePath();
  // temples running off-screen
  const tm = new Path2D();
  const tl = g.cxL - g.hw - g.rimSide * 0.6, tr = g.cxR + g.hw + g.rimSide * 0.6;
  tm.moveTo(tl, bt + 0.006 * H); tm.lineTo(-2, bt - 0.012 * H); tm.lineTo(-2, bt + 0.085 * H); tm.lineTo(tl, bt + 0.07 * H); tm.closePath();
  tm.moveTo(tr, bt + 0.006 * H); tm.lineTo(W + 2, bt - 0.012 * H); tm.lineTo(W + 2, bt + 0.085 * H); tm.lineTo(tr, bt + 0.07 * H); tm.closePath();

  const body = new Path2D();
  body.addPath(outer); body.addPath(br); body.addPath(tm);

  // base fill (acetate), lens openings punched out
  x.fillStyle = '#0b0b0d';
  x.fill(body, 'nonzero');
  // highlight from overhead light
  x.save(); x.clip(body);
  let gr = x.createLinearGradient(0, bt - 0.02 * H, 0, g.top + 0.03 * H);
  gr.addColorStop(0, 'rgba(255,255,255,0.20)'); gr.addColorStop(0.35, 'rgba(255,255,255,0.06)'); gr.addColorStop(1, 'rgba(255,255,255,0)');
  x.fillStyle = gr; x.fillRect(0, 0, W, H);
  gr = x.createLinearGradient(0, g.bottom - 0.01 * H, 0, g.bottom + g.rimBottom);
  gr.addColorStop(0, 'rgba(255,255,255,0)'); gr.addColorStop(1, 'rgba(255,255,255,0.05)');
  x.fillStyle = gr; x.fillRect(0, 0, W, H);
  // temples darker and slightly glossy
  x.fillStyle = 'rgba(0,0,0,0.25)'; x.fill(tm);
  x.restore();
  // specular streaks along the top rims
  x.save();
  x.strokeStyle = 'rgba(255,255,255,0.22)'; x.lineWidth = Math.max(1, 0.0016 * W); x.lineCap = 'round';
  for (const [cx, side] of [[g.cxL, 1], [g.cxR, -1]]) {
    x.beginPath();
    x.moveTo(cx - side * g.hw * 0.7, bt + 0.006 * H);
    x.bezierCurveTo(cx - side * g.hw * 0.2, bt + 0.0, cx + side * g.hw * 0.3, bt + 0.0, cx + side * g.hw * 0.75, bt + 0.007 * H);
    x.stroke();
  }
  x.restore();
  // punch the lens openings
  x.save(); x.globalCompositeOperation = 'destination-out'; x.fill(g.lenses); x.restore();
  // inner bevel catching light
  x.save(); x.clip(body);
  x.strokeStyle = 'rgba(255,255,255,0.08)'; x.lineWidth = Math.max(1, 0.002 * W); x.stroke(g.lenses);
  x.restore();

  if (!FILTER_OK) return c;
  const s = mk(W, H), sx = s.getContext('2d');
  sx.filter = `blur(${(0.0005 * W).toFixed(2)}px)`; sx.drawImage(c, 0, 0);
  return s;
}

/** Soft region between the lenses (binocular overlap below the bridge) that also shows the processed view. */
function renderGapMask(g) {
  const { W, H } = g;
  const c = mk(W, H), x = c.getContext('2d');
  const xl = g.cxL + g.hw * 0.9, xr = g.cxR - g.hw * 0.9, ym = g.top + 0.56 * (g.bottom - g.top);
  x.fillStyle = '#fff';
  x.beginPath(); x.moveTo(xl, g.top); x.lineTo(xr, g.top); x.lineTo(xr, ym);
  x.quadraticCurveTo(0.5 * W, g.bottom + 0.02 * H, xl, ym); x.closePath();
  if (FILTER_OK) { const s = mk(W, H), sx = s.getContext('2d'); sx.filter = `blur(${(0.03 * W).toFixed(1)}px)`; x.fill(); sx.drawImage(c, 0, 0); x.clearRect(0, 0, W, H); x.fill(g.lenses); x.drawImage(s, 0, 0); return c; }
  x.fill(); x.fill(g.lenses);
  return c;
}

function renderLensOverlay(g) {
  const { W, H } = g;
  const c = mk(W, H), x = c.getContext('2d');
  x.save(); x.clip(g.lenses);
  // inner rim shadow
  if (FILTER_OK) x.filter = `blur(${(0.012 * W).toFixed(1)}px)`;
  x.strokeStyle = 'rgba(0,0,0,0.42)'; x.lineWidth = 0.03 * W; x.stroke(g.lenses);
  x.filter = 'none';
  // diagonal coating reflection
  for (const box of [g.boxL, g.boxR]) {
    const gr = x.createLinearGradient(box.x0, box.y0, box.x0 + (box.x1 - box.x0) * 0.55, box.y1);
    gr.addColorStop(0, 'rgba(255,255,255,0.045)'); gr.addColorStop(0.4, 'rgba(255,255,255,0.012)'); gr.addColorStop(0.42, 'rgba(255,255,255,0)'); gr.addColorStop(1, 'rgba(255,255,255,0)');
    x.fillStyle = gr; x.fillRect(box.x0, box.y0, box.x1 - box.x0, box.y1 - box.y0);
    // faint reflection of a ceiling light
    const rx = box.x0 + (box.x1 - box.x0) * 0.72, ry = box.y0 + (box.y1 - box.y0) * 0.16;
    const rg = x.createRadialGradient(rx, ry, 0, rx, ry, 0.06 * W);
    rg.addColorStop(0, 'rgba(255,255,255,0.05)'); rg.addColorStop(1, 'rgba(255,255,255,0)');
    x.fillStyle = rg; x.fillRect(rx - 0.06 * W, ry - 0.06 * W, 0.12 * W, 0.12 * W);
  }
  // very slight cool AR-coating tint toward the edges
  for (const box of [g.boxL, g.boxR]) {
    const cx = (box.x0 + box.x1) / 2, cy = (box.y0 + box.y1) / 2;
    const rg = x.createRadialGradient(cx, cy, (box.y1 - box.y0) * 0.35, cx, cy, (box.x1 - box.x0) * 0.62);
    rg.addColorStop(0, 'rgba(120,160,255,0)'); rg.addColorStop(1, 'rgba(120,160,255,0.05)');
    x.fillStyle = rg; x.fillRect(box.x0, box.y0, box.x1 - box.x0, box.y1 - box.y0);
  }
  x.restore();
  return c;
}
