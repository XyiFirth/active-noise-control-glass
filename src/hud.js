// Head-locked HUD floating in the periphery: thin white type on dark glass so it stays legible
// over bright windows and blurred backgrounds, kept clear of the task in the middle of the view.
import { clamp, rrect, easeOut } from './util.js';

const FF = '"IBM Plex Sans KR","Apple SD Gothic Neo","Noto Sans KR",system-ui,sans-serif';
const font = (w, px) => `${w} ${Math.round(px)}px ${FF}`;

function text(x, txt, px, py, align = 'left', glow = 0) {
  x.textAlign = align;
  x.shadowColor = glow ? 'rgba(255,255,255,0.4)' : 'rgba(0,0,0,0.55)';
  x.shadowBlur = glow || 6;
  x.fillText(txt, px, py);
  x.shadowBlur = 0;
}

function glass(x, px, py, pw, ph, r, U) {
  x.fillStyle = 'rgba(12,16,22,0.42)'; rrect(x, px, py, pw, ph, r); x.fill();
  x.strokeStyle = 'rgba(255,255,255,0.18)'; x.lineWidth = Math.max(1, U); x.stroke();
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
  const { W, H } = g, U = W / 1000;
  const el = (delay) => easeOut(clamp((st.a - delay) / 0.35));
  const slide = (a) => (1 - a) * 10 * U;
  x.save();
  x.lineJoin = 'round'; x.lineCap = 'round'; x.textBaseline = 'alphabetic';

  // left column ---------------------------------------------------------------
  const L = 0.045 * W;
  let a = el(0);
  if (a > 0) {
    x.globalAlpha = a;
    const h = 0.042 * H, py = 0.075 * H - slide(a);
    x.font = font(600, h * 0.46);
    const label = 'FOCUS MODE', tw = x.measureText(label).width;
    x.fillStyle = 'rgba(226,64,70,0.92)'; rrect(x, L, py, tw + h * 1.3, h, h * 0.14); x.fill();
    x.fillStyle = '#fff'; x.beginPath(); x.arc(L + h * 0.42, py + h / 2, h * 0.11, 0, Math.PI * 2); x.fill();
    x.textBaseline = 'middle'; text(x, label, L + h * 0.7, py + h * 0.53); x.textBaseline = 'alphabetic';
  }
  a = el(0.12);
  if (a > 0) {
    x.globalAlpha = a;
    const pw = 0.2 * W, ph = 0.13 * H, py = 0.145 * H - slide(a);
    glass(x, L, py, pw, ph, ph * 0.12, U);
    x.fillStyle = 'rgba(255,255,255,0.75)'; x.font = font(500, ph * 0.15);
    text(x, 'VIEW CLEARED', L + ph * 0.16, py + ph * 0.28);
    x.fillStyle = '#fff'; x.font = font(300, ph * 0.52);
    text(x, `${Math.round(st.cleared)}%`, L + ph * 0.14, py + ph * 0.84, 'left', 4 * U);
  }
  a = el(0.24);
  if (a > 0) {
    x.globalAlpha = a;
    const pw = 0.2 * W, ph = 0.17 * H, px = L, py = 0.315 * H - slide(a), k = pw * 0.09;
    glass(x, px, py, pw, ph, ph * 0.08, U);
    x.strokeStyle = 'rgba(255,255,255,0.85)'; x.lineWidth = Math.max(1, 1.4 * U);
    const inset = ph * 0.1;
    for (const [cx, cy, dx, dy] of [[px + inset, py + inset, 1, 1], [px + pw - inset, py + inset, -1, 1], [px + inset, py + ph - inset, 1, -1], [px + pw - inset, py + ph - inset, -1, -1]]) {
      x.beginPath(); x.moveTo(cx + dx * k, cy); x.lineTo(cx, cy); x.lineTo(cx, cy + dy * k); x.stroke();
    }
    x.fillStyle = 'rgba(255,255,255,0.88)'; x.font = font(400, ph * 0.12);
    text(x, 'Deep work', px + pw / 2, py + ph * 0.32, 'center');
    x.fillStyle = '#fff'; x.font = font(300, ph * 0.3);
    text(x, st.session, px + pw / 2, py + ph * 0.66, 'center', 4 * U);
    x.fillStyle = 'rgba(255,255,255,0.78)'; x.font = font(400, ph * 0.1);
    text(x, `Blocked ${st.blocked} · Held ${st.held}`, px + pw / 2, py + ph * 0.85, 'center');
  }

  // right column --------------------------------------------------------------
  const R = 0.955 * W;
  a = el(0.3);
  if (a > 0) {
    x.globalAlpha = a;
    const r = 0.022 * W, cx = R - 2.62 * r, cy = 0.1 * H - slide(a);
    const pos = [[0, 0, 'mic'], [1.62, 0.95, 'bell'], [0, 1.9, 'timer'], [1.62, 2.85, 'gear']];
    for (const [dx, dy, ic] of pos) {
      const hx = cx + dx * r, hy = cy + dy * r;
      hexPath(x, hx, hy, r * 0.92);
      x.fillStyle = 'rgba(12,16,22,0.45)'; x.fill();
      x.strokeStyle = 'rgba(255,255,255,0.8)'; x.lineWidth = Math.max(1, 1.4 * U); x.stroke();
      x.strokeStyle = '#fff'; x.lineWidth = Math.max(1, 1.5 * U);
      ICONS[ic](x, hx, hy, r * 0.9);
      if (ic === 'bell' && st.held > 0) {
        x.fillStyle = '#e5484d'; x.beginPath(); x.arc(hx + r * 0.62, hy - r * 0.55, r * 0.3, 0, Math.PI * 2); x.fill();
        x.fillStyle = '#fff'; x.font = font(600, r * 0.36); x.textBaseline = 'middle'; x.textAlign = 'center';
        x.fillText(String(st.held), hx + r * 0.62, hy - r * 0.53); x.textBaseline = 'alphabetic';
      }
    }
  }
  if (st.toast && st.toast.a > 0 && st.a > 0.6) {
    x.globalAlpha = st.toast.a;
    const pw = 0.165 * W, ph = 0.085 * H, px = R - pw, py = 0.36 * H + (1 - st.toast.a) * 8 * U;
    glass(x, px, py, pw, ph, ph * 0.2, U);
    x.fillStyle = '#ffb547'; x.beginPath(); x.arc(px + ph * 0.34, py + ph * 0.5, ph * 0.12, 0, Math.PI * 2); x.fill();
    x.fillStyle = '#fff'; x.font = font(500, ph * 0.24); text(x, st.toast.title, px + ph * 0.62, py + ph * 0.45);
    x.fillStyle = 'rgba(255,255,255,0.75)'; x.font = font(400, ph * 0.2); text(x, st.toast.sub, px + ph * 0.62, py + ph * 0.77);
  }
  a = el(0.36);
  if (a > 0) {
    x.globalAlpha = a;
    x.fillStyle = '#fff'; x.font = font(300, 0.036 * W); text(x, st.timeText, R, 0.62 * H - slide(a), 'right', 4 * U);
    x.fillStyle = 'rgba(255,255,255,0.92)'; x.font = font(400, 0.017 * W); text(x, st.place, R, 0.67 * H - slide(a), 'right');
  }
  x.restore();
  x.globalAlpha = 1;
}

