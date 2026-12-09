#!/usr/bin/env python3
"""Akar rekompilasi untuk startup CRT NSUNSC.exe (sha256 cecf0405...): entry, callback TLS, __xi, dan N
pertama dari __xc. Batas tabel diambil dari kode startup (lea rcx/rdx sebelum _initterm_e/_initterm di
0x141442523 / 0x141442544) dan dicek ulang di sini."""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import x64recomp as R
exe, n = sys.argv[1], int(sys.argv[2])
img = R.Image(exe)
assert img.sha256.startswith('cecf0405'), 'build berbeda'
q = lambda a: img.u32(a) | img.u32(a + 4) << 32
XI = (0x141760B60, 0x141760B80); XC = (0x1417364F8, 0x141760B48); TLS = 0x141760B90
out = ['0x1414426cc  # entry']
a = TLS
while q(a):
    out.append(f'{q(a):#x}  # callback TLS'); a += 8
out += [f'{q(a):#x}  # __xi' for a in range(*XI, 8) if q(a)]
xc = [q(a) for a in range(*XC, 8) if q(a)]
out += [f'{v:#x}  # __xc[{i}]' for i, v in enumerate(xc[:n])]
print('\n'.join(out))
print(f'# __xc total {len(xc)}', file=sys.stderr)
