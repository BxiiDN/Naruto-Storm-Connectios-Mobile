#!/usr/bin/env python3
"""
Pemilih input untuk uji pipeline aset: membaca TOC CPK (tabel @UTF) dan menulis daftar entri.

PENTING: parser @UTF/TOC di sini adalah alat bantu milik proyek untuk MEMILIH input uji.
Ia tidak dihitung sebagai kode game yang direkompilasi. Yang diuji adalah fungsi game
(dekripsi Nucc, ukuran & dekompresi CRILAYLA) yang memproses byte entri apa adanya.

  cpk_select.py <root folder game> <mode: sample|full:<cpk>> > entries.tsv

Kolom: cpk_relatif  offset_absolut  FileSize  ExtractSize  path_di_arsip
"""
import struct
import sys


def utf(b):
    if b[:4] != b'@UTF':
        raise ValueError("bukan tabel @UTF (TOC terenkripsi?)")
    _, ro, so, do, tn, nc, rl, nr = struct.unpack('>IIIIIHHI', b[4:32])
    base = 8
    strs = b[base + so:base + do]

    def s(o):
        return strs[o:strs.index(b'\0', o)].decode('latin1')

    def rd(p, ty):
        f = {0: '>B', 1: '>b', 2: '>H', 3: '>h', 4: '>I', 5: '>i', 6: '>Q', 7: '>q', 8: '>f'}
        if ty in f:
            n = struct.calcsize(f[ty])
            return struct.unpack(f[ty], b[p:p + n])[0], p + n
        if ty == 0xA:
            return s(struct.unpack('>I', b[p:p + 4])[0]), p + 4
        if ty == 0xB:
            return struct.unpack('>II', b[p:p + 8]), p + 8
        raise ValueError(f"tipe kolom {ty}")

    cols, p = [], 32
    for _ in range(nc):
        fl = b[p]
        nm = s(struct.unpack('>I', b[p + 1:p + 5])[0])
        p += 5
        const = None
        if fl >> 4 == 3:
            const, p = rd(p, fl & 15)
        cols.append((nm, fl >> 4, fl & 15, const))
    rows = []
    for r in range(nr):
        p = base + ro + r * rl
        row = {}
        for nm, st, ty, const in cols:
            if st == 5:
                row[nm], p = rd(p, ty)
            elif st == 3:
                row[nm] = const
            else:
                row[nm] = None
        rows.append(row)
    return s(tn), rows


def toc(path):
    with open(path, 'rb') as f:
        _, hr = utf(f.read(0x800)[0x10:])
        hr = hr[0]
        off, size = hr['TocOffset'], hr['TocSize']
        if not off:
            return []
        f.seek(off)
        if f.read(4) != b'TOC ':
            raise ValueError("TOC tidak ditemukan")
        f.read(12)
        _, rows = utf(f.read(size))
    for r in rows:
        r['abs'] = off + r['FileOffset']
    return rows


CPKS = ['data/launch/dataRegion.cpk', 'data/launch/data1.cpk', 'data/launch/data3.cpk',
        'data/launch/platform1.cpk', 'data/launch/platform2.cpk', 'data/sim/data2.cpk']
MAX_EXTRACT = 16 << 20


def emit(cpk, r):
    name = f"{r['DirName']}/{r['FileName']}".replace('\t', ' ')
    print(f"{cpk}\t{r['abs']}\t{r['FileSize']}\t{r['ExtractSize']}\t{name}")


def main():
    root, mode = sys.argv[1], sys.argv[2]
    if mode.startswith('full:'):
        cpk = mode[5:]
        for r in toc(f"{root}/{cpk}"):
            if r['FileSize'] != r['ExtractSize'] and r['ExtractSize'] <= MAX_EXTRACT:
                emit(cpk, r)
        return
    for cpk in CPKS:
        rows = toc(f"{root}/{cpk}")
        comp = sorted((r for r in rows if r['FileSize'] != r['ExtractSize'] and r['ExtractSize'] <= MAX_EXTRACT),
                      key=lambda r: (r['ExtractSize'], r['abs']))
        plain = sorted((r for r in rows if r['FileSize'] == r['ExtractSize'] and 0 < r['FileSize'] <= MAX_EXTRACT),
                       key=lambda r: (r['FileSize'], r['abs']))
        pick = {}
        for r in comp[:5] + comp[-3:]:
            pick[r['abs']] = r
        if comp:
            step = max(1, len(comp) // 12)
            for r in comp[::step]:
                pick[r['abs']] = r
        for r in plain[:3] + plain[-1:] + plain[::max(1, len(plain) // 3)] if plain else []:
            pick[r['abs']] = r
        for a in sorted(pick):
            emit(cpk, pick[a])


if __name__ == '__main__':
    main()
