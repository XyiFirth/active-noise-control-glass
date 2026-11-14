// Head-locked HUD drawn inside the lenses, styled as thin white AR type with soft glow.
import { clamp, rrect, easeOut } from './util.js';

const FF = '"IBM Plex Sans KR","Apple SD Gothic Neo","Noto Sans KR",system-ui,sans-serif';
const font = (w, px) => `${w} ${Math.round(px)}px ${FF}`;

function glowText(x, txt, px, py, glow, align = 'left') {
  x.textAlign = align;
  x.shadowColor = 'rgba(255,255,255,0.45)';
  x.shadowBlur = glow;
  x.fillText(txt, px, py);
  x.shadowBlur = 0;
}

function hexPath(x, cx, cy, r) {
  x.beginPath();
  for (let i = 0; i < 6; i++) {
    const a = Math.PI / 6 + i * Math.PI / 3;
    i ? x.lineTo(cx + r * Math.cos(a), cy + r * Math.sin(a)) : x.moveTo(cx + r * Math.cos(a), cy + r * Math.sin(a));
  }
  x.closePath();
}

const ICONS = {
  mic(x, cx, cy, s) {
    rrect(x, cx - s * 0.18, cy - s * 0.45, s * 0.36, s * 0.6, s * 0.18); x.stroke();
    x.beginPath(); x.arc(cx, cy - 0.02 * s, s * 0.32, 0.15 * Math.PI, 0.85 * Math.PI); x.stroke();
    x.beginPath(); x.moveTo(cx, cy + s * 0.3); x.lineTo(cx, cy + s * 0.45); x.stroke();
  },
  bell(x, cx, cy, s) {
    x.beginPath();
    x.moveTo(cx - s * 0.36, cy + s * 0.25);
    x.quadraticCurveTo(cx - s * 0.3, cy + s * 0.1, cx - s * 0.28, cy - s * 0.1);
    x.quadraticCurveTo(cx - s * 0.26, cy - s * 0.42, cx, cy - s * 0.42);
    x.quadraticCurveTo(cx + s * 0.26, cy - s * 0.42, cx + s * 0.28, cy - s * 0.1);
    x.quadraticCurveTo(cx + s * 0.3, cy + s * 0.1, cx + s * 0.36, cy + s * 0.25);
    x.closePath(); x.stroke();
    x.beginPath(); x.arc(cx, cy + s * 0.33, s * 0.08, 0, Math.PI * 2); x.stroke();
  },
  timer(x, cx, cy, s) {
    x.beginPath(); x.arc(cx, cy + s * 0.05, s * 0.36, 0, Math.PI * 2); x.stroke();
    x.beginPath(); x.moveTo(cx, cy + s * 0.05); x.lineTo(cx + s * 0.16, cy - s * 0.12); x.stroke();
    x.beginPath(); x.moveTo(cx - s * 0.1, cy - s * 0.45); x.lineTo(cx + s * 0.1, cy - s * 0.45); x.stroke();
  },
  gear(x, cx, cy, s) {
    x.beginPath(); x.arc(cx, cy, s * 0.16, 0, Math.PI * 2); x.stroke();
    x.beginPath(); x.arc(cx, cy, s * 0.3, 0, Math.PI * 2); x.stroke();
    for (let i = 0; i < 8; i++) {
      const a = i * Math.PI / 4;
      x.beginPath(); x.moveTo(cx + Math.cos(a) * s * 0.3, cy + Math.sin(a) * s * 0.3); x.lineTo(cx + Math.cos(a) * s * 0.44, cy + Math.sin(a) * s * 0.44); x.stroke();
    }
  },
};

/**
 * st: { a: 0..1 reveal, cleared, blocked, held, session, timeText, place, toast: {title, sub, a} }
 */
