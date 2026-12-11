# Checks the track between the carriageways in DistrictPlanner.route.txt: its distance to the main and the parallel line
# should be half the parallel distance each; prints the worst deviations (the jogs / waves of the middle track).
import sys, math
src = sys.argv[1] if len(sys.argv) > 1 else '../DistrictPlanner.route.txt'
L = {1: [], 2: [], 3: []}
for l in open(src):
    v = l.split()
    if len(v) < 6: continue
    L[int(v[0])].append([(float(v[i]), float(v[i + 1])) for i in range(2, len(v) - 1, 2)])
def poly(ps): return [p for q in ps for p in q]
def dist(p, a, b):
    dx, dz = b[0] - a[0], b[1] - a[1]; l2 = dx * dx + dz * dz
    t = 0 if l2 == 0 else max(0, min(1, ((p[0] - a[0]) * dx + (p[1] - a[1]) * dz) / l2)); return math.hypot(p[0] - a[0] - dx * t, p[1] - a[1] - dz * t)
def nearest(p, pl): return min(dist(p, a, b) for a, b in zip(pl, pl[1:]))
main, par, mid = poly(L[1]), poly(L[2]), poly(L[3])
if not mid or not par: print('no mid / parallel line'); sys.exit()
worst = 0; n = 0; D = None
for p in mid[::2]:
    dm, dp = nearest(p, main), nearest(p, par)
    if D is None: D = dm + dp
    worst = max(worst, abs(dm - dp)); n += 1
print(f'mid samples {n}, line distance ~{D:.1f} m, worst |d_main - d_parallel| = {worst:.2f} m (0 = exactly in the middle)')
