#!/usr/bin/env python3
"""
Rekompilator statis mini x86-64 (PE) -> C portabel, untuk bukti konsep jalur native.

Ruang lingkup sengaja sempit: hanya subset instruksi yang dipakai fungsi target.
Instruksi, operand, atau pembacaan flag yang tidak dimodelkan menghentikan generator
dengan error; tidak ada stub atau "anggap berhasil".

Pemakaian:
  x64recomp.py NSUNSC.exe out.c 0x140eba300 0x14132d1f0 ...
Fungsi yang dipanggil oleh fungsi target ikut dilift secara rekursif.
"""
import sys
import hashlib
import pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_64
from capstone import x86_const as X

EXPECTED_SHA256 = "cecf0405b5ac00b9b9c95e8ff594bde5f8543413b6308f74991c701218b20d1e"


class LiftError(Exception):
    pass


REG64 = {
    'rax': 0, 'rcx': 1, 'rdx': 2, 'rbx': 3, 'rsp': 4, 'rbp': 5, 'rsi': 6, 'rdi': 7,
    'r8': 8, 'r9': 9, 'r10': 10, 'r11': 11, 'r12': 12, 'r13': 13, 'r14': 14, 'r15': 15,
}
SUB = {}
for n, i in REG64.items():
    SUB[n] = (i, 64)
for n, i in [('eax', 0), ('ecx', 1), ('edx', 2), ('ebx', 3), ('esp', 4), ('ebp', 5), ('esi', 6), ('edi', 7)]:
    SUB[n] = (i, 32)
for k in range(8, 16):
    SUB[f'r{k}d'] = (k, 32)
    SUB[f'r{k}w'] = (k, 16)
    SUB[f'r{k}b'] = (k, 8)
for n, i in [('ax', 0), ('cx', 1), ('dx', 2), ('bx', 3), ('sp', 4), ('bp', 5), ('si', 6), ('di', 7)]:
    SUB[n] = (i, 16)
for n, i in [('al', 0), ('cl', 1), ('dl', 2), ('bl', 3), ('spl', 4), ('bpl', 5), ('sil', 6), ('dil', 7)]:
    SUB[n] = (i, 8)

CTYPE = {8: 'uint8_t', 16: 'uint16_t', 32: 'uint32_t', 64: 'uint64_t'}
STYPE = {8: 'int8_t', 16: 'int16_t', 32: 'int32_t', 64: 'int64_t'}
MASK = {8: '0xFFull', 16: '0xFFFFull', 32: '0xFFFFFFFFull', 64: '0xFFFFFFFFFFFFFFFFull'}


class Image:
    def __init__(self, path):
        data = open(path, 'rb').read()
        h = hashlib.sha256(data).hexdigest()
        if h != EXPECTED_SHA256:
            raise LiftError(f"SHA-256 {h} bukan build yang dianalisis ({EXPECTED_SHA256})")
        self.pe = pefile.PE(data=data, fast_load=True)
        self.base = self.pe.OPTIONAL_HEADER.ImageBase
        self.text = next(s for s in self.pe.sections if s.Name.startswith(b'.text'))

    def code(self, va, n=16):
        return self.pe.get_data(va - self.base, n)

    def in_text(self, va):
        rva = va - self.base
        return self.text.VirtualAddress <= rva < self.text.VirtualAddress + self.text.Misc_VirtualSize


