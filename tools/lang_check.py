# Checks tools/lang/<code>.json against tools/lang/strings.json: every key present, the same printf
# specifiers in the same order, the same "##id" suffix, the same number of \n escapes, no bare quotes.
# usage: python tools/lang_check.py pl de ...   (no args = all files)
import json, re, sys, os
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
src = json.load(open('tools/lang/strings.json', encoding='utf-8'))
SPEC = re.compile(r'%[-+ #0]*\d*(?:\.\d+)?[a-zA-Z%]')
codes = sys.argv[1:] or [f[:-5] for f in os.listdir('tools/lang') if re.fullmatch(r'[a-z]{2}\.json', f)]
bad_total = 0
for c in codes:
    tr = json.load(open(f'tools/lang/{c}.json', encoding='utf-8'))
    bad = []
    for e in src:
        k = e['ru']
        if k not in tr or not isinstance(tr[k], str) or not tr[k].strip(): bad.append(('missing', k)); continue
        t = tr[k]
        if SPEC.findall(t) != SPEC.findall(k): bad.append(('format', k, t))
        if ('##' in k) != ('##' in t) or ('##' in k and k[k.index('##'):] != t[t.index('##'):]): bad.append(('##id', k, t))
        if k.count('\\n') != t.count('\\n'): bad.append(('\\n count', k, t))
        if re.search(r'(?<!\\)"', t) or t.endswith('\\') and not t.endswith('\\\\'): bad.append(('quote/backslash', k, t))
        if '\n' in t: bad.append(('real newline (write \\n)', k, t))
    extra = set(tr) - {e['ru'] for e in src}
    print(f'{c}: {len(tr)} entries, {len(bad)} problems, {len(extra)} unknown keys')
    for b in bad[:40]: print('  ', b)
    bad_total += len(bad)
sys.exit(1 if bad_total else 0)
