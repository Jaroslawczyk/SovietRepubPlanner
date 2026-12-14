# usage: python tools/suite_report.py <DistrictPlanner.log>  - final state per piece (last attempt) by kind: plain / bridge / tunnel
import re, sys, collections
last = {}
pat = re.compile(r"instant build: road piece '(\w+)' type (\d+) sub \d+, (-?\d+) (-?\d+) .*?\) -> (-?\d+) (-?\d+) .*?: (BUILT|refused)")
for l in open(sys.argv[1], encoding='utf-8', errors='ignore'):
    m = pat.search(l)
    if m: last[(m.group(3), m.group(4), m.group(5), m.group(6))] = (int(m.group(2)), m.group(7), m.group(1))
c = collections.defaultdict(lambda: [0, 0])
for ty, r, name in last.values():
    k = 'tunnel' if ty == 20 else 'bridge' if ty == 10 else 'plain'
    c[k][0 if r == 'BUILT' else 1] += 1
print(' '.join(f"{k} {v[0]}/{v[0]+v[1]}" for k, v in sorted(c.items())) or 'nothing built')
bad = [(k, v) for k, v in last.items() if v[1] != 'BUILT']
for k, v in bad[:12]: print('  refused', v[2], k)