class FuncLifter:
    """Lift satu fungsi: penelusuran rekursif, berhenti di ret / jmp keluar (tail call)."""

    def __init__(self, img, entry, md):
        self.img, self.entry, self.md = img, entry, md
        self.insns = {}
        self.callees = set()
        self.labels = set()

    def disasm_at(self, va):
        insn = next(self.md.disasm(self.img.code(va, 16), va), None)
        if insn is None:
            raise LiftError(f"Gagal decode di {va:#x}")
        return insn

    def discover(self):
        work = [self.entry]
        while work:
            va = work.pop()
            while va not in self.insns:
                if not self.img.in_text(va):
                    raise LiftError(f"Alamat {va:#x} di luar .text")
                i = self.disasm_at(va)
                self.insns[va] = i
                m = i.mnemonic
                if m == 'ret' or m == 'int3':
                    break
                if m == 'jmp':
                    t = self.imm_target(i)
                    if self.is_internal_jump(t):
                        self.labels.add(t)
                        work.append(t)
                    else:
                        self.callees.add(t)
                    break
                if m.startswith('j'):
                    t = self.imm_target(i)
                    self.labels.add(t)
                    work.append(t)
                if m == 'call':
                    self.callees.add(self.imm_target(i))
                va = i.address + i.size

    def is_internal_jump(self, t):
        # Lompatan ke dalam rentang yang sudah/akan ditelusuri; heuristik konservatif:
        # target sebelum entry atau jauh (>64 KiB) dianggap tail call ke fungsi lain.
        return self.entry <= t < self.entry + 0x10000 and t not in KNOWN_ENTRIES

    def imm_target(self, i):
        if len(i.operands) != 1 or i.operands[0].type != X.X86_OP_IMM:
            raise LiftError(f"Lompatan tidak langsung tidak didukung: {i.address:#x} {i.mnemonic} {i.op_str}")
        return i.operands[0].imm & 0xFFFFFFFFFFFFFFFF


KNOWN_ENTRIES = set()


