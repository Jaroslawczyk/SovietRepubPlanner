"""Draws build/park_1..9.txt (written by park_test.exe) into build/parks.png, a 3 x 3 sheet: footpaths light,
links orange, decorations grey (fountains blue, pitches brown, ferris wheel red), trees green, the street south."""
import glob, re
from PIL import Image, ImageDraw
files = sorted([f for f in glob.glob('park_*.txt') if re.fullmatch(r'park_\d+\.txt', f)], key=lambda f: int(re.findall(r'\d+', f)[0]))
k, pad = 3.0, 30
sheets = []
for fn in files:
    L = [l.split() for l in open(fn, encoding='utf-8')]
    W, H = float(L[0][2]), float(L[0][3])
    img = Image.new('RGB', (int(W * k) + 2 * pad, int(H * k) + 2 * pad + 20), (118, 150, 88))
    d = ImageDraw.Draw(img)
    P = lambda u, v: (pad + u * k, pad + 20 + (H - v) * k)
    d.rectangle([P(0, H), P(W, 0)], outline=(60, 110, 50), width=2)
    d.line([P(-20, -12), P(W + 20, -12)], fill=(70, 70, 70), width=int(8 * k))
    for l in L:
        if l[0] == 'T':
            x, y = P(float(l[1]), float(l[2])); r = 2.2 * k
            col = [(40, 110, 40), (40, 110, 40), (30, 90, 30), (20, 70, 45), (20, 70, 45), (70, 130, 50), (70, 130, 50)][int(l[3])]
            d.ellipse([x - r, y - r, x + r, y + r], fill=col)
    for l in L:
        if l[0] in 'PL':
            u1, v1, u2, v2 = map(float, l[1:5])
            d.line([P(u1, v1), P(u2, v2)], fill=(230, 205, 150) if l[0] == 'P' else (255, 160, 50), width=int(2.5 * k))
    for l in L:
        if l[0] == 'I':
            u, v, w, h = map(float, l[2:6]); t = l[1]
            col = (80, 150, 230) if t.startswith('fountain') else (150, 100, 60) if t.startswith('playground') else (220, 60, 60) if 'ferris' in t else (205, 205, 205)
            d.rectangle([P(u - w / 2, v + h / 2), P(u + w / 2, v - h / 2)], fill=col, outline=(30, 30, 30))
    n = {c: sum(1 for l in L if l[0] == c) for c in 'PLIT'}
    d.text((pad, 6), '%s  %s   paths %d links %d items %d trees %d' % (L[0][1], L[0][4], n['P'], n['L'], n['I'], n['T']), fill=(255, 255, 255))
    sheets.append(img)
cw, ch = max(s.width for s in sheets), max(s.height for s in sheets)
out = Image.new('RGB', (cw * 3, ch * ((len(sheets) + 2) // 3)), (40, 40, 40))
for i, s in enumerate(sheets): out.paste(s, ((i % 3) * cw, (i // 3) * ch))
out.save('parks.png')
print('parks.png', out.size)