export function drawHUD(x, g, st) {
  const { W } = g, U = W / 1000;
  const L = g.boxL, lw = L.x1 - L.x0, lh = L.y1 - L.y0;
  const R = g.boxR, rh = R.y1 - R.y0;
  const el = (delay) => easeOut(clamp((st.a - delay) / 0.35));
  x.save();
  x.clip(g.lenses);
  x.lineJoin = 'round'; x.lineCap = 'round';

  // 1. focus pill
  let a = el(0);
  if (a > 0) {
    x.globalAlpha = a;
    const h = 0.072 * lh, px = L.x0 + 0.14 * lw, py = L.y0 + 0.12 * lh - (1 - a) * 8 * U;
    x.font = font(600, h * 0.46);
    const label = 'FOCUS MODE', tw = x.measureText(label).width;
    x.fillStyle = 'rgba(226,64,70,0.9)';
    rrect(x, px, py, tw + h * 1.3, h, h * 0.12); x.fill();
    x.fillStyle = '#fff';
    x.beginPath(); x.arc(px + h * 0.42, py + h / 2, h * 0.11, 0, Math.PI * 2); x.fill();
    x.textBaseline = 'middle';
    glowText(x, label, px + h * 0.7, py + h * 0.53, 2 * U);
  }

  // 2. big translucent panel: share of the view cleared
  a = el(0.12);
  if (a > 0) {
    x.globalAlpha = a;
    const px = L.x0 + 0.2 * lw, py = L.y0 + 0.25 * lh, pw = 0.56 * lw, ph = 0.2 * lh;
    x.fillStyle = 'rgba(255,255,255,0.13)'; x.fillRect(px, py, pw, ph);
    x.strokeStyle = 'rgba(255,255,255,0.22)'; x.lineWidth = Math.max(1, U); x.strokeRect(px, py, pw, ph);
    x.fillStyle = 'rgba(255,255,255,0.78)'; x.font = font(400, ph * 0.15); x.textBaseline = 'alphabetic';
    glowText(x, 'VIEW CLEARED', px + ph * 0.18, py + ph * 0.3, 2 * U);
    x.fillStyle = '#fff'; x.font = font(300, ph * 0.52);
    glowText(x, `${Math.round(st.cleared)}%`, px + pw * 0.5, py + ph * 0.84, 5 * U, 'center');
  }

  // 3. bracketed session card
  a = el(0.24);
  if (a > 0) {
    x.globalAlpha = a;
    const px = L.x0 + 0.26 * lw, py = L.y0 + 0.56 * lh, pw = 0.42 * lw, ph = 0.27 * lh, k = pw * 0.1;
    x.strokeStyle = 'rgba(255,255,255,0.85)'; x.lineWidth = Math.max(1, 1.4 * U);
    for (const [cx, cy, dx, dy] of [[px, py, 1, 1], [px + pw, py, -1, 1], [px, py + ph, 1, -1], [px + pw, py + ph, -1, -1]]) {
      x.beginPath(); x.moveTo(cx + dx * k, cy); x.lineTo(cx, cy); x.lineTo(cx, cy + dy * k); x.stroke();
    }
    x.fillStyle = 'rgba(255,255,255,0.9)'; x.textBaseline = 'alphabetic';
    x.font = font(400, ph * 0.13); glowText(x, 'Deep work', px + pw / 2, py + ph * 0.27, 2 * U, 'center');
    x.fillStyle = '#fff'; x.font = font(300, ph * 0.3); glowText(x, st.session, px + pw / 2, py + ph * 0.62, 4 * U, 'center');
    x.fillStyle = 'rgba(255,255,255,0.8)'; x.font = font(400, ph * 0.11);
    glowText(x, `Blocked ${st.blocked} · Held ${st.held}`, px + pw / 2, py + ph * 0.86, 2 * U, 'center');
  }

  // 4. icon hexes (right lens, outer column)
  a = el(0.3);
  if (a > 0) {
    x.globalAlpha = a;
    const r = 0.024 * W, cx = 0.866 * W, cy = R.y0 + 0.15 * rh;
    const pos = [[0, 0, 'mic'], [1.62, 0.95, 'bell'], [0, 1.9, 'timer'], [1.62, 2.85, 'gear']];
    x.lineWidth = Math.max(1, 1.5 * U);
    for (const [dx, dy, ic] of pos) {
      const hx = cx + dx * r, hy = cy + dy * r;
      hexPath(x, hx, hy, r * 0.92);
      x.fillStyle = 'rgba(20,40,90,0.35)'; x.fill();
      x.strokeStyle = 'rgba(255,255,255,0.85)'; x.stroke();
      x.strokeStyle = '#fff'; x.lineWidth = Math.max(1, 1.6 * U);
      ICONS[ic](x, hx, hy, r * 0.9);
      if (ic === 'bell' && st.held > 0) {
        x.fillStyle = '#e5484d';
        x.beginPath(); x.arc(hx + r * 0.62, hy - r * 0.55, r * 0.3, 0, Math.PI * 2); x.fill();
        x.fillStyle = '#fff'; x.font = font(600, r * 0.36); x.textBaseline = 'middle';
        x.textAlign = 'center'; x.fillText(String(st.held), hx + r * 0.62, hy - r * 0.53);
      }
    }
  }

  // 5. held-notification toast
  if (st.toast && st.toast.a > 0 && st.a > 0.6) {
    x.globalAlpha = st.toast.a;
    const px = 0.792 * W, py = 0.5 * g.H + (1 - st.toast.a) * 6 * U, pw = 0.135 * W, ph = 0.09 * g.H;
    x.fillStyle = 'rgba(12,16,24,0.55)'; rrect(x, px, py, pw, ph, ph * 0.18); x.fill();
    x.strokeStyle = 'rgba(255,255,255,0.25)'; x.lineWidth = Math.max(1, U); x.stroke();
    x.fillStyle = '#ffb547'; x.beginPath(); x.arc(px + ph * 0.32, py + ph * 0.5, ph * 0.13, 0, Math.PI * 2); x.fill();
    x.textBaseline = 'alphabetic'; x.fillStyle = '#fff'; x.font = font(500, ph * 0.24);
    glowText(x, st.toast.title, px + ph * 0.6, py + ph * 0.44, 2 * U);
    x.fillStyle = 'rgba(255,255,255,0.75)'; x.font = font(400, ph * 0.2);
    glowText(x, st.toast.sub, px + ph * 0.6, py + ph * 0.76, 2 * U);
  }

  // 6. time + place
  a = el(0.36);
  if (a > 0) {
    x.globalAlpha = a;
    x.textBaseline = 'alphabetic'; x.fillStyle = '#fff';
    x.font = font(300, 0.034 * W); glowText(x, st.timeText, 0.905 * W, R.y0 + 0.78 * rh, 5 * U, 'right');
    x.font = font(400, 0.018 * W); x.fillStyle = 'rgba(255,255,255,0.92)';
    glowText(x, st.place, 0.905 * W, R.y0 + 0.86 * rh, 3 * U, 'right');
  }
  x.restore();
  x.globalAlpha = 1;
}

