# Draws DistrictPlanner.route.txt (written by every inftest): main line dark, parallel line light, bridges blue;
# prints the points where the heading changes by more than 1.5 deg between 25 m samples (the wobble).
# usage: python tools/route_draw.py [route.txt] [out.png] [x0 z0 x1 z1]
import sys, math
from PIL import Image, ImageDraw
src = sys.argv[1] if len(sys.argv) > 1 else '../DistrictPlanner.route.txt'
out = sys.argv[2] if len(sys.argv) > 2 else 'build/route.png'
lines = []
for l in open(src):
    v = l.split()
    if len(v) < 6: continue
    ln, br = int(v[0]), int(v[1]); pts = [(float(v[i]), float(v[i + 1])) for i in range(2, len(v) - 1, 2)]
    lines.append((ln, br, pts))
xs = [p[0] for q in lines for p in q[2]]; zs = [p[1] for q in lines for p in q[2]]
if len(sys.argv) > 6: x0, z0, x1, z1 = map(float, sys.argv[3:7])
else: x0, x1, z0, z1 = min(xs) - 50, max(xs) + 50, min(zs) - 50, max(zs) + 50
S = 1000; k = S / max(x1 - x0, z1 - z0)
img = Image.new('RGB', (int((x1 - x0) * k) + 1, int((z1 - z0) * k) + 1), (238, 238, 230))
import os
if os.environ.get('HM'):            # hillshade + 10 m contours of the save's heightmap under the route
    import numpy as np
    a = np.fromfile(os.environ['HM'], dtype=np.float32, offset=128).reshape(2048, 2048) * 1300 - 32
    xi = np.clip(((np.linspace(x0, x1, img.width) + 10000) / 20000 * 2048).astype(int), 0, 2047)
    zi = np.clip(((np.linspace(z1, z0, img.height) + 10000) / 20000 * 2048).astype(int), 0, 2047)
    h = a[np.ix_(zi, xi)]; gy, gx = np.gradient(a); shade = np.clip(0.75 - (gx - gy)[np.ix_(zi, xi)] / 12, 0.35, 1)
    base = np.clip(shade[..., None] * np.array([205, 205, 180]), 0, 255)
    c = np.floor(h / 10); edge = (np.diff(c, axis=0, prepend=c[:1]) != 0) | (np.diff(c, axis=1, prepend=c[:, :1]) != 0)
    base[edge] *= 0.75; base[h < 0.5] = (150, 180, 220)
    img = Image.fromarray(base.astype(np.uint8))
d = ImageDraw.Draw(img)
P = lambda x, z: ((x - x0) * k, (z1 - z) * k)
for g in range(int(x0 // 100) * 100, int(x1) + 1, 100 if not os.environ.get('HM') else 10 ** 6): d.line([P(g, z0), P(g, z1)], fill=(224, 224, 216))
for g in range(int(z0 // 100) * 100, int(z1) + 1, 100 if not os.environ.get('HM') else 10 ** 6): d.line([P(x0, g), P(x1, g)], fill=(224, 224, 216))
for ln, br, pts in lines:
    c = (60, 120, 230) if br else ((70, 70, 70) if ln == 1 else (170, 120, 60) if ln == 2 else (200, 40, 40))
    d.line([P(*p) for p in pts], fill=c, width=2)
img.save(out)
# heading change per 25 m on the main line
main = [p for ln, br, pts in lines if ln == 1 for p in pts]
res = [main[0]]
for p in main[1:]:
    if math.hypot(p[0] - res[-1][0], p[1] - res[-1][1]) >= 25: res.append(p)
bad = 0
for a, b, c in zip(res, res[1:], res[2:]):
    t = abs((math.degrees(math.atan2(c[1] - b[1], c[0] - b[0]) - math.atan2(b[1] - a[1], b[0] - a[0])) + 180) % 360 - 180)
    bad += t > 1.5
print(out, 'main samples', len(res), 'turns over 1.5 deg per 25 m:', bad)