class Emitter:
    def __init__(self, f: FuncLifter):
        self.f = f
        self.out = []
        self.flags_valid = False  # apakah flag dari instruksi sebelumnya dapat dibaca

    def reg_name(self, cs_reg):
        n = self.f.md.reg_name(cs_reg)
        if n not in SUB:
            raise LiftError(f"Register tidak didukung: {n}")
        return SUB[n]

    def addr(self, i, op):
        m = op.mem
        if m.segment != 0:
            raise LiftError(f"Segment override tidak didukung di {i.address:#x}")
        parts = []
        if m.base != 0:
            bn = self.f.md.reg_name(m.base)
            if bn == 'rip':
                return f"0x{(i.address + i.size + m.disp) & 0xFFFFFFFFFFFFFFFF:x}ull"
            idx, w = self.reg_name(m.base)
            if w != 64:
                raise LiftError("Base bukan 64-bit")
            parts.append(f"c->r[{idx}]")
        if m.index != 0:
            idx, w = self.reg_name(m.index)
            if w != 64:
                raise LiftError("Index bukan 64-bit")
            parts.append(f"c->r[{idx}]*{m.scale}ull")
        parts.append(f"(uint64_t)(int64_t){m.disp}")
        return "(" + " + ".join(parts) + ")"

    def get(self, i, op, width=None):
        w = width or op.size * 8
        if op.type == X.X86_OP_REG:
            idx, rw = self.reg_name(op.reg)
            if rw == 8 and self.f.md.reg_name(op.reg) in ('ah', 'bh', 'ch', 'dh'):
                raise LiftError("Register high-byte tidak didukung")
            return f"(({CTYPE[rw]})c->r[{idx}])"
        if op.type == X.X86_OP_IMM:
            return f"(({CTYPE[w]})0x{op.imm & int(MASK[w][:-3], 16):x}ull)"
        if op.type == X.X86_OP_MEM:
            return f"rd{op.size * 8}(c, {self.addr(i, op)})"
        raise LiftError("Operand tidak dikenal")

    def put(self, i, op, val):
        if op.type == X.X86_OP_REG:
            idx, w = self.reg_name(op.reg)
            if w == 64:
                return f"c->r[{idx}] = (uint64_t)({val});"
            if w == 32:
                return f"c->r[{idx}] = (uint64_t)(uint32_t)({val});"
            return f"c->r[{idx}] = (c->r[{idx}] & ~{MASK[w]}) | ((uint64_t)({CTYPE[w]})({val}));"
        if op.type == X.X86_OP_MEM:
            return f"wr{op.size * 8}(c, {self.addr(i, op)}, ({CTYPE[op.size * 8]})({val}));"
        raise LiftError("Tujuan tidak valid")

    def flags_logic(self, w, res):
        self.flags_valid = True
        return (f"{{ {CTYPE[w]} _r = {res}; c->zf = _r == 0; c->sf = ({STYPE[w]})_r < 0; "
                f"c->cf = 0; c->of = 0; }}")

    def flags_sub(self, w, a, b, store=None):
        self.flags_valid = True
        s = (f"{{ {CTYPE[w]} _a = {a}, _b = {b}, _r = ({CTYPE[w]})(_a - _b); "
             f"c->zf = _r == 0; c->sf = ({STYPE[w]})_r < 0; c->cf = _a < _b; "
             f"c->of = ((({STYPE[w]})((_a ^ _b) & (_a ^ _r))) < 0);")
        if store:
            s += " " + store("_r")
        return s + " }"

    def flags_add(self, w, a, b, store=None):
        self.flags_valid = True
        s = (f"{{ {CTYPE[w]} _a = {a}, _b = {b}, _r = ({CTYPE[w]})(_a + _b); "
             f"c->zf = _r == 0; c->sf = ({STYPE[w]})_r < 0; c->cf = _r < _a; "
             f"c->of = ((({STYPE[w]})(~(_a ^ _b) & (_a ^ _r))) < 0);")
        if store:
            s += " " + store("_r")
        return s + " }"

    def need_flags(self, i):
        if not self.flags_valid:
            raise LiftError(f"{i.address:#x} {i.mnemonic}: membaca flag yang tidak dimodelkan")

    COND = {
        'je': 'c->zf', 'jne': '!c->zf', 'jl': 'c->sf != c->of', 'jge': 'c->sf == c->of',
        'jle': 'c->zf || c->sf != c->of', 'jg': '!c->zf && c->sf == c->of',
        'jb': 'c->cf', 'jae': '!c->cf', 'jbe': 'c->cf || c->zf', 'ja': '!c->cf && !c->zf',
        'js': 'c->sf', 'jns': '!c->sf',
    }

    def lift(self):
        f = self.f
        o = self.out
        o.append(f"static void f_{f.entry:x}(cpu_t *c) {{")
        order = sorted(f.insns)
        for idx, va in enumerate(order):
            i = f.insns[va]
            if va in f.labels:
                o.append(f"L_{va:x}:;")
                self.flags_valid = True if self.flags_valid_at_label(va) else False
            m, ops = i.mnemonic, i.operands
            o.append(f"  /* {va:#x}: {m} {i.op_str} */")
            line = self.one(i, m, ops)
            if line:
                o.append("  " + line)
            nxt = order[idx + 1] if idx + 1 < len(order) else None
            falls = m not in ('ret', 'jmp', 'int3')
            if falls and nxt != va + i.size:
                o.append(f"  goto L_{va + i.size:x};")
                f.labels.add(va + i.size)
        o.append("}")
        return "\n".join(o)

    def flags_valid_at_label(self, va):
        # Konservatif: flag tidak dibawa melewati label (semua target lompatan di fungsi
        # target diawali instruksi yang menulis flag sebelum membacanya; kalau tidak, need_flags gagal).
        return False

    def one(self, i, m, ops):
        w = ops[0].size * 8 if ops else 0
        if m == 'nop' or m == 'int3':
            return "" if m == 'nop' else 'trap("int3");'
        if m == 'mov':
            self.flags_valid = self.flags_valid
            return self.put(i, ops[0], self.get(i, ops[1], w))
        if m == 'movzx':
            return self.put(i, ops[0], f"(uint64_t){self.get(i, ops[1])}")
        if m == 'movsxd' or m == 'movsx':
            sw = ops[1].size * 8
            return self.put(i, ops[0], f"(uint64_t)(int64_t)({STYPE[sw]}){self.get(i, ops[1])}")
        if m == 'lea':
            return self.put(i, ops[0], self.addr(i, ops[1]))
        if m in ('xor', 'and', 'or'):
            sym = {'xor': '^', 'and': '&', 'or': '|'}[m]
            res = f"({CTYPE[w]})({self.get(i, ops[0])} {sym} {self.get(i, ops[1], w)})"
            if ops[0].type == X.X86_OP_REG and ops[1].type == X.X86_OP_REG and ops[0].reg == ops[1].reg and m == 'xor':
                res = f"({CTYPE[w]})0"
            return f"{{ {CTYPE[w]} _v = {res}; {self.put(i, ops[0], '_v')} }} " + self.flags_logic(w, f"({CTYPE[w]})({self.get(i, ops[0])})")
        if m == 'test':
            return self.flags_logic(w, f"({CTYPE[w]})({self.get(i, ops[0])} & {self.get(i, ops[1], w)})")
        if m == 'cmp':
            return self.flags_sub(w, self.get(i, ops[0]), self.get(i, ops[1], w))
        if m == 'sub':
            return self.flags_sub(w, self.get(i, ops[0]), self.get(i, ops[1], w), lambda r: self.put(i, ops[0], r))
        if m == 'add':
            return self.flags_add(w, self.get(i, ops[0]), self.get(i, ops[1], w), lambda r: self.put(i, ops[0], r))
        if m in ('inc', 'dec'):
            # inc/dec tidak mengubah CF
            sym = '+' if m == 'inc' else '-'
            self.flags_valid = True
            a = self.get(i, ops[0])
            ofc = f"(_r == ({CTYPE[w]})(1ull << {w - 1}))" if m == 'inc' else f"(_a == ({CTYPE[w]})(1ull << {w - 1}))"
            return (f"{{ {CTYPE[w]} _a = {a}, _r = ({CTYPE[w]})(_a {sym} 1); c->zf = _r == 0; "
                    f"c->sf = ({STYPE[w]})_r < 0; c->of = {ofc}; {self.put(i, ops[0], '_r')} }}")
        if m in ('shr', 'shl', 'sar'):
            cnt = ops[1].imm if len(ops) == 2 else 1
            if len(ops) == 2 and ops[1].type != X.X86_OP_IMM:
                raise LiftError("Shift dengan CL tidak didukung")
            cnt &= 0x3F if w == 64 else 0x1F
            self.flags_valid = False
            if cnt == 0:
                return ""
            a = self.get(i, ops[0])
            if m == 'shr':
                e = f"({CTYPE[w]})({a} >> {cnt})"
            elif m == 'shl':
                e = f"({CTYPE[w]})({a} << {cnt})"
            else:
                e = f"({CTYPE[w]})(({STYPE[w]}){a} >> {cnt})"
            return self.put(i, ops[0], e)
        if m in ('btr', 'bts', 'btc'):
            if ops[1].type != X.X86_OP_IMM or ops[0].type != X.X86_OP_REG:
                raise LiftError("bt* hanya reg,imm")
            b = ops[1].imm & (w - 1)
            a = self.get(i, ops[0])
            op = {'btr': f"& ~(({CTYPE[w]})1 << {b})", 'bts': f"| (({CTYPE[w]})1 << {b})", 'btc': f"^ (({CTYPE[w]})1 << {b})"}[m]
            self.flags_valid = False
            return f"c->cf = ({a} >> {b}) & 1; " + self.put(i, ops[0], f"({CTYPE[w]})({a} {op})")
        if m == 'imul':
            self.flags_valid = False
            if len(ops) == 3:
                e = f"({CTYPE[w]})(({CTYPE[w]}){self.get(i, ops[1])} * ({CTYPE[w]}){self.get(i, ops[2], w)})"
            elif len(ops) == 2:
                e = f"({CTYPE[w]})(({CTYPE[w]}){self.get(i, ops[0])} * ({CTYPE[w]}){self.get(i, ops[1], w)})"
            else:
                raise LiftError("imul 1-operand tidak didukung")
            return self.put(i, ops[0], e)
        if m.startswith('cmov'):
            cc = 'j' + m[4:]
            if cc not in self.COND:
                raise LiftError(f"Kondisi {m} tidak didukung")
            self.need_flags(i)
            src = self.get(i, ops[1])
            # cmov 32-bit selalu meng-zero-extend tujuan, termasuk saat kondisi salah.
            return f"if ({self.COND[cc]}) {{ {self.put(i, ops[0], src)} }} else {{ {self.put(i, ops[0], self.get(i, ops[0]))} }}"
        if m == 'div':
            if w not in (32, 64):
                raise LiftError("div hanya 32/64-bit")
            self.flags_valid = False
            T, W2 = CTYPE[w], ('unsigned __int128' if w == 64 else 'uint64_t')
            return (f"{{ {T} _d = {self.get(i, ops[0])}; if (_d == 0) trap(\"#DE div 0\"); "
                    f"{W2} _n = (({W2})({T})c->r[2] << {w}) | ({T})c->r[0]; {W2} _q = _n / _d; "
                    f"if (_q >> {w}) trap(\"#DE overflow\"); "
                    f"c->r[0] = (uint64_t)({T})_q; c->r[2] = (uint64_t)({T})(_n % _d); }}")
        if m == 'push':
            return f"c->r[4] -= 8; wr64(c, c->r[4], {self.get(i, ops[0], 64)});"
        if m == 'pop':
            return f"{{ uint64_t _v = rd64(c, c->r[4]); c->r[4] += 8; {self.put(i, ops[0], '_v')} }}"
        if m == 'call':
            t = self.f.imm_target(i)
            return f"c->r[4] -= 8; wr64(c, c->r[4], 0x{i.address + i.size:x}ull); f_{t:x}(c);"
        if m == 'ret':
            if ops:
                raise LiftError("ret imm tidak didukung")
            return "c->r[4] += 8; return;"
        if m == 'jmp':
            t = self.f.imm_target(i)
            if t in self.f.labels:
                return f"goto L_{t:x};"
            # tail call: fungsi lain mengembalikan ke pemanggil kita
            return f"f_{t:x}(c); return;"
        if m in self.COND:
            self.need_flags(i)
            t = self.f.imm_target(i)
            return f"if ({self.COND[m]}) goto L_{t:x};"
        raise LiftError(f"Instruksi tidak didukung: {i.address:#x} {m} {i.op_str}")


