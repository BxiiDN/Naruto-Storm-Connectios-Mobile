#!/usr/bin/env python3
"""
Graf panggilan statis dari WinMain (0x1406110d0) lewat call/jmp langsung, dengan batas fungsi .pdata.
Call tidak langsung (vtable/COM/pointer fungsi) dicatat sebagai titik buta: targetnya tidak dapat
diketahui secara statis, jadi graf ini adalah BATAS BAWAH dari kode yang dijalankan saat inisialisasi.

  initgraph.py NSUNSC.exe coverage.json functions.csv out.json
"""
import bisect
import collections
import csv
import json
import struct
import sys
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import x64recomp as R  # noqa: E402
from capstone import Cs, CS_ARCH_X86, CS_MODE_64  # noqa: E402
from capstone import x86_const as X  # noqa: E402

WINMAIN = 0x1406110d0


def main():
    exe, cov, names_csv, out = sys.argv[1:5]
    img = R.Image(exe)
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    md.detail = True
    names = {}
    for row in csv.DictReader(open(names_csv)):
        names[img.base + int(row['rva'], 16)] = (row['name'], row['confidence'])
    covd = {r['entry']: r for r in json.load(open(cov))['functions']}
    starts = img.pdata_starts

    def frange(va):
        r = img.func_range(va)
        if r:
            return r
        # Leaf tanpa .pdata: berhenti di ret/jmp yang diikuti padding int3, atau di awal fungsi .pdata berikutnya.
        k = bisect.bisect_right(starts, va)
        limit = starts[k] if k < len(starts) else va + 0x1000
        limit = min(limit, va + 0x4000)
        code = img.code(va, limit - va)
        end = limit
        for i in md.disasm(code, va):
            if i.mnemonic in ('ret', 'jmp', 'int3'):
                nxt = i.address + i.size
                if i.mnemonic == 'int3' or code[nxt - va:nxt - va + 1] in (b'\xcc', b''):
                    end = nxt
                    break
        return (va, end)

    seen, order = {}, []
    q = collections.deque([(WINMAIN, 0, None)])
    while q:
        va, depth, parent = q.popleft()
        if va in seen:
            continue
        b, e = frange(va)
        code = img.code(b, e - b)
        info = {"va": va, "depth": depth, "parent": parent, "calls": [], "imports": [], "icall": 0, "ijmp": 0,
                "name": names.get(va, ("", ""))[0], "lift": None}
        thunk_first = next(md.disasm(code[:16], b), None)
        for i in md.disasm(code, b):
            if i.mnemonic not in ('call', 'jmp'):
                continue
            op = i.operands[0]
            if op.type == X.X86_OP_IMM:
                t = op.imm
                if i.mnemonic == 'jmp' and b <= t < e:
                    continue
                info["calls"].append(t)
            elif op.type == X.X86_OP_MEM and md.reg_name(op.mem.base) == 'rip' and op.mem.index == 0:
                slot = img.iat.get(i.address + i.size + op.mem.disp)
                if slot:
                    info["imports"].append(f"{slot[0]}!{slot[1]}")
                elif i.mnemonic == 'call':
                    info["icall"] += 1
                else:
                    info["ijmp"] += 1
            else:
                if i.mnemonic == 'call':
                    info["icall"] += 1
                else:
                    info["ijmp"] += 1
        c = covd.get(va)
        info["lift"] = "ok" if c and c["ok"] else (c["reason"] if c else "bukan entri .pdata (leaf/thunk)")
        seen[va] = info
        order.append(va)
        for t in info["calls"]:
            if img.in_text(t) and t not in seen:
                q.append((t, depth + 1, va))
    imports = collections.Counter(imp for v in seen.values() for imp in v["imports"])
    by_dll = collections.Counter(imp.split('!')[0] for imp in imports.elements())
    lift = collections.Counter(("ok" if v["lift"] == "ok" else v["lift"]) for v in seen.values())
    summary = {
        "reachable_functions": len(seen),
        "max_depth": max(v["depth"] for v in seen.values()),
        "indirect_call_sites": sum(v["icall"] for v in seen.values()),
        "indirect_jump_sites": sum(v["ijmp"] for v in seen.values()),
        "functions_with_indirect_calls": sum(1 for v in seen.values() if v["icall"]),
        "distinct_imports": len(imports),
        "import_call_sites_by_dll": by_dll.most_common(),
        "lift_status": lift.most_common(25),
    }
    json.dump({"summary": summary, "imports": imports.most_common(), "functions": list(seen.values())}, open(out, 'w'))
    print(json.dumps(summary, indent=1))
    print("WinMain memanggil langsung:")
    for t in seen[WINMAIN]["calls"]:
        print(f"  {t:#x} {names.get(t, ('?', ''))[0]} [{seen.get(t, {}).get('lift')}]")


if __name__ == '__main__':
    main()
