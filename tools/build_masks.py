"""Per-object soft masks for the demo photo (run from the repo root).

Hands: MediaPipe landmarks (tools/demo_hands.json) seed GrabCut, forearms added as rough polygons.
Objects: hand-drawn polygons refined by GrabCut inside a thin band around the outline.

usage: python3 tools/build_masks.py <desk.png 626x417>
"""
import sys
import cv2, numpy as np, json
img = cv2.imread(sys.argv[1] if len(sys.argv) > 1 else 'desk.png'); H, W = img.shape[:2]
hands = json.load(open('tools/demo_hands.json'))  # MediaPipe hand landmarks for the demo photo
P = lambda pts: np.array(pts, np.int32)

def grabcut_band(poly, band=5, extra_fg=None, iters=5):
    m = np.zeros((H, W), np.uint8); cv2.fillPoly(m, [P(poly)], 255)
    k = cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2*band+1, 2*band+1))
    fg = cv2.erode(m, k); bgk = cv2.dilate(m, k)
    gc = np.full((H, W), cv2.GC_BGD, np.uint8)
    gc[bgk > 0] = cv2.GC_PR_BGD; gc[m > 0] = cv2.GC_PR_FGD; gc[fg > 0] = cv2.GC_FGD
    if extra_fg is not None: gc[extra_fg > 0] = cv2.GC_FGD
    bgd = np.zeros((1, 65), np.float64); fgd = np.zeros((1, 65), np.float64)
    cv2.grabCut(img, gc, None, bgd, fgd, iters, cv2.GC_INIT_WITH_MASK)
    return np.where((gc == cv2.GC_FGD) | (gc == cv2.GC_PR_FGD), 255, 0).astype(np.uint8)

def hands_mask():
    pr = np.zeros((H, W), np.uint8); sure = np.zeros((H, W), np.uint8)
    bones = [(0,1),(1,2),(2,3),(3,4),(0,5),(5,6),(6,7),(7,8),(5,9),(9,10),(10,11),(11,12),(9,13),(13,14),(14,15),(15,16),(13,17),(0,17),(17,18),(18,19),(19,20)]
    for h in hands:
        p = np.array(h['pts']); sc = np.linalg.norm(p[0] - p[9])
        hull = cv2.convexHull(p.astype(np.int32)); cv2.fillPoly(pr, [hull], 255)
        for a, b in bones:
            cv2.line(sure, tuple(map(int, p[a])), tuple(map(int, p[b])), 255, max(2, int(sc * 0.12)))
        cv2.fillPoly(sure, [P([p[0], p[1], p[5], p[9], p[13], p[17]])], 255)
    pr = cv2.dilate(pr, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (31, 31)))
    left_arm = [(195,300),(280,300),(292,350),(262,382),(247,417),(5,417),(60,392),(150,355),(190,335)]
    right_arm = [(440,318),(505,298),(565,338),(626,378),(626,417),(445,417),(428,380)]
    cv2.fillPoly(pr, [P(left_arm), P(right_arm)], 255)
    cv2.line(sure, (238, 345), (140, 414), 255, 26); cv2.line(sure, (470, 372), (560, 414), 255, 26)
    sure &= pr
    gc = np.full((H, W), cv2.GC_BGD, np.uint8); gc[pr > 0] = cv2.GC_PR_FGD; gc[sure > 0] = cv2.GC_FGD
    bgd = np.zeros((1, 65), np.float64); fgd = np.zeros((1, 65), np.float64)
    cv2.grabCut(img, gc, None, bgd, fgd, 6, cv2.GC_INIT_WITH_MASK)
    return np.where((gc == cv2.GC_FGD) | (gc == cv2.GC_PR_FGD), 255, 0).astype(np.uint8)

objects = {
  'laptop':      ('Laptop',       [(259,130),(431,130),(434,234),(458,278),(492,318),(488,323),(300,325),(213,307),(238,262),(257,236)], 5),
  'monitor':     ('Main monitor', [(179,12),(444,17),(443,168),(180,169)], 4),
  'sidemonitor': ('Side monitor', [(0,24),(175,36),(188,172),(0,190)], 4),
  'phone':       ('Phone',        [(479,145),(520,146),(518,216),(476,214)], 3),
  'keyboard':    ('Keyboard',     [(0,236),(205,233),(200,276),(0,300)], 4),
  'notebook':    ('Notebook',     [(491,224),(626,232),(626,318),(512,302),(505,270)], 4),
  'tablet':      ('Memo pad',     [(150,194),(240,193),(228,232),(150,230)], 3),
  'mouse':       ('Mouse',        [(133,182),(165,180),(166,196),(135,198)], 2),
}
meta = []
hm = hands_mask()
masks = {'hands': hm}
meta.append({'id': 'hands', 'label': 'Hands', 'locked': True})
for k, (label, poly, band) in objects.items():
    masks[k] = grabcut_band(poly, band)
    meta.append({'id': k, 'label': label, 'poly': poly})
for k, m in masks.items():
    # clean + antialias
    m = cv2.morphologyEx(m, cv2.MORPH_OPEN, np.ones((3, 3), np.uint8))
    n, lab, st, _ = cv2.connectedComponentsWithStats(m)
    if n > 1:
        keep = 1 + np.argmax(st[1:, cv2.CC_STAT_AREA]) if k != 'hands' else None
        if k == 'hands':
            big = [i for i in range(1, n) if st[i, cv2.CC_STAT_AREA] > 400]; m = np.isin(lab, big).astype(np.uint8) * 255
        else: m = (lab == keep).astype(np.uint8) * 255
    m = cv2.GaussianBlur(m, (3, 3), 0.8)
    cv2.imwrite(f'assets/demo/masks/{k}.png', m); masks[k] = m
json.dump(meta, open('assets/demo/masks/objects.json', 'w'), ensure_ascii=False, indent=1)
# visualization
vis = img.copy().astype(np.float32)
cols = {'hands': (80,200,255), 'laptop': (90,220,120), 'monitor': (255,120,80), 'sidemonitor': (255,80,200), 'phone': (60,60,255), 'keyboard': (200,200,60), 'notebook': (255,200,120), 'tablet': (120,255,255), 'mouse': (180,120,255)}
for k, m in masks.items():
    a = (m.astype(np.float32) / 255)[..., None] * 0.5
    vis = vis * (1 - a) + np.array(cols[k], np.float32) * a
    cs, _ = cv2.findContours((m > 127).astype(np.uint8), cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
    cv2.drawContours(vis, cs, -1, cols[k], 1)
cv2.imwrite('masks_vis.png', cv2.resize(vis.astype(np.uint8), (W * 2, H * 2), interpolation=cv2.INTER_NEAREST))
print({k: int((m > 127).sum()) for k, m in masks.items()})
