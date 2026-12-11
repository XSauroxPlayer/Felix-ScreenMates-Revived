"""Builds the game folder game/ from the original BRISCOLA.EXE (The Felix ScreenMates) and our winmm.dll.

Usage: python tools/build.py [--out <folder>] [--exe <path to BRISCOLA.EXE>]
Run build.bat first. The original exe is checked by its PE time stamp and size.
"""
import argparse
import hashlib
import shutil
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FELIX_TIMESTAMP = 0x37BD8616
FELIX_SIZE = 307200


def check_exe(path):
    d = path.read_bytes()
    pe = struct.unpack_from('<I', d, 0x3C)[0]
    stamp = struct.unpack_from('<I', d, pe + 8)[0]
    if len(d) != FELIX_SIZE or stamp != FELIX_TIMESTAMP:
        sys.exit(f'{path}: not the known BRISCOLA.EXE (size {len(d)}, time stamp 0x{stamp:08x})')
    return hashlib.sha256(d).hexdigest()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', default=str(ROOT / 'game'))
    ap.add_argument('--exe', default=str(ROOT / 'BRISCOLA.EXE'))
    a = ap.parse_args()
    exe, out = Path(a.exe), Path(a.out)
    dll = ROOT / 'wrapper' / 'build' / 'Release' / 'winmm.dll'
    for f in (exe, dll):
        if not f.is_file():
            sys.exit(f'missing {f}' + (' (run build.bat)' if f == dll else ''))
    sha = check_exe(exe)
    out.mkdir(parents=True, exist_ok=True)
    shutil.copy2(exe, out / 'BRISCOLA.EXE')
    shutil.copy2(dll, out / 'winmm.dll')
    ini = out / 'FelixScreenMates.ini'
    if not ini.exists():
        shutil.copy2(ROOT / 'FelixScreenMates.ini', ini)
    print(f'{out}: BRISCOLA.EXE (sha256 {sha[:16]}...), winmm.dll, FelixScreenMates.ini')


if __name__ == '__main__':
    main()
