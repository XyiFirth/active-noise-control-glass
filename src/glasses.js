// What the wearer sees of the glasses themselves: almost nothing.
// Frames sit too close to the eye to be in focus. They show up only as a dark blur while
// the glasses are lifted onto the face, and afterwards as a faint shadow at the edge of vision.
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

function lensPath(p, cx, top, bottom, hw, side) {
  const X = (u) => cx + side * u * hw;
  const Y = (v) => top + v * (bottom - top);
  for (const s of SHAPE) {
    if (s[0] === 'M') p.moveTo(X(s[1]), Y(s[2]));
    else if (s[0] === 'Q') p.quadraticCurveTo(X(s[1]), Y(s[2]), X(s[3]), Y(s[4]));
    else p.bezierCurveTo(X(s[1]), Y(s[2]), X(s[3]), Y(s[4]), X(s[5]), Y(s[6]));
  }
  p.closePath();
  return p;
}

/** Defocused frame outline (both rims + bridge), drawn once per size. */
function renderRim(W, H, blurPx) {
  const c = mk(W, H), x = c.getContext('2d');
  const hw = 0.2 * W, top = 0.28 * H, bottom = 0.74 * H;
  const path = new Path2D();
  lensPath(path, 0.27 * W, top, bottom, hw, 1);
  lensPath(path, 0.73 * W, top, bottom, hw, -1);
  if (FILTER_OK) x.filter = `blur(${blurPx.toFixed(1)}px)`;
  x.strokeStyle = 'rgba(8,8,10,1)';
  x.lineWidth = 0.035 * W; x.lineJoin = 'round';
  x.stroke(path);
  x.lineWidth = 0.05 * W; x.lineCap = 'round';
  x.beginPath(); x.moveTo(0.44 * W, top + 0.02 * H); x.quadraticCurveTo(0.5 * W, top - 0.01 * H, 0.56 * W, top + 0.02 * H); x.stroke();
  return c;
}

/** Soft mask of the field of view the glasses cover (alpha 1 in the middle, fading at the corners). */
function renderCoverage(W, H) {
  const c = mk(W, H), x = c.getContext('2d');
  const g = x.createRadialGradient(W / 2, H * 0.52, Math.min(W, H) * 0.55, W / 2, H * 0.52, Math.hypot(W, H) * 0.56);
  g.addColorStop(0, 'rgba(255,255,255,1)'); g.addColorStop(1, 'rgba(255,255,255,0)');
  x.fillStyle = g; x.fillRect(0, 0, W, H);
  return c;
}

/** Faint frame shadow left at the bottom corners once the glasses are on. */
function renderResidual(W, H) {
  const c = mk(W, H), x = c.getContext('2d');
  for (const cx of [0.0, 1.0]) {
    const g = x.createRadialGradient(cx * W, H * 1.05, 0, cx * W, H * 1.05, 0.32 * W);
    g.addColorStop(0, 'rgba(0,0,0,0.32)'); g.addColorStop(1, 'rgba(0,0,0,0)');
    x.fillStyle = g; x.fillRect(0, 0, W, H);
  }
  const g = x.createLinearGradient(0, H * 0.9, 0, H);
  g.addColorStop(0, 'rgba(0,0,0,0)'); g.addColorStop(1, 'rgba(0,0,0,0.12)');
  x.fillStyle = g; x.fillRect(0, 0, W, H);
  return c;
}

export function makeGlasses(W, H) {
  return {
    W, H,
    rimNear: renderRim(W, H, 0.03 * W),
    rimFar: renderRim(W, H, 0.012 * W),
    coverage: renderCoverage(W, H),
    residual: renderResidual(W, H),
  };
}

/**
 * Draw the put-on moment. p in [0, 1]: 0 = glasses held below the eyes, 1 = seated on the face.
 * The outline rises, grows past the edges of vision and dissolves into a defocused blur.
 */
export function drawPutOn(x, g, p) {
  if (p <= 0 || p >= 1) return;
  const { W, H } = g;
  const e = p * p * (3 - 2 * p);
  const s = 0.75 + e * 2.1;
  const cy = H * (0.95 - 0.47 * e);
  const a = Math.sin(Math.PI * Math.min(1, p * 1.15)) * 0.75;
  x.save();
  x.translate(W / 2, cy); x.scale(s, s); x.translate(-W / 2, -H / 2);
  x.globalAlpha = a * (1 - e); x.drawImage(g.rimFar, 0, 0);
  x.globalAlpha = a * e; x.drawImage(g.rimNear, 0, 0);
  x.restore();
  x.globalAlpha = 1;
}
