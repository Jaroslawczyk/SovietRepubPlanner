# usage: python tools/re_dis.py <exe> <start rva hex> <length hex>  - disassembly of a stretch of .text
import sys, pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_64
pe = pefile.PE(sys.argv[1], fast_load=True); data = open(sys.argv[1], 'rb').read()
rva = int(sys.argv[2], 16); n = int(sys.argv[3], 16)
sec = [s for s in pe.sections if s.VirtualAddress <= rva < s.VirtualAddress + s.Misc_VirtualSize][0]
off = sec.PointerToRawData + rva - sec.VirtualAddress
md = Cs(CS_ARCH_X86, CS_MODE_64)
for i in md.disasm(data[off:off + n], rva):
    print(f"{i.address:#x}: {i.mnemonic} {i.op_str}")