def main():
    exe, out = sys.argv[1], sys.argv[2]
    roots = [int(a, 16) for a in sys.argv[3:]]
    img = Image(exe)
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    md.detail = True
    KNOWN_ENTRIES.update(roots)
    done, todo, funcs = set(), list(roots), []
    while todo:
        e = todo.pop()
        if e in done:
            continue
        f = FuncLifter(img, e, md)
        f.discover()
        done.add(e)
        funcs.append(f)
        for t in f.callees:
            KNOWN_ENTRIES.add(t)
            todo.append(t)
    bodies = []
    total = 0
    for f in sorted(funcs, key=lambda x: x.entry):
        bodies.append(Emitter(f).lift())
        total += len(f.insns)
    with open(out, 'w') as fo:
        fo.write("/* Dihasilkan oleh x64recomp.py dari NSUNSC.exe sha256 " + EXPECTED_SHA256 + ".\n")
        fo.write(f"   {len(funcs)} fungsi, {total} instruksi x86-64. Jangan diedit manual. */\n")
        fo.write('#include "recomp_rt.h"\n')
        for f in sorted(funcs, key=lambda x: x.entry):
            fo.write(f"static void f_{f.entry:x}(cpu_t *c);\n")
        fo.write("\n\n".join(bodies) + "\n")
        for f in sorted(funcs, key=lambda x: x.entry):
            fo.write(f"void recomp_{f.entry:x}(cpu_t *c) {{ c->r[4] -= 8; wr64(c, c->r[4], RECOMP_RET_SENTINEL); f_{f.entry:x}(c); }}\n")
    print(f"{len(funcs)} fungsi, {total} instruksi:", ", ".join(f"{f.entry:#x}({len(f.insns)})" for f in sorted(funcs, key=lambda x: x.entry)))


if __name__ == '__main__':
    try:
        main()
    except LiftError as e:
        print("LIFT ERROR:", e, file=sys.stderr)
        sys.exit(2)
