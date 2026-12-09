#!/usr/bin/env python3
"""Perluas satu akar yang ditemukan saat build: jika alamatnya muncul sebagai slot pointer kode (relokasi DIR64)
di data, ambil seluruh deretan slot pointer kode yang berurutan di sekitarnya (vtable/tabel fungsi). Hanya
alamat yang benar-benar awal fungsi yang dikeluarkan; ini tetap rekompilasi statis."""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import x64recomp as R
exe, t = sys.argv[1], int(sys.argv[2], 16)
img = R.Image(exe)
out = set()
for sl, v in img.code_ptr_slots.items():
    if v != t:
        continue
    # vtable kelas-kelas sejenis biasanya bersebelahan di .rdata (dipisah pointer RTTI): ambil slot kode
    # dalam jendela +-W byte di sekitar slot.
    W = int(os.environ.get('EXPAND_WINDOW', '1024'))
    for a in range(sl - W, sl + W, 8):
        v = img.code_ptr_slots.get(a)
        if v is not None and v != t and img.is_entry(v):
            out.add(v)
for v in sorted(out):
    print(f'{v:#x}  # tabel dari {t:#x}')