/** World-locked brackets around the task object (quad already in canvas coords). */
export function drawTaskBrackets(x, g, quad, label, a) {
  if (a <= 0 || !quad) return;
  const { W } = g, U = W / 1000;
  x.save();
  x.globalAlpha = a;
  x.strokeStyle = 'rgba(255,255,255,0.9)'; x.lineWidth = Math.max(1, 1.6 * U); x.lineCap = 'round';
  x.shadowColor = 'rgba(0,0,0,0.4)'; x.shadowBlur = 4;
  const [tl, tr, br, bl] = quad, k = 0.12;
  const corner = (p, q, r) => {
    x.beginPath();
    x.moveTo(p[0] + (q[0] - p[0]) * k, p[1] + (q[1] - p[1]) * k); x.lineTo(p[0], p[1]); x.lineTo(p[0] + (r[0] - p[0]) * k, p[1] + (r[1] - p[1]) * k);
    x.stroke();
  };
  corner(tl, tr, bl); corner(tr, tl, br); corner(br, bl, tr); corner(bl, br, tl);
  x.shadowBlur = 0;
  x.font = font(500, 0.015 * W); x.textBaseline = 'alphabetic';
  const tw = x.measureText(label).width, h = 0.025 * W, px = tl[0], py = tl[1] - 0.01 * W;
  x.fillStyle = 'rgba(12,16,22,0.55)'; rrect(x, px, py - h * 0.75, tw + h * 0.8, h, h * 0.2); x.fill();
  x.fillStyle = '#fff'; x.textAlign = 'left'; x.fillText(label, px + h * 0.4, py - h * 0.75 + h * 0.68);
  x.restore();
  x.globalAlpha = 1;
}
