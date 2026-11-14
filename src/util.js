export const clamp = (v, a = 0, b = 1) => Math.min(b, Math.max(a, v));
export const lerp = (a, b, t) => a + (b - a) * t;
export const easeInOut = (t) => (t < 0.5 ? 4 * t * t * t : 1 - Math.pow(-2 * t + 2, 3) / 2);
export const easeOut = (t) => 1 - Math.pow(1 - t, 3);

export function mk(w, h, opts) {
  const c = document.createElement('canvas');
  c.width = Math.max(1, Math.round(w));
  c.height = Math.max(1, Math.round(h));
  return c;
}

export function ctx2d(c, opts) {
  return c.getContext('2d', opts);
}

export function loadImage(url) {
  return new Promise((resolve, reject) => {
    const img = new Image();
    img.decoding = 'async';
    img.onload = () => resolve(img);
    img.onerror = () => reject(new Error('Could not load image: ' + url));
    img.src = url;
  });
}

export function rrect(c, x, y, w, h, r) {
  r = Math.max(0, Math.min(r, w / 2, h / 2));
  c.beginPath();
  c.moveTo(x + r, y);
  c.arcTo(x + w, y, x + w, y + h, r);
  c.arcTo(x + w, y + h, x, y + h, r);
  c.arcTo(x, y + h, x, y, r);
  c.arcTo(x, y, x + w, y, r);
  c.closePath();
}

export const FILTER_OK = (() => {
  try { return typeof document.createElement('canvas').getContext('2d').filter === 'string'; } catch (e) { return false; }
})();

/** Cheap separable-free blur: downscale then upscale with smoothing, twice. */
export function cheapBlur(src, dst, factor) {
  const w = Math.max(2, Math.round(dst.width / factor)), h = Math.max(2, Math.round(dst.height / factor));
  if (!cheapBlur.a || cheapBlur.a.width !== w || cheapBlur.a.height !== h) {
    cheapBlur.a = mk(w, h); cheapBlur.b = mk(Math.max(2, w >> 1), Math.max(2, h >> 1));
  }
  const a = cheapBlur.a.getContext('2d'), b = cheapBlur.b.getContext('2d');
  a.imageSmoothingEnabled = b.imageSmoothingEnabled = true;
  a.drawImage(src, 0, 0, w, h);
  b.drawImage(cheapBlur.a, 0, 0, cheapBlur.b.width, cheapBlur.b.height);
  a.drawImage(cheapBlur.b, 0, 0, w, h);
  const d = dst.getContext('2d');
  d.imageSmoothingEnabled = true;
  d.drawImage(cheapBlur.a, 0, 0, dst.width, dst.height);
}
