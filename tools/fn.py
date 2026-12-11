"""Print one or more functions from the Ghidra export: python tools/fn.py 409610 [4040a0 ...]"""
import re, sys
src = open('decomp/Briscola/all.c', encoding='utf-8').read()
parts = re.split(r'\n// ===== ', src)
for a in sys.argv[1:]:
    a = a.lower().removeprefix('0x').zfill(8)
    for p in parts:
        if p.split('\n', 1)[0].endswith('@ ' + a + ' ====='):
            print('// ===== ' + p)
