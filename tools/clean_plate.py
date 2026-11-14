"""Clutter-free clean plate of the demo desk: removes every object except the laptop and hands,
fills the desk with a multi-scale normalized-convolution field and adds a lit bevel at the far edge.

usage: python3 tools/clean_plate.py desk.png
"""
import sys
import cv2, numpy as np, json
img = cv2.imread(sys.argv[1] if len(sys.argv) > 1 else 'desk.png'); H, W = img.shape[:2]
meta = json.load(open('assets/demo/masks/objects.json', encoding='utf-8'))
edge = np.interp(np.arange(W), [0, 150, 300, 420, 470, 560, W - 1], [178, 177, 175, 174, 176, 178, 180])
clutter = np.zeros((H, W), np.uint8)
for m in meta:
    if m['id'] in ('laptop', 'hands'): continue
    clutter = np.maximum(clutter, cv2.imread(f"assets/demo/masks/{m['id']}.png", 0))
clutter = cv2.dilate((clutter > 30).astype(np.uint8), np.ones((9, 9), np.uint8)) > 0
keepm = cv2.dilate(((cv2.imread('assets/demo/masks/laptop.png', 0) > 40) | (cv2.imread('assets/demo/masks/hands.png', 0) > 40)).astype(np.uint8), np.ones((7, 7), np.uint8)) > 0
yy = np.arange(H)[:, None]
far = yy < (edge[None, :] + 2)
f = img.astype(np.float32)

def smooth_fill(known):
    fill = np.zeros_like(f); have = np.zeros((H, W), bool)
    for s, th in [(6, .15), (12, .15), (24, .1), (48, .05), (96, .01), (192, 1e-4)]:
        num = cv2.GaussianBlur(f * known[..., None], (0, 0), s); den = cv2.GaussianBlur(known, (0, 0), s)
        est = num / np.maximum(den, 1e-6)[..., None]
        good = (den > th) & ~have
        fill[good] = est[good]; have |= good
    return cv2.GaussianBlur(fill, (0, 0), 2)

band0 = (yy >= edge[None, :] - 2) & (yy < edge[None, :] + 58)
hole = (clutter | band0) & ~keepm & ~far
for it in range(2):   # also pull out leftovers (stand feet, cables) near the far edge that differ from the desk
    fill = smooth_fill((~hole & ~keepm & ~far).astype(np.float32))
    band = (yy >= edge[None, :]) & (yy < edge[None, :] + 70)
    diff = np.abs(f.mean(2) - fill.mean(2))
    extra = band & (diff > 22) & ~keepm
    hole = hole | (cv2.dilate(extra.astype(np.uint8), np.ones((7, 7), np.uint8)) > 0) & ~keepm & ~far
fill = smooth_fill((~hole & ~keepm & ~far).astype(np.float32))
noise = cv2.GaussianBlur(np.random.default_rng(3).normal(0, 3.0, img.shape).astype(np.float32), (0, 0), 0.7)
soft = cv2.GaussianBlur(hole.astype(np.float32), (0, 0), 3.0)[..., None]
clean = f * (1 - soft) + (fill + noise) * soft
# the desk ends in a thin lit bevel with a soft shadow just in front of it
d = yy - edge[None, :]
bevel = np.exp(-((d - 3.0) / 1.2) ** 2)[..., None] * 38
shade = -np.exp(-((d - 7.0) / 4.0) ** 2)[..., None] * 10
nk = (~keepm)[..., None]
clean = np.clip(clean + (bevel + shade) * nk, 0, 255).astype(np.uint8)
up = cv2.resize(clean, (W * 2, H * 2), interpolation=cv2.INTER_LANCZOS4).astype(np.float32)
up = np.clip(up * 1.35 - cv2.GaussianBlur(up, (0, 0), 1.2) * 0.35, 0, 255)
cv2.imwrite('assets/demo/desk_clean.jpg', up.astype(np.uint8), [cv2.IMWRITE_JPEG_QUALITY, 88])
