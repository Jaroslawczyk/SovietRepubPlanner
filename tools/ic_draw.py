# Renders DistrictPlanner.icpieces.txt (written by every ictest) to a PNG: roads grey, ramps yellow, ring orange,
# bridges blue, raised pieces darker; junction nodes (3+ piece ends in one point) red dots, counted in the title.
# usage: python tools/ic_draw.py [pieces.txt] [out.png]
import sys, math
from PIL import Image, ImageDraw
src = sys.argv[1] if len(sys.argv) > 1 else '../DistrictPlanner.icpieces.txt'
out = sys.argv[2] if len(sys.argv) > 2 else 'build/ic.png'
pieces = []
head = ''
for line in open(src):
    if line.startswith('#'): head = line[1:].strip(); continue
    v = line.split()
    if len(v) < 8: continue
    road, br = int(v[0]), int(v[1]); ha, hb = float(v[2]), float(v[3])
    pts = [(float(v[i]), float(v[i + 1])) for i in range(4, len(v) - 1, 2)]
    pieces.append((road, br, ha, hb, pts))
xs = [p[0] for q in pieces for p in q[4]]; zs = [p[1] for q in pieces for p in q[4]]
R = max(max(map(abs, xs)), max(map(abs, zs))) + 20
S = 900; k = S / (2 * R)
img = Image.new('RGB', (S, S + 30), (236, 236, 228)); d = ImageDraw.Draw(img)
P = lambda x, z: (S / 2 + x * k, S / 2 - z * k)
for g in range(-int(R // 50) * 50, int(R) + 1, 50):
    d.line([P(g, -R), P(g, R)], fill=(222, 222, 214)); d.line([P(-R, g), P(R, g)], fill=(222, 222, 214))
cols = {0: (110, 110, 110), 1: (90, 90, 140), 2: (225, 170, 30), 3: (230, 120, 30)}
for road, br, ha, hb, pts in pieces:
    c = (60, 120, 230) if br else cols.get(road, (0, 0, 0))
    if not br and max(ha, hb) > 0.5: c = tuple(int(x * 0.75) for x in c)
    d.line([P(*p) for p in pts], fill=c, width=max(2, int(9 * k)))
ends = {}
for road, br, ha, hb, pts in pieces:
    for e in (pts[0], pts[-1]): key = (round(e[0]), round(e[1])); ends[key] = ends.get(key, 0) + 1
nodes = [e for e, n in ends.items() if n >= 3]
for x, z in nodes: d.ellipse([P(x, z)[0] - 4, P(x, z)[1] - 4, P(x, z)[0] + 4, P(x, z)[1] + 4], fill=(220, 30, 30))
d.text((8, S + 8), f'{head}  pieces {len(pieces)}  junctions {len(nodes)}  grid 50 m  span {2 * R:.0f} m', fill=(0, 0, 0))
img.save(out); print(out, len(pieces), 'junctions', len(nodes))
