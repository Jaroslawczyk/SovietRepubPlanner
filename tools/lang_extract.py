# Collects every UI string of the mod for translation.
#   tools/lang/strings.json : [{"ru": ..., "en": ...}]  - all Cyrillic literals of src/ and T("...") args,
#                             English from src/i18n.cpp (old table) or from an existing strings.json
#   tools/lang/names_en.json: English game names (buildings, vehicles, countries, resources) that the
#                             game has no Arabic file for - translated into tools/lang/names_ar.json
# Keys are the C source spelling of the literal (escapes kept), so they match the code byte for byte.
import re, glob, json, os, struct, sys
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.chdir(root)
LIT = r'"(?:[^"\\\n]|\\.)*"'

old = {}
p = 'tools/lang/strings.json'
if os.path.exists(p):
    for e in json.load(open(p, encoding='utf-8')): old[e['ru']] = e.get('en', '')
src = open('src/i18n_old.cpp' if os.path.exists('src/i18n_old.cpp') else 'src/i18n.cpp', encoding='utf-8').read()
for m in re.finditer(r'^    \{ (' + LIT + r'), (' + LIT + r') \},$', src, re.M):
    old.setdefault(m.group(1)[1:-1], m.group(2)[1:-1])

NOT_UI = {'Language / Язык'}   # the language combo label: the same in every language
keys = []
seen = set()
for f in sorted(glob.glob('src/*.cpp') + glob.glob('src/*.inl') + glob.glob('src/*.h')):
    if os.path.basename(f).startswith(('i18n', 'lang_')): continue
    t = open(f, encoding='utf-8').read()
    t = re.sub(r'//[^\n]*', '', t)
    found = [m.group(0)[1:-1] for m in re.finditer(LIT, t) if re.search('[А-Яа-яЁё]', m.group(0))]
    found += [m.group(1)[1:-1] for m in re.finditer(r'\bT\((' + LIT + r')\)', t)]
    for s in found:
        if s in NOT_UI: continue
        if s not in seen: seen.add(s); keys.append(s)
out = [{'ru': k, 'en': old.get(k, '')} for k in keys]
os.makedirs('tools/lang', exist_ok=True)
json.dump(out, open(p, 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
print('strings', len(out), 'without English', sum(1 for e in out if not e['en']))

# game names used by the mod
def btf(path):
    d = open(path, 'rb').read(); n = struct.unpack('>I', d[:4])[0]; text = 12 + n * 10; r = {}
    for i in range(n):
        e = 12 + i * 10; sid, off = struct.unpack('>II', d[e:e + 8]); ln = d[e + 8] << 8 | d[e + 9]
        r[sid] = d[text + off * 2:text + off * 2 + ln * 2].decode('utf-16-be', 'replace')
    return r
media = os.path.join(root, '..', 'media_soviet')
en = btf(os.path.join(media, 'sovietEnglish.btf'))
ids = set()
for dp, dn, fn in os.walk(media):
    for n in fn:
        if not n.lower().endswith('.ini'): continue
        try: t = open(os.path.join(dp, n), encoding='latin-1').read()
        except OSError: continue
        for m in re.finditer(r'^\s*\$(NAME|COUNTRY)\s+(\d+)', t, re.M): ids.add(int(m.group(2)))
names = sorted({en[i].strip() for i in ids if i in en and en[i].strip()})
json.dump(names, open('tools/lang/names_en.json', 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
print('names', len(names))