/** World-locked brackets around the task object (pts already in canvas coords). */
export function drawTaskBrackets(x, g, quad, label, a) {
  if (a <= 0 || !quad) return;
  const { W } = g, U = W / 1000;
  x.save(); x.clip(g.lenses);
  x.globalAlpha = a;
  x.strokeStyle = 'rgba(255,255,255,0.9)'; x.lineWidth = Math.max(1, 1.6 * U); x.lineCap = 'round';
  const [tl, tr, br, bl] = quad, k = 0.12;
  const corner = (p, q, r) => {
    x.beginPath();
    x.moveTo(p[0] + (q[0] - p[0]) * k, p[1] + (q[1] - p[1]) * k); x.lineTo(p[0], p[1]); x.lineTo(p[0] + (r[0] - p[0]) * k, p[1] + (r[1] - p[1]) * k);
    x.stroke();
  };
  corner(tl, tr, bl); corner(tr, tl, br); corner(br, bl, tr); corner(bl, br, tl);
  x.font = font(500, 0.016 * W); x.textBaseline = 'alphabetic'; x.fillStyle = '#fff';
  const tw = x.measureText(label).width, px = tl[0], py = tl[1] - 0.012 * W, h = 0.026 * W;
  x.fillStyle = 'rgba(12,16,24,0.5)'; rrect(x, px, py - h * 0.75, tw + h * 0.8, h, h * 0.2); x.fill();
  x.fillStyle = '#fff'; x.textAlign = 'left';
  x.shadowColor = 'rgba(255,255,255,0.4)'; x.shadowBlur = 2 * U;
  x.fillText(label, px + h * 0.4, py - h * 0.75 + h * 0.68);
  x.restore();
  x.globalAlpha = 1;
}
