# usage: python tools/shape_draw.py DistrictPlanner.shapecheck.txt out.png x0 z0 x1 z1  - plan (red main, orange parallel) over the built track (blue dots)
import sys
from PIL import Image, ImageDraw
P = {1: [], 2: []}; B = []
for l in open(sys.argv[1]):
    t = l.split()
    if t[0] in ('P1', 'P2'): P[int(t[0][1])].append((float(t[2]), float(t[3])))
    elif t[0] == 'B': B.append((float(t[1]), float(t[2])))
x0, z0, x1, z1 = map(float, sys.argv[3:7]); W = 1400; sc = W / (x1 - x0); H = int((z1 - z0) * sc)
im = Image.new('RGB', (W, H), 'white'); d = ImageDraw.Draw(im)
f = lambda p: ((p[0] - x0) * sc, (p[1] - z0) * sc)
for x, z in B: d.ellipse([f((x, z))[0] - 3, f((x, z))[1] - 3, f((x, z))[0] + 3, f((x, z))[1] + 3], fill=(120, 160, 255))
for k, c in ((1, (220, 30, 30)), (2, (240, 150, 0))):
    for x, z in P[k]: d.ellipse([f((x, z))[0] - 1, f((x, z))[1] - 1, f((x, z))[0] + 1, f((x, z))[1] + 1], fill=c)
im.save(sys.argv[2])
