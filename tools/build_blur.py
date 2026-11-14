"""Clean plate + lens-blur levels for the demo photo.

Removes the laptop and hands (row-wise interpolation of the desk around them), then
applies a disc (bokeh) blur in linear light at three strengths. The app crossfades
between desk.jpg -> desk_blur1..3.jpg, which reads as a focus pull with no halo
around the objects that stay sharp.

usage: python3 tools/build_blur.py <desk.png 626x417> <masks dir> <out dir>
"""
import sys, cv2, numpy as np

src, mdir, out = sys.argv[1:4]
img = cv2.imread(src).astype(np.float32); H, W = img.shape[:2]
hm = cv2.imread(f'{mdir}/hands.png', 0); lp = cv2.imread(f'{mdir}/laptop.png', 0)
fg = cv2.dilate(((hm > 40) | (lp > 40)).astype(np.uint8), np.ones((9, 9), np.uint8)) > 0
clean = img.copy()
for y in range(H):
    row = fg[y]; x = 0
    while x < W:
        if not row[x]: x += 1; continue
        x0 = x
        while x < W and row[x]: x += 1
        L = img[y, max(0, x0 - 4):x0].mean(0) if x0 > 0 else None
        R = img[y, x:min(W, x + 4)].mean(0) if x < W else None
        L = R if L is None else L; R = L if R is None else R
        t = np.linspace(0, 1, x - x0, dtype=np.float32)[:, None]
        clean[y, x0:x] = L * (1 - t) + R * t
clean = np.where(fg[..., None], cv2.GaussianBlur(clean, (0, 0), 6), img)
up = cv2.resize(cv2.GaussianBlur(clean, (0, 0), 0.6), (W * 2, H * 2), interpolation=cv2.INTER_CUBIC) / 255.0
lin = np.power(np.clip(up, 0, 1), 2.2)
lin = lin * (1 + 2.5 * np.clip((lin - 0.55) / 0.45, 0, 1) ** 2)   # let bright windows bloom


def disc(r):
    k = np.zeros((2 * r + 1, 2 * r + 1), np.float32); cv2.circle(k, (r, r), r, 1, -1, cv2.LINE_AA); return k / k.sum()


for i, r in enumerate([5, 12, 24], 1):
    b = cv2.GaussianBlur(cv2.filter2D(lin, -1, disc(r), borderType=cv2.BORDER_REFLECT), (0, 0), r * 0.25)
    o = np.power(np.clip((1 - np.exp(-b * 1.6)) / (1 - np.exp(-1.6)), 0, 1), 1 / 2.2)
    cv2.imwrite(f'{out}/desk_blur{i}.jpg', (o * 255).astype(np.uint8), [cv2.IMWRITE_JPEG_QUALITY, 86])

sharp = cv2.resize(img, (W * 2, H * 2), interpolation=cv2.INTER_LANCZOS4)
sharp = np.clip(sharp * 1.45 - cv2.GaussianBlur(sharp, (0, 0), 1.2) * 0.45, 0, 255)
cv2.imwrite(f'{out}/desk.jpg', sharp.astype(np.uint8), [cv2.IMWRITE_JPEG_QUALITY, 90])
print('done')
