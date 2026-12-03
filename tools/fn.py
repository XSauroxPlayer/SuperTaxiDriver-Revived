"""Print functions of the Ghidra export: python tools/fn.py FUN_00401360 [more...]"""
import re, sys, pathlib
src = (pathlib.Path(__file__).parent.parent / 'decomp/STDriver/all.c').read_text(encoding='utf-8')
for f in sys.argv[1:]:
    if all(c in '0123456789abcdefABCDEF' for c in f): f = 'FUN_%08x' % int(f, 16)
    m = re.search(r'// ===== %s @.*?(?=\n// ===== |\Z)' % f, src, re.S)
    print(m.group(0) if m else f + ' not found')
