"""usage: python3 tools/render_spaces.py assets/spaces          (full plates with a table)
       python3 tools/render_spaces.py assets/spaces --far    (room beyond the desk only)

Offline HDR renderer for defocused study-space plates (3:2, matches the demo photo).

Each plate = far layer (room, shelves, lights) blurred with a lens disc kernel,
plus a perspective table surface with depth-dependent blur, ACES tonemap and grain.
Perspective matches the demo photo: vanishing point ~(0.545W, 0.24H), table far edge ~0.48H.
"""
import cv2, numpy as np, sys

W, H = 1500, 1000
VP = (0.545 * W, 0.24 * H)
rng = np.random.default_rng(7)
FAR_ONLY = False  # True: render only the room beyond the desk (no table), for compositing behind a real desk


def disc(r):
    r = max(1, int(r))
    k = np.zeros((2 * r + 1, 2 * r + 1), np.float32)
    cv2.circle(k, (r, r), r, 1, -1, cv2.LINE_AA)
    rim = cv2.circle(np.zeros_like(k), (r, r), r, 1, max(1, r // 6), cv2.LINE_AA)
    k = k + 0.25 * rim * (k > 0)  # slight bright rim
    return k / k.sum()


def lens_blur(img, r):
    b = cv2.filter2D(img, -1, disc(r), borderType=cv2.BORDER_REFLECT)
    return cv2.GaussianBlur(b, (0, 0), max(0.6, r * 0.15))


def aces(x):
    return np.clip((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0, 1)


def rgb(h):
    h = h.lstrip('#')
    return np.array([int(h[4:6], 16), int(h[2:4], 16), int(h[0:2], 16)], np.float32) / 255.0  # BGR


def lin(c):
    return np.power(c, 2.2)


def vgrad(top, bottom, h=H, w=W):
    t = np.linspace(0, 1, h, dtype=np.float32)[:, None, None]
    return np.broadcast_to(lin(top) * (1 - t) + lin(bottom) * t, (h, w, 3)).copy()


def spot(img, x, y, r, col, val):
    cv2.circle(img, (int(x), int(y)), max(1, int(r)), tuple(float(v) for v in lin(col) * val), -1, cv2.LINE_AA)


def rect(img, x0, y0, x1, y1, col, val=1.0):
    cv2.rectangle(img, (int(x0), int(y0)), (int(x1), int(y1)), tuple(float(v) for v in lin(col) * val), -1)


def shelves(img, x0, x1, y0, y1, rows, pal, val=1.0, post='#2a1a10'):
    rh = (y1 - y0) / rows
    for r in range(rows):
        base = y0 + (r + 1) * rh - rh * 0.08
        x = x0
        while x < x1:
            w = rng.uniform(0.006, 0.014) * W
            if rng.random() < 0.05:
                x += w * 2; continue
            h = rh * rng.uniform(0.6, 0.9)
            c = rgb(pal[rng.integers(len(pal))]) * rng.uniform(0.7, 1.1)
            rect(img, x, base - h, x + w - 1, base, np.clip(c, 0, 1), val)
            x += w
        rect(img, x0, base, x1, base + rh * 0.08, rgb(post), val * 0.8)
    for px in np.linspace(x0, x1, 5):
        rect(img, px - 0.005 * W, y0, px + 0.005 * W, y1, rgb(post), val * 0.7)


def wood_texture(tw, th, base, dark, plank=0.0):
    u = np.linspace(0, 1, tw, dtype=np.float32)[None, :]
    v = np.linspace(0, 1, th, dtype=np.float32)[:, None]
    n = cv2.resize(rng.random((th // 8, tw // 64)).astype(np.float32), (tw, th), interpolation=cv2.INTER_CUBIC)
    n = cv2.resize(rng.random((th // 64, tw // 8)).astype(np.float32), (tw, th), interpolation=cv2.INTER_CUBIC)
    grain = 0.5 + 0.5 * np.sin((u * 160 + n * 6 + np.sin(v * 5) * 0.8) * np.pi)
    fine = cv2.resize(rng.random((th // 40, tw // 2)).astype(np.float32), (tw, th), interpolation=cv2.INTER_LINEAR)
    t = np.clip(0.55 * grain + 0.45 * fine, 0, 1)[..., None]
    tex = lin(base) * (1 - t * 0.45) + lin(dark) * (t * 0.45)
    if plank:
        for k in np.arange(plank, 1, plank):
            x = int(k * tw); tex[:, max(0, x - 2):x + 2] *= 0.8
    return tex.astype(np.float32)


def table_layer(tex, yf=0.48 * H, yn=1.35 * H, xl=-0.5 * W, xr=1.6 * W):
    th, tw = tex.shape[:2]
    ratio = (yn - VP[1]) / (yf - VP[1])
    near_l = VP[0] + (xl - VP[0]) * ratio
    near_r = VP[0] + (xr - VP[0]) * ratio
    src = np.float32([[0, 0], [tw, 0], [tw, th], [0, th]])
    dst = np.float32([[xl, yf], [xr, yf], [near_r, yn], [near_l, yn]])
    M = cv2.getPerspectiveTransform(src, dst)
    out = cv2.warpPerspective(tex, M, (W, H), flags=cv2.INTER_LINEAR, borderMode=cv2.BORDER_CONSTANT)
    mask = cv2.warpPerspective(np.ones((th, tw), np.float32), M, (W, H))
    return out, mask


def depth_blur_table(tab, mask, r_far, r_focus, r_near, yf=0.48 * H, yfocus=0.66 * H):
    levels = [lens_blur(tab, r) for r in (r_focus, (r_focus + r_far) / 2, r_far, r_near)]
    y = np.arange(H, dtype=np.float32)[:, None, None]
    out = np.zeros_like(tab)
    # far side: interpolate far -> focus between yf and yfocus; near side: focus -> near below yfocus
    a = np.clip((yfocus - y) / (yfocus - yf), 0, 1)
    b = np.clip((y - yfocus) / (H - yfocus), 0, 1)
    out = levels[0] * (1 - a) * (1 - b) + levels[2] * a * (1 - b) + levels[3] * b
    m = cv2.GaussianBlur(mask, (0, 0), 3)[..., None]
    return out, m


def finish(img, exposure, tint, grain=0.012, vign=0.35):
    x = aces(img * exposure)
    x = np.power(x, 1 / 2.2)
    x = x * tint
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    d = np.sqrt(((xx - W / 2) / (W / 2)) ** 2 + ((yy - H / 2) / (H / 2)) ** 2)
    x *= (1 - vign * np.clip(d - 0.35, 0, 1) ** 1.6)[..., None]
    x += rng.normal(0, grain, x.shape).astype(np.float32)
    return np.clip(x * 255, 0, 255).astype(np.uint8)


def edge_and_reflections(tab, m, lights, col='#ffe2b8', yf=0.48 * H):
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    edge = np.exp(-((y - yf - 4) / 3.0) ** 2)[..., None] * (m[..., None] > 0.5)
    tab = tab + edge * lin(rgb(col)) * 0.35
    for lx, strength in lights:
        g = np.exp(-(((x - lx) / (0.035 * W)) ** 2 + ((y - yf - 0.06 * H) / (0.05 * H)) ** 2))[..., None]
        tab = tab + g * lin(rgb(col)) * strength
    return tab


def library():
    far = vgrad(rgb('#3b2416'), rgb('#24160d'))
    pal = ['#7a2e22', '#2f4a3a', '#8a6a3a', '#3b3f5c', '#6b4b2a', '#b8a27a', '#5a2626', '#556b4f', '#7c5c3b', '#2c3a4f']
    shelves(far, -20, 0.36 * W, 0.02 * H, 0.5 * H, 6, pal, 0.9)
    shelves(far, 0.64 * W, W + 20, 0.02 * H, 0.5 * H, 6, pal, 0.9)
    # tall arched window at the back (cool daylight)
    rect(far, 0.42 * W, 0.0, 0.58 * W, 0.4 * H, rgb('#cfd9e6'), 2.2)
    for x in (0.47, 0.53):
        rect(far, x * W - 3, 0, x * W + 3, 0.4 * H, rgb('#2a1a10'), 0.6)
    rect(far, 0.42 * W, 0.2 * H - 3, 0.58 * W, 0.2 * H + 3, rgb('#2a1a10'), 0.6)
    # mid-distance reading tables with green banker's lamps
    rect(far, 0.0, 0.40 * H, W, 0.5 * H, rgb('#3a2414'), 0.7)
    for x in np.linspace(0.06, 0.94, 7) + rng.uniform(-0.025, 0.025, 7):
        spot(far, x * W, 0.395 * H, 0.012 * W, rgb('#3f8a55'), 1.4)
        spot(far, x * W, 0.41 * H, 0.006 * W, rgb('#ffd9a0'), 9.0)
        cv2.ellipse(far, (int(x * W), int(0.44 * H)), (int(0.05 * W), int(0.015 * H)), 0, 0, 360, tuple(float(v) for v in lin(rgb('#ffcf8a')) * 1.6), -1, cv2.LINE_AA)
    # pendant lights near the ceiling
    for x in np.linspace(0.1, 0.9, 5):
        spot(far, x * W + rng.uniform(-20, 20), 0.07 * H, 0.008 * W, rgb('#ffd29a'), 14.0)
    far = lens_blur(far, 0.024 * W)
    if FAR_ONLY:
        return finish(far, {'library': 1.1, 'window': 0.85, 'night': 1.25}['library'], np.array([0.97, 1.0, 1.02], np.float32), vign=0.0)
    tex = wood_texture(2400, 1800, rgb('#6e4a30'), rgb('#3e2717'), plank=0.18)
    tab, m = table_layer(tex)
    tab = edge_and_reflections(tab, m, [(x * W, 0.5) for x in np.linspace(0.06, 0.94, 7)])
    # warm lamp pool on our table, just past the laptop
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    pool = np.exp(-(((x - 0.62 * W) / (0.35 * W)) ** 2 + ((y - 0.55 * H) / (0.18 * H)) ** 2))[..., None]
    tab = tab * (0.5 + 1.1 * pool * lin(rgb('#ffd7a8')))
    tab, m = depth_blur_table(tab, m, 0.012 * W, 0.002 * W, 0.008 * W)
    img = far * (1 - m) + tab * m
    return finish(img, 1.1, np.array([0.95, 1.0, 1.04], np.float32))


def window_room():
    far = vgrad(rgb('#e9ecef'), rgb('#cfd3d6'))
    # big window wall with mullions, overexposed daylight
    rect(far, 0.08 * W, 0.0, 0.92 * W, 0.44 * H, rgb('#f4f7fb'), 3.2)
    for x in np.linspace(0.08, 0.92, 6):
        rect(far, x * W - 5, 0, x * W + 5, 0.44 * H, rgb('#d8dcdf'), 0.9)
    rect(far, 0.08 * W, 0.22 * H - 4, 0.92 * W, 0.22 * H + 4, rgb('#d8dcdf'), 0.9)
    # trees outside + plants on the sill (green blobs, sun glints)
    for _ in range(45):
        cx, cy = rng.uniform(0.08, 0.92) * W, rng.uniform(0.12, 0.34) * H
        spot(far, cx, cy, rng.uniform(0.01, 0.04) * W, rgb(['#7fa36a', '#a7c48d', '#5d7f4e'][rng.integers(3)]), rng.uniform(1.2, 2.4))
    for _ in range(40):
        spot(far, rng.uniform(0.1, 0.9) * W, rng.uniform(0.03, 0.3) * H, 0.003 * W, rgb('#fffbe8'), 8.0)
    for x in (0.15, 0.33, 0.7, 0.86):
        for _ in range(18):
            spot(far, x * W + rng.normal(0, 0.03 * W), 0.38 * H + rng.normal(0, 0.04 * H), rng.uniform(0.008, 0.02) * W, rgb(['#3f6b3a', '#5c8a4a'][rng.integers(2)]), 0.9)
        rect(far, x * W - 0.02 * W, 0.4 * H, x * W + 0.02 * W, 0.47 * H, rgb('#e8e2d8'), 1.0)
    rect(far, 0.0, 0.44 * H, W, 0.5 * H, rgb('#c9c4bb'), 1.0)
    far = lens_blur(far, 0.022 * W)
    if FAR_ONLY:
        return finish(far, {'library': 1.1, 'window': 0.85, 'night': 1.25}['window'], np.array([0.97, 1.0, 1.02], np.float32), vign=0.0)
    tex = wood_texture(2400, 1800, rgb('#d6c2a2'), rgb('#bba27f'), plank=0.0)
    # window light falling on the table: soft stripes in table space
    th_, tw_ = tex.shape[:2]
    uu = np.linspace(0, 1, tw_, dtype=np.float32)[None, :]
    vv = np.linspace(0, 1, th_, dtype=np.float32)[:, None]
    stripes = (np.sin((uu * 9 + vv * 2.2) * np.pi * 2) > 0.2).astype(np.float32)
    stripes = cv2.GaussianBlur(stripes, (0, 0), 18) * np.exp(-((vv - 0.15) / 0.35) ** 2)
    tex = tex * (0.85 + 0.6 * stripes[..., None])
    tab, m = table_layer(tex)
    tab = edge_and_reflections(tab, m, [(0.3 * W, 0.4), (0.7 * W, 0.4)], '#ffffff')
    tab, m = depth_blur_table(tab, m, 0.012 * W, 0.002 * W, 0.008 * W)
    img = far * (1 - m) + tab * m
    return finish(img, 0.85, np.array([1.0, 1.0, 0.98], np.float32), vign=0.2)


def night_study():
    far = vgrad(rgb('#141822'), rgb('#0c0e14'))
    # window with distant city lights
    rect(far, 0.3 * W, 0.04 * H, 0.86 * W, 0.42 * H, rgb('#1a2236'), 0.9)
    cols = ['#ffcf7a', '#ffe9c2', '#9fc6ff', '#ff9c6b', '#fff3da']
    for _ in range(170):
        spot(far, rng.uniform(0.3, 0.86) * W, rng.uniform(0.18, 0.42) * H, 0.0025 * W, rgb(cols[rng.integers(5)]), rng.uniform(3, 12))
    for x in (0.3, 0.58, 0.86):
        rect(far, x * W - 6, 0.04 * H, x * W + 6, 0.42 * H, rgb('#0a0b0f'), 0.6)
    shelves(far, -20, 0.27 * W, 0.0, 0.5 * H, 6, ['#3a2a22', '#24303a', '#4a3a28', '#2c2420', '#5a4a3a'], 0.35, '#120c09')
    shelves(far, 0.88 * W, W + 20, 0.0, 0.5 * H, 6, ['#3a2a22', '#24303a', '#4a3a28'], 0.35, '#120c09')
    # desk lamp (left) and its warm wash on the wall
    spot(far, 0.2 * W, 0.3 * H, 0.03 * W, rgb('#ffcf8a'), 7.0)
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    wash = np.exp(-(((x - 0.2 * W) / (0.3 * W)) ** 2 + ((y - 0.32 * H) / (0.25 * H)) ** 2))[..., None]
    far = far + wash * lin(rgb('#ff9f4a')) * 0.5
    rect(far, 0.0, 0.44 * H, W, 0.5 * H, rgb('#1a120c'), 1.0)
    far = lens_blur(far, 0.024 * W)
    if FAR_ONLY:
        return finish(far, {'library': 1.1, 'window': 0.85, 'night': 1.25}['night'], np.array([0.97, 1.0, 1.02], np.float32), vign=0.0)
    tex = wood_texture(2400, 1800, rgb('#3e2a1e'), rgb('#1d130c'), plank=0.0)
    tab, m = table_layer(tex)
    tab = edge_and_reflections(tab, m, [(0.2 * W, 0.6), (0.5 * W, 0.15), (0.7 * W, 0.15)])
    pool = np.exp(-(((x - 0.38 * W) / (0.42 * W)) ** 2 + ((y - 0.62 * H) / (0.3 * H)) ** 2))[..., None]
    tab = tab * (0.25 + 2.2 * pool * lin(rgb('#ffcf9a')))
    tab, m = depth_blur_table(tab, m, 0.012 * W, 0.002 * W, 0.008 * W)
    img = far * (1 - m) + tab * m
    return finish(img, 1.25, np.array([1.02, 1.0, 0.98], np.float32), vign=0.45)


if __name__ == '__main__':
    out = sys.argv[1] if len(sys.argv) > 1 else '.'
    FAR_ONLY = '--far' in sys.argv
    for name, fn in [('library', library), ('window', window_room), ('night', night_study)]:
        rng = np.random.default_rng(7)
        cv2.imwrite(f"{out}/{'far_' if FAR_ONLY else ''}{name}.jpg", fn(), [cv2.IMWRITE_JPEG_QUALITY, 86])
        print('wrote', name)
