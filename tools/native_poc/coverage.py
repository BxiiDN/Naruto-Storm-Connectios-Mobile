#!/usr/bin/env python3
"""
Cakupan lifter atas seluruh NSUNSC.exe: coba lift setiap fungsi .pdata (tanpa rekursi) dan
klasifikasikan alasan gagal. Juga menghitung call/jump tidak langsung dan call site per impor.

  coverage.py NSUNSC.exe out.json [proses]
"""
import collections
import json
import multiprocessing as mp
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import x64recomp as R  # noqa: E402
from capstone import Cs, CS_ARCH_X86, CS_MODE_64  # noqa: E402
from capstone import x86_const as X  # noqa: E402

IMG = None
MD = None


def init(path):
    global IMG, MD
    IMG = R.Image(path)
    MD = Cs(CS_ARCH_X86, CS_MODE_64)
    MD.detail = True


def primary_entries(img):
    """Entri .pdata yang bukan potongan (chained unwind info = bagian dari fungsi lain)."""
    ex = img.pe.OPTIONAL_HEADER.DATA_DIRECTORY[3]
    raw = img.pe.get_data(ex.VirtualAddress, ex.Size)
    out = []
    for b, e, u in struct.iter_unpack('<III', raw):
        flags = img.pe.get_data(u, 1)[0] >> 3
        if flags & 0x4:
            continue
        out.append(img.base + b)
    return sorted(set(out))


def classify(msg):
    m = re.match(r"(Instruksi tidak didukung): 0x[0-9a-f]+ (\S+)", msg)
    if m:
        return f"instruksi:{m.group(2)}"
    if "Lompatan tidak langsung" in msg:
        return "jump/call tidak langsung"
    if "membaca flag" in msg:
        return "flag tak dimodelkan"
    for key in ("Register tidak didukung", "Segment override", "Shift dengan register", "Kondisi", "high-byte",
                "imul 1-operand", "div hanya", "bt* hanya", "Base bukan", "Index bukan", "Lompatan mundur",
                "di luar .text", "Gagal decode", "ret imm"):
        if key in msg:
            return key
    return "lain: " + msg[:60]


def work(entry):
    R.KNOWN_ENTRIES.clear()
    R.KNOWN_ENTRIES.add(entry)
    res = {"entry": entry, "ok": False, "reason": None, "n": 0, "icall": 0, "ijmp": 0, "sse": 0, "imports": []}
    try:
        f = R.FuncLifter(IMG, entry, MD)
        try:
            f.discover()
        except R.LiftError as e:
            res["reason"] = classify(str(e))
            return res
        res["n"] = len(f.insns)
        for i in f.insns.values():
            if i.mnemonic == 'call':
                sl = f.iat_slot(i)
                if sl:
                    res["imports"].append(f"{sl[0]}!{sl[1]}")
                elif i.operands[0].type != X.X86_OP_IMM:
                    res["icall"] += 1
            if i.mnemonic == 'jmp' and i.operands and i.operands[0].type != X.X86_OP_IMM and not f.iat_slot(i):
                res["ijmp"] += 1
            if any(r.startswith('xmm') or r.startswith('ymm') for r in (MD.reg_name(o.reg) for o in i.operands if o.type == X.X86_OP_REG)):
                res["sse"] += 1
        if f.import_thunk:
            res["imports"].append(f"{f.import_thunk[0]}!{f.import_thunk[1]}")
        R.Emitter(f).lift()
        res["ok"] = True
    except R.LiftError as e:
        res["reason"] = classify(str(e))
    except Exception as e:  # capstone/heuristik: catat, jangan sembunyikan
        res["reason"] = "exception: " + type(e).__name__
    return res


def main():
    exe, out = sys.argv[1], sys.argv[2]
    procs = int(sys.argv[3]) if len(sys.argv) > 3 else 4
    init(exe)
    entries = primary_entries(IMG)
    print(f"{len(entries)} fungsi utama (.pdata tanpa chained)", flush=True)
    reasons, imports = collections.Counter(), collections.Counter()
    ok = n_ok = n_all = icall = ijmp = sse_funcs = 0
    results = []
    with mp.Pool(procs, initializer=init, initargs=(exe,)) as pool:
        for k, r in enumerate(pool.imap_unordered(work, entries, chunksize=256)):
            results.append(r)
            n_all += r["n"]
            if r["ok"]:
                ok += 1
                n_ok += r["n"]
            else:
                reasons[r["reason"]] += 1
            icall += r["icall"]
            ijmp += r["ijmp"]
            sse_funcs += 1 if r["sse"] else 0
            imports.update(r["imports"])
            if k % 10000 == 0:
                print(f"  {k}/{len(entries)}", flush=True)
    summary = {
        "functions": len(entries), "lifted_ok": ok, "insns_total": n_all, "insns_ok": n_ok,
        "indirect_calls": icall, "indirect_jumps": ijmp, "functions_with_sse": sse_funcs,
        "fail_reasons": reasons.most_common(), "import_call_sites": imports.most_common(),
    }
    json.dump({"summary": summary, "functions": results}, open(out, "w"))
    print(json.dumps({k: v for k, v in summary.items() if k not in ("import_call_sites",)}, indent=1)[:6000])


if __name__ == '__main__':
    main()
