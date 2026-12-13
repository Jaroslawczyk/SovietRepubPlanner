# usage: python tools/re_refs.py <exe> <string> ...  - code that loads the address of each string (rip-relative lea / mov), with the function start from .pdata
import sys, re, struct, pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_64
pe = pefile.PE(sys.argv[1], fast_load=True); pe.parse_data_directories([3])
data = open(sys.argv[1], 'rb').read(); base = pe.OPTIONAL_HEADER.ImageBase
def rva_of(off):
    for s in pe.sections:
        if s.PointerToRawData <= off < s.PointerToRawData + s.SizeOfRawData: return s.VirtualAddress + off - s.PointerToRawData
funcs = sorted((e.struct.BeginAddress, e.struct.EndAddress) for e in pe.DIRECTORY_ENTRY_EXCEPTION)
import bisect
starts = [f[0] for f in funcs]
def func_of(rva):
    i = bisect.bisect_right(starts, rva) - 1
    return funcs[i] if i >= 0 and funcs[i][0] <= rva < funcs[i][1] else (None, None)
targets = {}
for s in sys.argv[2:]:
    for m in re.finditer(re.escape(s.encode()), data):
        targets.setdefault(rva_of(m.start()), []).append(s)
text = [s for s in pe.sections if s.Name.startswith(b'.text')][0]
code = data[text.PointerToRawData:text.PointerToRawData + text.SizeOfRawData]; tb = text.VirtualAddress
# scan for rip-relative displacements pointing at the strings: 48 8d xx disp32 / 4c 8d ...
for rva, names in sorted(targets.items()):
    hits = []
    for i in range(len(code) - 7):
        if code[i] in (0x48, 0x4c) and code[i + 1] in (0x8d, 0x8b) and (code[i + 2] & 0xc7) == 0x05:
            d = struct.unpack_from('<i', code, i + 3)[0]
            if tb + i + 7 + d == rva: hits.append(tb + i)
    for h in hits:
        f = func_of(h)
        print(f"{names[0]} @rva {rva:#x}: code {h:#x} in function {f[0]:#x}" if f[0] else f"{names[0]} @rva {rva:#x}: code {h:#x} (no function)")
