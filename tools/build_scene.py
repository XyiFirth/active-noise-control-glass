"""Extra object masks and the far-region mask for the demo photo (run after build_masks.py, from the repo root).

usage: python3 tools/build_scene.py desk.png
"""
import sys
import cv2, numpy as np, json
img = cv2.imread(sys.argv[1] if len(sys.argv) > 1 else 'desk.png'); H, W = img.shape[:2]
P = lambda pts: np.array(pts, np.int32)

def grabcut_band(poly, band=4, iters=5):
    m = np.zeros((H, W), np.uint8); cv2.fillPoly(m, [P(poly)], 255)
    k = cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * band + 1, 2 * band + 1))
    gc = np.full((H, W), cv2.GC_BGD, np.uint8)
    gc[cv2.dilate(m, k) > 0] = cv2.GC_PR_BGD; gc[m > 0] = cv2.GC_PR_FGD; gc[cv2.erode(m, k) > 0] = cv2.GC_FGD
    cv2.grabCut(img, gc, None, np.zeros((1, 65)), np.zeros((1, 65)), iters, cv2.GC_INIT_WITH_MASK)
    out = np.where((gc == cv2.GC_FGD) | (gc == cv2.GC_PR_FGD), 255, 0).astype(np.uint8)
    n, lab, st, _ = cv2.connectedComponentsWithStats(out)
    if n > 1: out = (lab == 1 + np.argmax(st[1:, cv2.CC_STAT_AREA])).astype(np.uint8) * 255
    return cv2.GaussianBlur(out, (3, 3), 0.8)

extra = {
  'bottle': ('Water bottle', [(578,124),(617,124),(619,211),(577,211)], 3),
  'mug':    ('Mug',          [(512,147),(541,147),(541,183),(512,183)], 3),
  'books':  ('Books',        [(427,159),(483,157),(481,186),(427,187)], 3),
  'plant':  ('Plant',        [(431,98),(492,98),(490,162),(431,162)], 4),
  'cables': ('Cables',       [(427,187),(479,189),(477,221),(427,219)], 3),
}
meta = json.load(open('assets/demo/masks/objects.json', encoding='utf-8'))
labels = {'hands': 'Hands', 'laptop': 'Laptop', 'monitor': 'Main monitor', 'sidemonitor': 'Side monitor', 'phone': 'Phone', 'keyboard': 'Keyboard', 'notebook': 'Notebook', 'tablet': 'Memo pad', 'mouse': 'Mouse'}
for m in meta: m['label'] = labels[m['id']]
for k, (label, poly, band) in extra.items():
    cv2.imwrite(f'assets/demo/masks/{k}.png', grabcut_band(poly, band))
    meta.append({'id': k, 'label': label, 'poly': poly})
# the side monitor's stand belongs to the side monitor
sm = cv2.imread('assets/demo/masks/sidemonitor.png', 0)
stand = np.zeros((H, W), np.uint8)
cv2.fillPoly(stand, [P([(50,172),(76,172),(79,204),(150,217),(148,229),(72,223),(0,242),(0,229),(49,208)])], 255)
sm = cv2.GaussianBlur(np.maximum(sm, stand), (3, 3), 0.8)
cv2.imwrite('assets/demo/masks/sidemonitor.png', sm)
json.dump(meta, open('assets/demo/masks/objects.json', 'w', encoding='utf-8'), ensure_ascii=False, indent=1)

# far region: everything beyond the desk's far edge (soft step), as a mask
edge = np.interp(np.arange(W), [0, 150, 300, 420, 470, 560, W - 1], [178, 177, 175, 174, 176, 178, 180])
yy = np.arange(H)[:, None].astype(np.float32)
far = np.clip((edge[None, :] + 4 - yy) / 8, 0, 1)
cv2.imwrite('assets/demo/far.png', (far * 255).astype(np.uint8))

