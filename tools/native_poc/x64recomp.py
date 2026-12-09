#!/usr/bin/env python3
"""
Rekompilator statis mini x86-64 (PE) -> C portabel, untuk bukti konsep jalur native.

Ruang lingkup sengaja sempit: hanya subset instruksi yang dipakai fungsi target.
Instruksi, operand, atau pembacaan flag yang tidak dimodelkan menghentikan generator
dengan error; tidak ada stub atau "anggap berhasil".

Pemakaian:
  x64recomp.py [--partial] [--any-pe] [--max-funcs N] NSUNSC.exe out.c 0x140eba300 0x14132d1f0 ...
Fungsi yang dipanggil langsung, dan fungsi yang alamatnya diambil (lea rip -> awal fungsi .pdata;
callback), ikut dilift secara rekursif.

Pemanggilan tidak langsung (M1):
  - call/jmp reg|mem      -> recomp_dispatch(target, pemanggil): tabel VA->fungsi hasil rekompilasi;
                             sentinel slot IAT -> fungsi impor; selain itu TRAP dengan klasifikasi.
  - jump table MSVC       -> target dipulihkan statis (batas dari cmp/ja), runtime switch atas nilai
                             yang benar-benar dihitung; nilai di luar tabel = TRAP.
  - impor via IAT         -> slot IAT di memori guest diisi sentinel saat recomp_init().
--partial: instruksi/pola yang belum didukung menjadi TRAP di alamatnya (bukan error generator),
           sehingga kode asli bisa dijalankan sampai titik itu. Tidak ada stub yang "berhasil".
--any-pe:  untuk PE uji sintetis (lewati cek SHA-256 NSUNSC.exe).
"""
import sys
import os
import hashlib
import json
import re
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
    def __init__(self, path, any_pe=False):
        data = open(path, 'rb').read()
        h = hashlib.sha256(data).hexdigest()
        self.sha256 = h
        if h != EXPECTED_SHA256 and not any_pe:
            raise LiftError(f"SHA-256 {h} bukan build yang dianalisis ({EXPECTED_SHA256})")
        self.pe = pefile.PE(data=data, fast_load=True)
        self.base = self.pe.OPTIONAL_HEADER.ImageBase
        self.text = next(s for s in self.pe.sections if s.Name.startswith(b'.text'))
        import bisect, struct
        ex = self.pe.OPTIONAL_HEADER.DATA_DIRECTORY[3]
        raw = self.pe.get_data(ex.VirtualAddress, ex.Size)
        ents = list(struct.iter_unpack('<III', raw)) if ex.Size else []
        self.pdata = sorted((self.base + b, self.base + e) for b, e, _ in ents)
        self.pdata_starts = [b for b, _ in self.pdata]
        # Awal fungsi yang diketahui: entri .pdata primer (unwind info tanpa UNW_FLAG_CHAININFO).
        self.func_starts = set()
        chain = {}
        for b, e, u in ents:
            hdr = self.pe.get_data(u & ~1, 4)
            if not ((hdr[0] >> 3) & 4):
                self.func_starts.add(self.base + b)
            else:
                # UNW_FLAG_CHAININFO: RUNTIME_FUNCTION induk ada setelah larik kode unwind (jumlah dibulatkan genap)
                off = (u & ~1) + 4 + 2 * ((hdr[2] + 1) & ~1)
                chain[self.base + b] = self.base + struct.unpack('<I', self.pe.get_data(off, 4))[0]
        # Fragmen kode berantai (MSVC memecah fungsi) -> awal fungsi primer pemiliknya
        self.pdata_owner = {}
        for b, _ in self.pdata:
            o, n = b, 0
            while o in chain and n < 32:
                o, n = chain[o], n + 1
            self.pdata_owner[b] = o
        self.execs = [(self.base + x.VirtualAddress, self.base + x.VirtualAddress + x.Misc_VirtualSize)
                      for x in self.pe.sections if x.Characteristics & 0x20000000]
        # Relokasi DIR64 yang menunjuk ke kode = pointer fungsi di data (vtable, tabel fptr, callback statis).
        self.code_ptr_slots = {}
        rd = self.pe.OPTIONAL_HEADER.DATA_DIRECTORY[5]
        raw = self.pe.get_data(rd.VirtualAddress, rd.Size) if rd.Size else b''
        off = 0
        slots = []
        while off + 8 <= len(raw):
            page, size = struct.unpack_from('<II', raw, off)
            if size < 8:
                break
            for k in range(8, size, 2):
                e = struct.unpack_from('<H', raw, off + k)[0]
                if e >> 12 == 10:
                    slots.append(self.base + page + (e & 0xFFF))
            off += size
        for sl in slots:
            try:
                v = int.from_bytes(self.pe.get_data(sl - self.base, 8), 'little')
            except Exception:
                continue
            if self.is_exec(v):
                self.code_ptr_slots[sl] = v
        self.addr_taken = set(self.code_ptr_slots.values())
        self.pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_EXPORT']])
        if hasattr(self.pe, 'DIRECTORY_ENTRY_EXPORT'):
            self.addr_taken |= {self.base + e.address for e in self.pe.DIRECTORY_ENTRY_EXPORT.symbols if e.address}
        self.pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_IMPORT']])
        self.iat = {}
        for d in getattr(self.pe, 'DIRECTORY_ENTRY_IMPORT', []):
            dll = d.dll.decode().rsplit('.', 1)[0].replace('-', '_')
            for imp in d.imports:
                nm = imp.name.decode() if imp.name else f"ord{imp.ordinal}"
                self.iat[imp.address] = (dll, nm)
        self._bisect = bisect

    def func_range(self, va):
        """Rentang RUNTIME_FUNCTION (.pdata) yang memuat va, atau None (fungsi leaf tanpa unwind info)."""
        i = self._bisect.bisect_right(self.pdata_starts, va) - 1
        if i >= 0 and self.pdata[i][0] <= va < self.pdata[i][1]:
            return self.pdata[i]
        return None

    def code(self, va, n=16):
        return self.pe.get_data(va - self.base, n)

    def in_text(self, va):
        rva = va - self.base
        return self.text.VirtualAddress <= rva < self.text.VirtualAddress + self.text.Misc_VirtualSize

    def is_exec(self, va):
        return any(a <= va < b for a, b in self.execs)

    def is_entry(self, va):
        """Awal fungsi yang diketahui: .pdata primer atau alamat yang diambil lewat relokasi data."""
        return va in self.func_starts or va in self.addr_taken

    def u8(self, va):
        return self.pe.get_data(va - self.base, 1)[0]

    def u32(self, va):
        return int.from_bytes(self.pe.get_data(va - self.base, 4), 'little')

    def i32(self, va):
        return int.from_bytes(self.pe.get_data(va - self.base, 4), 'little', signed=True)


class FuncLifter:
    """Lift satu fungsi: penelusuran rekursif, berhenti di ret / jmp keluar (tail call)."""

    def __init__(self, img, entry, md, partial=False):
        self.img, self.entry, self.md, self.partial = img, entry, md, partial
        self.insns = {}
        self.callees = set()      # call/jmp langsung ke fungsi lain
        self.fptrs = set()        # alamat fungsi yang diambil (lea rip) -> callback/pointer fungsi
        self.tables = set()       # fungsi dari vtable/tabel pointer fungsi yang alamatnya diambil (lea rip)
        self.labels = set()
        self.import_thunk = None
        self.jtables = {}         # va jmp -> daftar target
        self.icalls = []          # va call tidak langsung
        self.itails = []          # va jmp tidak langsung (tail call)
        self.bad = {}             # va -> alasan (hanya --partial)
        self._lin = None

    def disasm_at(self, va):
        insn = next(self.md.disasm(self.img.code(va, 16), va), None)
        if insn is None:
            raise LiftError(f"Gagal decode di {va:#x}")
        return insn

    def iat_slot(self, i):
        """Untuk `jmp/call qword ptr [rip+X]` ke slot IAT: kembalikan (dll, nama), selain itu None."""
        if len(i.operands) != 1 or i.operands[0].type != X.X86_OP_MEM:
            return None
        m = i.operands[0].mem
        if self.md.reg_name(m.base) != 'rip' or m.index != 0:
            return None
        return self.img.iat.get(i.address + i.size + m.disp)

    def fail(self, va, why):
        if not self.partial:
            raise LiftError(why)
        self.bad[va] = why

    def discover(self):
        first = self.disasm_at(self.entry)
        if first.mnemonic == 'jmp' and self.iat_slot(first):
            self.import_thunk = self.iat_slot(first)
            self.insns[self.entry] = first
            IMPORTS_USED.add(self.import_thunk)
            return
        work = [self.entry]
        while work:
            va = work.pop()
            while va not in self.insns and va not in self.bad:
                if not self.img.in_text(va):
                    raise LiftError(f"Alamat {va:#x} di luar .text")
                try:
                    i = self.disasm_at(va)
                except LiftError as e:
                    self.fail(va, str(e))
                    break
                self.insns[va] = i
                m = i.mnemonic
                if m == 'ret' or m == 'int3':
                    break
                if m == 'jmp':
                    op = i.operands[0]
                    if op.type == X.X86_OP_IMM:
                        t = op.imm & 0xFFFFFFFFFFFFFFFF
                        if self.is_internal_jump(t):
                            self.labels.add(t)
                            work.append(t)
                        else:
                            self.callees.add(t)
                    elif self.iat_slot(i):
                        IMPORTS_USED.add(self.iat_slot(i))
                    else:
                        try:
                            jt = self.jump_table(i)
                        except LiftError as e:
                            self.fail(va, str(e))
                            jt = None
                        if jt is not None:
                            self.jtables[va] = jt
                            for t in jt:
                                self.labels.add(t)
                                work.append(t)
                        elif va not in self.bad:
                            self.itails.append(va)
                    break
                if m.startswith('j'):
                    t = self.imm_target(i)
                    self.labels.add(t)
                    work.append(t)
                if m == 'call':
                    slot = self.iat_slot(i)
                    if slot:
                        IMPORTS_USED.add(slot)
                    elif i.operands[0].type == X.X86_OP_IMM:
                        self.callees.add(i.operands[0].imm & 0xFFFFFFFFFFFFFFFF)
                    else:
                        self.icalls.append(va)
                if m == 'lea' and i.operands[1].type == X.X86_OP_MEM and self.md.reg_name(i.operands[1].mem.base) == 'rip':
                    t = (i.address + i.size + i.operands[1].mem.disp) & 0xFFFFFFFFFFFFFFFF
                    if self.img.is_exec(t):
                        if self.img.is_entry(t):
                            self.fptrs.add(t)
                    else:
                        q = 0
                        while q < 1024 and (t + 8 * q) in self.img.code_ptr_slots:
                            self.tables.add(self.img.code_ptr_slots[t + 8 * q])
                            q += 1
                va = i.address + i.size

    # ---------- jump table ----------
    def linear(self):
        """Dekode linear dari awal rentang .pdata fungsi (kode MSVC x64 linear-decodable)."""
        if self._lin is None:
            r = self.img.func_range(self.entry) or (self.entry, max(self.insns) + 16)
            self._lin = list(self.md.disasm(self.img.code(r[0], r[1] - r[0]), r[0]))
        return self._lin

    def regnum(self, cs_reg):
        n = self.md.reg_name(cs_reg)
        return SUB[n][0] if n in SUB else None

    def writes(self, i, num):
        try:
            _, w = i.regs_access()
        except Exception:
            return True
        return any(self.regnum(r) == num for r in w)

    def reg_value(self, lin, k, num):
        """Nilai statis register num sebelum lin[k]: harus berasal dari `lea num, [rip+X]` terakhir."""
        for j in range(k - 1, -1, -1):
            i = lin[j]
            if self.writes(i, num):
                if (i.mnemonic == 'lea' and i.operands[1].type == X.X86_OP_MEM
                        and self.md.reg_name(i.operands[1].mem.base) == 'rip'):
                    return (i.address + i.size + i.operands[1].mem.disp) & 0xFFFFFFFFFFFFFFFF
                return None
        return None

    def jump_table(self, i):
        """Pola MSVC: [movzx idx, byte [B+I+bt]] ; mov R32, [B+idx*4+t] ; add R, B ; jmp R
        (entri = RVA, B = ImageBase), atau pola relatif tabel: movsxd R, [B+idx*4] ; add R, B ; jmp R.
        Kembalikan daftar target, atau None bila bukan pola tabel (=> jmp tidak langsung biasa)."""
        op = i.operands[0]
        if op.type != X.X86_OP_REG:
            return None
        R = self.regnum(op.reg)
        lin = self.linear()
        k = next((j for j, x in enumerate(lin) if x.address == i.address), None)
        if k is None or k < 2:
            return None
        add, ld = lin[k - 1], lin[k - 2]
        if not (add.mnemonic == 'add' and add.operands[0].type == X.X86_OP_REG and self.regnum(add.operands[0].reg) == R
                and add.operands[1].type == X.X86_OP_REG):
            return None
        B = self.regnum(add.operands[1].reg)
        if ld.mnemonic not in ('mov', 'movsxd') or ld.operands[1].type != X.X86_OP_MEM or self.regnum(ld.operands[0].reg) != R:
            raise LiftError(f"Pola jump table tidak dikenali di {i.address:#x}")
        mm = ld.operands[1].mem
        if self.regnum(mm.base) != B or mm.scale != 4 or ld.operands[1].size != 4:
            raise LiftError(f"Pola jump table tidak dikenali di {i.address:#x}")
        bval = self.reg_value(lin, k - 2, B)
        if bval is None:
            raise LiftError(f"Basis jump table tidak diketahui di {i.address:#x}")
        kind = 'rva' if ld.mnemonic == 'mov' else 'rel'
        if kind == 'rva' and bval != self.img.base:
            raise LiftError(f"Basis jump table bukan ImageBase di {i.address:#x}")
        table = (bval + mm.disp) & 0xFFFFFFFFFFFFFFFF
        idx = self.regnum(mm.index)
        btable = None
        for j in range(k - 3, max(-1, k - 6), -1):
            x = lin[j]
            if (x.mnemonic == 'movzx' and x.operands[1].type == X.X86_OP_MEM and x.operands[1].size == 1
                    and self.regnum(x.operands[0].reg) == idx):
                m2 = x.operands[1].mem
                if m2.scale != 1 or not m2.index:
                    raise LiftError(f"Tabel indeks byte tidak dikenali di {i.address:#x}")
                ra, rb = self.regnum(m2.base), self.regnum(m2.index)
                # basis = register yang nilainya statis (lea rip); capstone bisa menaruhnya sebagai index
                va_, vb_ = self.reg_value(lin, j, ra), self.reg_value(lin, j, rb)
                if va_ is not None and vb_ is None:
                    b2, idx = va_, rb
                elif vb_ is not None and va_ is None:
                    b2, idx = vb_, ra
                else:
                    raise LiftError(f"Tabel indeks byte tidak dikenali di {i.address:#x}")
                btable = (b2 + m2.disp) & 0xFFFFFFFFFFFFFFFF
                break
            if self.writes(x, idx) and x.mnemonic not in ('cdqe', 'movsxd', 'mov'):
                break
        n = None
        start = k - 3
        for j in range(start, max(-1, start - 16), -1):
            x = lin[j]
            if (x.mnemonic == 'cmp' and x.operands[0].type == X.X86_OP_REG and self.regnum(x.operands[0].reg) == idx
                    and x.operands[1].type == X.X86_OP_IMM and j + 1 < len(lin) and lin[j + 1].mnemonic in ('ja', 'jae')):
                n = x.operands[1].imm + (1 if lin[j + 1].mnemonic == 'ja' else 0)
                break
        if n is None or not (0 < n <= 4096):
            raise LiftError(f"Batas jump table tidak ditemukan di {i.address:#x}")
        if btable is not None:
            n = max(self.img.u8(btable + q) for q in range(n)) + 1
        r = self.img.func_range(self.entry)
        out = []
        for q in range(n):
            t = (self.img.base + self.img.u32(table + 4 * q)) if kind == 'rva' else (bval + self.img.i32(table + 4 * q))
            t &= 0xFFFFFFFFFFFFFFFF
            if not (r and r[0] <= t < r[1]):
                raise LiftError(f"Target jump table {t:#x} di luar fungsi ({i.address:#x})")
            out.append(t)
        return sorted(set(out))

    def is_internal_jump(self, t):
        # Batas fungsi dari .pdata. Leaf tanpa unwind info tidak punya entri: lompatan maju
        # yang tidak melewati int3 padding dianggap internal hanya jika tidak ke entri fungsi lain.
        if t == self.entry:
            return True                          # lompatan ke awal fungsi sendiri = loop, bukan rekursi
        r = self.img.func_range(self.entry)
        rt = self.img.func_range(t)
        if r is not None and rt is not None and self.img.pdata_owner[rt[0]] == self.img.pdata_owner[r[0]] \
                and self.img.pdata_owner[rt[0]] != t:
            return True                          # fragmen berantai milik fungsi yang sama
        if t in KNOWN_ENTRIES:
            return False
        if r is not None:
            return r[0] <= t < r[1]
        if self.img.func_range(t) is not None and self.img.func_range(t)[0] == t:
            return False
        if t < self.entry:
            if self.img.is_entry(t):
                return False                     # tail call ke awal fungsi yang diketahui
            raise LiftError(f"Lompatan mundur di fungsi leaf tanpa .pdata {self.entry:#x} -> {t:#x}")
        gap = self.img.code(self.entry, t - self.entry)
        if b'\xcc\xcc' in gap:
            return False
        return True

    def imm_target(self, i):
        if len(i.operands) != 1 or i.operands[0].type != X.X86_OP_IMM:
            raise LiftError(f"Lompatan tidak langsung tidak didukung: {i.address:#x} {i.mnemonic} {i.op_str}")
        return i.operands[0].imm & 0xFFFFFFFFFFFFFFFF


KNOWN_ENTRIES = set()
IMPORTS_USED = set()
PARTIAL_TRAPS = []


def cstr(x):
    return '"' + x.replace('\\', '\\\\').replace('"', '\\"') + '"'

# Setelah impor: register volatile non-kembalian diracun (GPR) / dinolkan (xmm1-5). Harness referensi x86
# melakukan hal yang sama, sehingga kode game yang menyalin register/stack sisa tetap dapat dibandingkan.
POISON = ("c->r[1] = c->r[2] = c->r[8] = c->r[9] = c->r[10] = c->r[11] = 0xBADC0FFEE0DDF00Dull; "
          "for (int _k = 1; _k <= 5; _k++) c->x[_k][0] = c->x[_k][1] = 0;")


def imp_symbol(slot):
    nm = slot[1]
    if not re.match(r'^[A-Za-z_][A-Za-z0-9_]*$', nm):
        nm = 'm' + hashlib.sha1(nm.encode()).hexdigest()[:10]
    return f"imp_{slot[0]}_{nm}"


def imp_call(slot, va):
    sym = imp_symbol(slot)
    return (f"{{ if (!{sym}) rt_trapf(c, \"impor {slot[0]}!{slot[1]} belum diimplementasikan (dipanggil dari 0x{va:x})\"); "
            f"{sym}(c); {POISON} }}")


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
            if self.f.md.reg_name(m.segment) == 'gs' and m.base == 0 and m.index == 0:
                return f"rt_gs(c, 0x{m.disp & 0xFFFFFFFF:x}ull)"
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

    def need_flags(self, i, cc=None):
        cc = cc or i.mnemonic
        req = Emitter.REQ.get(cc)
        if req is None or not req <= self.fv:
            raise LiftError(f"{i.address:#x} {i.mnemonic}: membaca flag yang tidak dimodelkan "
                            f"(perlu {sorted(req or [])}, valid {sorted(self.fv)})")

    COND = {
        'je': 'c->zf', 'jne': '!c->zf', 'jl': 'c->sf != c->of', 'jge': 'c->sf == c->of',
        'jle': 'c->zf || c->sf != c->of', 'jg': '!c->zf && c->sf == c->of',
        'jb': 'c->cf', 'jae': '!c->cf', 'jbe': 'c->cf || c->zf', 'ja': '!c->cf && !c->zf',
        'js': 'c->sf', 'jns': '!c->sf', 'jp': 'c->pf', 'jnp': '!c->pf', 'jo': 'c->of', 'jno': '!c->of',
    }
    REQ = {
        'je': {'zf'}, 'jne': {'zf'}, 'jl': {'sf', 'of'}, 'jge': {'sf', 'of'}, 'jle': {'zf', 'sf', 'of'},
        'jg': {'zf', 'sf', 'of'}, 'jb': {'cf'}, 'jae': {'cf'}, 'jbe': {'cf', 'zf'}, 'ja': {'cf', 'zf'},
        'js': {'sf'}, 'jns': {'sf'}, 'jp': {'pf'}, 'jnp': {'pf'}, 'jo': {'of'}, 'jno': {'of'},
    }
    ALL4 = frozenset({'zf', 'sf', 'cf', 'of'})
    # Efek instruksi yang DIDUKUNG terhadap validitas flag (satu sumber untuk dataflow & emitter).
    F_SET = {'cmp', 'test', 'sub', 'add', 'and', 'or', 'xor', 'neg', 'sbb', 'adc', 'cmpxchg', 'xadd'}
    F_KILL = {'shl', 'shr', 'sar', 'rol', 'ror', 'div', 'idiv', 'call', 'int'}
    F_ZF_ONLY = {'bsr', 'bsf'}
    F_NONE = {'mov', 'movabs', 'movzx', 'movsx', 'movsxd', 'lea', 'push', 'pop', 'not', 'xchg', 'nop', 'ret', 'jmp',
              'int3', 'cdqe', 'cwde', 'cdq', 'cqo', 'movups', 'movaps', 'movdqu', 'movdqa', 'movsd', 'movss',
              'movd', 'movq', 'xorps', 'xorpd', 'pxor', 'andps', 'andpd', 'pand', 'orps', 'orpd', 'por',
              'andnps', 'andnpd', 'pandn', 'lddqu', 'prefetcht0', 'prefetcht1', 'prefetcht2', 'prefetchnta',
              'addss', 'subss', 'mulss', 'divss', 'maxss', 'minss', 'sqrtss', 'addsd', 'subsd', 'mulsd', 'divsd',
              'maxsd', 'minsd', 'sqrtsd', 'cvtsi2ss', 'cvtsi2sd', 'cvttss2si', 'cvttsd2si', 'cvtss2si', 'cvtsd2si',
              'cvtss2sd', 'cvtsd2ss'}

    @staticmethod
    def flag_effect(i, v):
        m = i.mnemonic.split()[-1]
        if m in Emitter.F_SET:
            return Emitter.ALL4
        if m in ('inc', 'dec'):
            return (v & {'cf'}) | {'zf', 'sf', 'of'}
        if m in ('bt', 'bts', 'btr', 'btc'):
            return frozenset({'cf'})
        if m in ('mul', 'imul'):
            return frozenset({'cf', 'of'})         # SF/ZF tidak terdefinisi
        if m in Emitter.F_ZF_ONLY:
            return frozenset({'zf'})
        if m in Emitter.PACKED or m in ('cpuid', 'xgetbv', 'bswap') or m.startswith('rep '):
            return v                               # tidak menyentuh RFLAGS
        if m in ('comiss', 'ucomiss', 'comisd', 'ucomisd'):
            return frozenset({'zf', 'cf', 'pf', 'sf', 'of'})
        if m in Emitter.F_KILL:
            return frozenset()
        if m in Emitter.F_NONE or m in Emitter.COND or m.startswith('cmov') or m.startswith('set'):
            return v
        return frozenset()    # instruksi lain: konservatif

    def lift(self):
        f = self.f
        o = self.out
        o.append(f"void f_{f.entry:x}(cpu_t *c) {{")
        if f.import_thunk:
            o.append(f"  /* thunk impor {f.import_thunk[0]}!{f.import_thunk[1]} */")
            o.append(f"  {imp_call(f.import_thunk, f.entry)}")
            o.append("  c->last_ret = rd64(c, c->r[4]); c->r[4] += 8;")
            o.append("}")
            return "\n".join(o)
        order = sorted(f.insns)
        self.valid_in = self.flag_dataflow()
        for idx, va in enumerate(order):
            i = f.insns[va]
            if va in f.labels:
                o.append(f"L_{va:x}:;")
            self.fv = self.valid_in.get(va, frozenset())
            m, ops = i.mnemonic, i.operands
            o.append(f"  /* {va:#x}: {m} {i.op_str} */")
            if va in f.bad:
                o.append(f'  rt_trapf(c, "belum didukung di 0x{va:x} (fungsi 0x{f.entry:x}): %s", {cstr(f.bad[va])});')
                self.flags_valid = False
                continue
            try:
                line = self.one(i, m, ops)
            except LiftError as e:
                if not f.partial:
                    raise
                PARTIAL_TRAPS.append((va, f.entry, str(e)))
                line = f'rt_trapf(c, "belum didukung di 0x{va:x} (fungsi 0x{f.entry:x}): %s", {cstr(str(e))});'
                self.flags_valid = False
            if line:
                o.append("  " + line)
            nxt = order[idx + 1] if idx + 1 < len(order) else None
            falls = m not in ('ret', 'jmp', 'int3')
            if falls and nxt != va + i.size and (va + i.size) in f.bad:
                o.append(f'  rt_trapf(c, "belum didukung di 0x{va + i.size:x}: %s", {cstr(f.bad[va + i.size])});')
            elif falls and nxt != va + i.size:
                o.append(f"  goto L_{va + i.size:x};")
                f.labels.add(va + i.size)
        o.append("}")
        return "\n".join(o)

    def flag_dataflow(self):
        """Flag valid di awal tiap instruksi: irisan atas semua jalur masuk (meet = intersection)."""
        f = self.f
        order = sorted(f.insns)
        succ = {}
        for va in order:
            i = f.insns[va]
            m = i.mnemonic
            s = []
            if m not in ('ret', 'jmp', 'int3') and not f.import_thunk:
                s.append(va + i.size)
            if m == 'jmp' or m in Emitter.COND:
                t = f.imm_target(i) if i.operands and i.operands[0].type == X.X86_OP_IMM else None
                if t is not None and t in f.insns and (m != 'jmp' or t in f.labels):
                    s.append(t)
            s.extend(f.jtables.get(va, []))
            succ[va] = [x for x in s if x in f.insns]
        TOP = frozenset({'zf', 'sf', 'cf', 'of', 'pf'})
        valid_in = {va: TOP for va in order}
        valid_in[f.entry] = frozenset()
        changed = True
        while changed:
            changed = False
            out = {va: Emitter.flag_effect(f.insns[va], valid_in[va]) for va in order}
            new = {va: TOP for va in order}
            new[f.entry] = frozenset()
            for va in order:
                for t in succ[va]:
                    new[t] = new[t] & out[va]
            if new != valid_in:
                valid_in, changed = new, True
        return valid_in

    XMM = {f'xmm{k}': k for k in range(16)}

    def xr(self, op):
        n = self.f.md.reg_name(op.reg) if op.type == X.X86_OP_REG else None
        return self.XMM.get(n)

    def m128(self, i, op, aligned):
        a = self.addr(i, op)
        return f"rt_align16(c, {a}, 0x{i.address:x}ull)" if aligned else a

    def sse(self, i, m, ops):
        """Pemindahan data & operasi bitwise SSE (tanpa aritmetika float): hasil bit-per-bit pasti."""
        d, sx = (self.xr(ops[0]), self.xr(ops[1])) if len(ops) == 2 else (None, None)
        if m in ('movups', 'movdqu', 'lddqu', 'movaps', 'movdqa'):
            al = m in ('movaps', 'movdqa')
            if d is not None and sx is not None:
                return f"c->x[{d}][0] = c->x[{sx}][0]; c->x[{d}][1] = c->x[{sx}][1];"
            if d is not None and ops[1].type == X.X86_OP_MEM:
                return f"{{ uint64_t _a = {self.m128(i, ops[1], al)}; c->x[{d}][0] = rd64(c, _a); c->x[{d}][1] = rd64(c, _a + 8); }}"
            if sx is not None and ops[0].type == X.X86_OP_MEM:
                return f"{{ uint64_t _a = {self.m128(i, ops[0], al)}; wr64(c, _a, c->x[{sx}][0]); wr64(c, _a + 8, c->x[{sx}][1]); }}"
        if m in ('movsd', 'movss') and len(ops) == 2:
            bits = 64 if m == 'movsd' else 32
            if d is not None and sx is not None:
                if bits == 64:
                    return f"c->x[{d}][0] = c->x[{sx}][0];"
                return f"c->x[{d}][0] = (c->x[{d}][0] & 0xFFFFFFFF00000000ull) | (uint32_t)c->x[{sx}][0];"
            if d is not None and ops[1].type == X.X86_OP_MEM:
                return f"c->x[{d}][0] = rd{bits}(c, {self.addr(i, ops[1])}); c->x[{d}][1] = 0;"
            if sx is not None and ops[0].type == X.X86_OP_MEM:
                return f"wr{bits}(c, {self.addr(i, ops[0])}, (uint{bits}_t)c->x[{sx}][0]);"
        if m in ('movd', 'movq') and len(ops) == 2:
            bits = 32 if m == 'movd' else 64
            if d is not None and sx is not None:
                return f"c->x[{d}][0] = c->x[{sx}][0]; c->x[{d}][1] = 0;"
            if d is not None:
                return f"c->x[{d}][0] = (uint{bits}_t){self.get(i, ops[1], bits)}; c->x[{d}][1] = 0;"
            if sx is not None:
                return self.put(i, ops[0], f"(uint{bits}_t)c->x[{sx}][0]")
        if m in ('xorps', 'xorpd', 'pxor', 'andps', 'andpd', 'pand', 'orps', 'orpd', 'por', 'andnps', 'andnpd', 'pandn') and d is not None:
            op = {'xor': '^', 'and': '&', 'or': '|'}
            k = 'andn' if m.startswith('andn') or m == 'pandn' else ('xor' if 'xor' in m else ('and' if 'and' in m else 'or'))
            if sx is not None:
                src = (f"c->x[{sx}][0]", f"c->x[{sx}][1]")
                pre = ""
            else:
                pre = f"uint64_t _a = {self.m128(i, ops[1], True)}; "
                src = ("rd64(c, _a)", "rd64(c, _a + 8)")
            if k == 'andn':
                body = f"c->x[{d}][0] = ~c->x[{d}][0] & {src[0]}; c->x[{d}][1] = ~c->x[{d}][1] & {src[1]};"
            else:
                body = f"c->x[{d}][0] {op[k]}= {src[0]}; c->x[{d}][1] {op[k]}= {src[1]};"
            if k == 'xor' and sx == d:
                body = f"c->x[{d}][0] = 0; c->x[{d}][1] = 0;"
            return "{ " + pre + body + " }"
        raise LiftError(f"Instruksi tidak didukung: {i.address:#x} {m} {i.op_str}")

    PACKED = {'unpcklps', 'unpckhps', 'unpcklpd', 'unpckhpd', 'punpcklqdq', 'punpckhqdq', 'punpckldq', 'punpckhdq',
              'movlhps', 'movhlps', 'movhpd', 'movhps', 'movlpd', 'movlps', 'shufps', 'shufpd', 'pshufd', 'psrldq', 'pslldq',
              'paddd', 'psubd', 'paddq', 'psubq', 'pcmpeqd', 'pcmpgtd', 'cvtdq2ps', 'cvtdq2pd', 'cvtps2pd', 'cvtpd2ps',
              'addps', 'subps', 'mulps', 'divps', 'minps', 'maxps', 'sqrtps', 'addpd', 'subpd', 'mulpd', 'divpd',
              'minpd', 'maxpd', 'sqrtpd'}

    def packed(self, i, m, ops):
        """SSE/SSE2 packed: setiap lajur memakai helper skalar yang sama (semantik NaN/pembulatan x86)."""
        d = self.xr(ops[0])
        if m in ('movhpd', 'movhps', 'movlpd', 'movlps'):           # m64, tanpa syarat perataan
            k = 1 if m in ('movhpd', 'movhps') else 0
            if d is not None and ops[1].type == X.X86_OP_MEM:
                return f"c->x[{d}][{k}] = rd64(c, {self.addr(i, ops[1])});"
            sx = self.xr(ops[1])
            if sx is not None and ops[0].type == X.X86_OP_MEM:
                return f"wr64(c, {self.addr(i, ops[0])}, c->x[{sx}][{k}]);"
            raise LiftError(f"Instruksi tidak didukung: {i.address:#x} {m} {i.op_str}")
        if d is None:
            raise LiftError(f"Instruksi tidak didukung: {i.address:#x} {m} {i.op_str}")
        pre = f"uint64_t _d0 = c->x[{d}][0], _d1 = c->x[{d}][1], _s0, _s1; (void)_d0; (void)_d1; "
        if m in ('psrldq', 'pslldq'):
            n = ops[1].imm
            sh = "_r = n >= 16 ? 0 : (m == 'psrldq' ? _v >> (8*n) : _v << (8*n))"
            if n >= 16:
                return f"c->x[{d}][0] = 0; c->x[{d}][1] = 0;"
            op = '>>' if m == 'psrldq' else '<<'
            return (f"{{ unsigned __int128 _v = ((unsigned __int128)c->x[{d}][1] << 64) | c->x[{d}][0]; _v = _v {op} {8 * n}; "
                    f"c->x[{d}][0] = (uint64_t)_v; c->x[{d}][1] = (uint64_t)(_v >> 64); }}")
        src = ops[1]
        sx = self.xr(src)
        m64src = m in ('cvtdq2pd', 'cvtps2pd')
        if sx is not None:
            pre += f"_s0 = c->x[{sx}][0]; _s1 = c->x[{sx}][1]; "
        elif src.type == X.X86_OP_MEM:
            if m in ('movlhps', 'movhlps'):
                raise LiftError(f"Instruksi tidak didukung: {i.address:#x} {m} {i.op_str}")
            if m64src:
                pre += f"_s0 = rd64(c, {self.addr(i, src)}); _s1 = 0; "
            else:
                pre += f"{{ uint64_t _a = {self.m128(i, src, True)}; _s0 = rd64(c, _a); _s1 = rd64(c, _a + 8); }} "
        else:
            raise LiftError(f"Instruksi tidak didukung: {i.address:#x} {m} {i.op_str}")
        L = "uint32_t A[4] = { (uint32_t)_d0, (uint32_t)(_d0 >> 32), (uint32_t)_d1, (uint32_t)(_d1 >> 32) }, " \
            "B[4] = { (uint32_t)_s0, (uint32_t)(_s0 >> 32), (uint32_t)_s1, (uint32_t)(_s1 >> 32) }, R[4]; (void)A; (void)B; "
        put4 = f"c->x[{d}][0] = R[0] | (uint64_t)R[1] << 32; c->x[{d}][1] = R[2] | (uint64_t)R[3] << 32;"
        def lanes4(expr):
            return "{ " + pre + L + " ".join(f"R[{k}] = {expr.format(k=k)};" for k in range(4)) + " " + put4 + " }"
        def lanes2(lo, hi):
            return "{ " + pre + f"uint64_t _r0 = {lo}, _r1 = {hi}; c->x[{d}][0] = _r0; c->x[{d}][1] = _r1; }}"
        if m == 'unpcklps' or m == 'punpckldq':
            return "{ " + pre + L + "R[0] = A[0]; R[1] = B[0]; R[2] = A[1]; R[3] = B[1]; " + put4 + " }"
        if m == 'unpckhps' or m == 'punpckhdq':
            return "{ " + pre + L + "R[0] = A[2]; R[1] = B[2]; R[2] = A[3]; R[3] = B[3]; " + put4 + " }"
        if m in ('unpcklpd', 'punpcklqdq', 'movlhps'):
            return lanes2("_d0", "_s0")
        if m in ('unpckhpd', 'punpckhqdq'):
            return lanes2("_d1", "_s1")
        if m == 'movhlps':
            return lanes2("_s1", "_d1")
        if m == 'shufps':
            n = ops[2].imm
            return "{ " + pre + L + f"R[0] = A[{n & 3}]; R[1] = A[{(n >> 2) & 3}]; R[2] = B[{(n >> 4) & 3}]; R[3] = B[{(n >> 6) & 3}]; " + put4 + " }"
        if m == 'shufpd':
            n = ops[2].imm
            return lanes2("_d1" if n & 1 else "_d0", "_s1" if n & 2 else "_s0")
        if m == 'pshufd':
            n = ops[2].imm
            return "{ " + pre + L + " ".join(f"R[{k}] = B[{(n >> (2 * k)) & 3}];" for k in range(4)) + " " + put4 + " }"
        if m in ('paddd', 'psubd', 'pcmpeqd', 'pcmpgtd'):
            e = {'paddd': "A[{k}] + B[{k}]", 'psubd': "A[{k}] - B[{k}]", 'pcmpeqd': "A[{k}] == B[{k}] ? 0xFFFFFFFFu : 0",
                 'pcmpgtd': "(int32_t)A[{k}] > (int32_t)B[{k}] ? 0xFFFFFFFFu : 0"}[m]
            return lanes4(e)
        if m in ('paddq', 'psubq'):
            o = '+' if m == 'paddq' else '-'
            return lanes2(f"_d0 {o} _s0", f"_d1 {o} _s1")
        if m == 'cvtdq2ps':
            return lanes4("f2u((float)(int32_t)B[{k}])")
        if m == 'cvtdq2pd':
            return lanes2("d2u((double)(int32_t)(uint32_t)_s0)", "d2u((double)(int32_t)(uint32_t)(_s0 >> 32))")
        if m == 'cvtps2pd':
            return lanes2("ss2sd((uint32_t)_s0)", "ss2sd((uint32_t)(_s0 >> 32))")
        if m == 'cvtpd2ps':
            return lanes2("sd2ss(_s0) | (uint64_t)sd2ss(_s1) << 32", "0")
        if m[-2:] == 'ps' and m[:-2] in self.FPOPS:
            return lanes4(f"ss_op({self.FPOPS[m[:-2]]}, A[{{k}}], B[{{k}}])")
        if m[-2:] == 'pd' and m[:-2] in self.FPOPS:
            o = self.FPOPS[m[:-2]]
            return lanes2(f"sd_op({o}, _d0, _s0)", f"sd_op({o}, _d1, _s1)")
        raise LiftError(f"Instruksi tidak didukung: {i.address:#x} {m} {i.op_str}")

    FPOPS = {'add': 'FP_ADD', 'sub': 'FP_SUB', 'mul': 'FP_MUL', 'div': 'FP_DIV', 'max': 'FP_MAX', 'min': 'FP_MIN', 'sqrt': 'FP_SQRT'}

    def scalar_src(self, i, op, bits):
        x = self.xr(op)
        if x is not None:
            return f"(uint{bits}_t)c->x[{x}][0]"
        if op.type == X.X86_OP_MEM:
            return f"rd{bits}(c, {self.addr(i, op)})"
        raise LiftError("operand skalar tidak valid")

    def fp(self, i, m, ops):
        """Aritmetika/konversi/perbandingan float skalar SSE dengan semantik x86 (lihat recomp_rt.h)."""
        if m[-2:] in ('ss', 'sd') and m[:-2] in self.FPOPS:
            bits = 32 if m.endswith('ss') else 64
            d = self.xr(ops[0])
            fn = 'ss_op' if bits == 32 else 'sd_op'
            src = self.scalar_src(i, ops[1], bits)
            r = f"{fn}({self.FPOPS[m[:-2]]}, (uint{bits}_t)c->x[{d}][0], {src})"
            if bits == 32:
                return f"c->x[{d}][0] = (c->x[{d}][0] & 0xFFFFFFFF00000000ull) | {r};"
            return f"c->x[{d}][0] = {r};"
        if m in ('cvtsi2ss', 'cvtsi2sd'):
            d = self.xr(ops[0]); sw = ops[1].size * 8
            v = f"(int{sw}_t){self.get(i, ops[1])}"
            if m == 'cvtsi2ss':
                return f"c->x[{d}][0] = (c->x[{d}][0] & 0xFFFFFFFF00000000ull) | f2u((float){v});"
            return f"c->x[{d}][0] = d2u((double){v});"
        if m in ('cvttss2si', 'cvttsd2si', 'cvtss2si', 'cvtsd2si'):
            bits = 32 if 'ss' in m else 64
            dw = ops[0].size * 8
            src = self.scalar_src(i, ops[1], bits)
            x = f"(double)u2f({src})" if bits == 32 else f"u2d({src})"
            fn = 'cvtt_f2i' if m.startswith('cvtt') else 'cvt_f2i'
            return self.put(i, ops[0], f"{fn}({x}, {dw})")
        if m == 'cvtss2sd':
            d = self.xr(ops[0])
            return f"c->x[{d}][0] = ss2sd({self.scalar_src(i, ops[1], 32)});"
        if m == 'cvtsd2ss':
            d = self.xr(ops[0])
            return f"c->x[{d}][0] = (c->x[{d}][0] & 0xFFFFFFFF00000000ull) | sd2ss({self.scalar_src(i, ops[1], 64)});"
        if m in ('comiss', 'ucomiss', 'comisd', 'ucomisd'):
            bits = 32 if m.endswith('ss') else 64
            a = self.scalar_src(i, ops[0], bits); b = self.scalar_src(i, ops[1], bits)
            conv = (lambda e: f"(double)u2f({e})") if bits == 32 else (lambda e: f"u2d({e})")
            return f"fcmp_flags(c, {conv(a)}, {conv(b)});"
        raise LiftError(f"Instruksi tidak didukung: {i.address:#x} {m} {i.op_str}")

    def acc_put(self, w, v):
        if w == 64:
            return f"c->r[0] = (uint64_t)({v});"
        if w == 32:
            return f"c->r[0] = (uint64_t)(uint32_t)({v});"
        return f"c->r[0] = (c->r[0] & ~{MASK[w]}) | (uint64_t)({CTYPE[w]})({v});"

    def one(self, i, m, ops):
        w = ops[0].size * 8 if ops else 0
        if m.startswith('lock '):
            # Satu thread guest: atomik = operasi read-modify-write biasa (perlu atomik nyata saat multi-thread).
            m = m[5:]
            if m not in ('add', 'sub', 'and', 'or', 'xor', 'inc', 'dec', 'cmpxchg', 'xadd', 'bts', 'btr', 'btc', 'neg', 'not'):
                raise LiftError(f"Instruksi tidak didukung: {i.address:#x} lock {m}")
        if m in ('movups', 'movdqu', 'lddqu', 'movaps', 'movdqa', 'movss', 'movd', 'movq', 'xorps', 'xorpd', 'pxor',
                 'andps', 'andpd', 'pand', 'orps', 'orpd', 'por', 'andnps', 'andnpd', 'pandn') or (m == 'movsd' and ops):
            return self.sse(i, m, ops)
        if m.startswith('prefetch'):
            return ""                                # hint cache, tanpa efek semantik
        if m in self.PACKED:
            return self.packed(i, m, ops)
        if (m[-2:] in ('ss', 'sd') and m[:-2] in self.FPOPS) or m in (
                'cvtsi2ss', 'cvtsi2sd', 'cvttss2si', 'cvttsd2si', 'cvtss2si', 'cvtsd2si', 'cvtss2sd', 'cvtsd2ss',
                'comiss', 'ucomiss', 'comisd', 'ucomisd'):
            return self.fp(i, m, ops)
        if m == 'int':
            if ops[0].imm == 0x29:
                return f'rt_trapf(c, "__fastfail(%llu) (int 0x29) di 0x{i.address:x}", (unsigned long long)c->r[1]);'
            raise LiftError(f"int {ops[0].imm:#x} tidak didukung")
        if m == 'cmpxchg':
            T = CTYPE[w]
            return (f"{{ {T} _a = ({T})c->r[0], _m = {self.get(i, ops[0])}, _r = ({T})(_a - _m); "
                    f"c->zf = _r == 0; c->sf = ({STYPE[w]})_r < 0; c->cf = _a < _m; c->of = ((({STYPE[w]})((_a ^ _m) & (_a ^ _r))) < 0); "
                    f"if (_a == _m) {{ {self.put(i, ops[0], self.get(i, ops[1]))} }} else {{ {self.acc_put(w, '_m')} }} }}")
        if m == 'xchg':
            a, b = self.get(i, ops[0]), self.get(i, ops[1])
            return f"{{ {CTYPE[w]} _x = {a}, _y = {b}; {self.put(i, ops[0], '_y')} {self.put(i, ops[1], '_x')} }}"
        if m == 'xadd':
            return self.flags_add(w, self.get(i, ops[0]), self.get(i, ops[1]),
                                  lambda r: f"{self.put(i, ops[1], '_a')} {self.put(i, ops[0], r)}")
        if m in ('sbb', 'adc'):
            self.need_flags(i, 'jb')
            T, W2 = CTYPE[w], ('unsigned __int128' if w == 64 else 'uint64_t')
            if m == 'sbb':
                return (f"{{ {T} _a = {self.get(i, ops[0])}, _b = {self.get(i, ops[1], w)}; unsigned _c = c->cf; "
                        f"{T} _r = ({T})(_a - _b - _c); c->cf = ({W2})_a < ({W2})_b + _c; c->zf = _r == 0; "
                        f"c->sf = ({STYPE[w]})_r < 0; c->of = ((({STYPE[w]})((_a ^ _b) & (_a ^ _r))) < 0); {self.put(i, ops[0], '_r')} }}")
            return (f"{{ {T} _a = {self.get(i, ops[0])}, _b = {self.get(i, ops[1], w)}; unsigned _c = c->cf; "
                    f"{W2} _s = ({W2})_a + _b + _c; {T} _r = ({T})_s; c->cf = (_s >> {w}) != 0; c->zf = _r == 0; "
                    f"c->sf = ({STYPE[w]})_r < 0; c->of = ((({STYPE[w]})(~(_a ^ _b) & (_a ^ _r))) < 0); {self.put(i, ops[0], '_r')} }}")
        if m in ('bt', 'bts', 'btr', 'btc'):
            opn = {'bt': None, 'bts': '|', 'btr': '&~', 'btc': '^'}[m]
            if ops[1].type == X.X86_OP_IMM or ops[0].type == X.X86_OP_REG:
                bit = f"({ops[1].imm & (w - 1)}u)" if ops[1].type == X.X86_OP_IMM else f"((unsigned)({self.get(i, ops[1])} & {w - 1}u))"
                a = self.get(i, ops[0])
                s_ = f"{{ unsigned _k = {bit}; {CTYPE[w]} _v = {a}; c->cf = (_v >> _k) & 1; "
                if opn:
                    e = {'|': f"_v | (({CTYPE[w]})1 << _k)", '&~': f"_v & ~(({CTYPE[w]})1 << _k)", '^': f"_v ^ (({CTYPE[w]})1 << _k)"}[opn]
                    s_ += self.put(i, ops[0], e)
                return s_ + " }"
            # memori dengan offset bit di register: string bit, alamat byte = ea + (offset bertanda >> 3)
            off = f"(int64_t)({STYPE[w]}){self.get(i, ops[1])}"
            s_ = (f"{{ int64_t _o = {off}; uint64_t _p = {self.addr(i, ops[0])} + (uint64_t)(_o >> 3); unsigned _k = (unsigned)(_o & 7); "
                  f"uint8_t _v = rd8(c, _p); c->cf = (_v >> _k) & 1; ")
            if opn:
                e = {'|': "_v | (1u << _k)", '&~': "_v & ~(1u << _k)", '^': "_v ^ (1u << _k)"}[opn]
                s_ += f"wr8(c, _p, (uint8_t)({e})); "
            return s_ + "}"
        if m == 'nop' or m == 'int3':
            return "" if m == 'nop' else 'trap("int3");'
        if m == 'movabs':
            if ops[1].type == X.X86_OP_IMM:
                return self.put(i, ops[0], f"0x{ops[1].imm & 0xFFFFFFFFFFFFFFFF:x}ull")
            raise LiftError("movabs moffs tidak didukung")
        if m in ('mul', 'imul') and len(ops) == 1:
            # rdx:rax = rax * op (unsigned/signed). CF=OF = hasil tidak muat di setengah bawah; SF/ZF tak terdefinisi.
            self.flags_valid = False
            if w == 64:
                T = 'unsigned __int128' if m == 'mul' else '__int128'
                S_ = 'uint64_t' if m == 'mul' else 'int64_t'
                return (f"{{ {T} _p = ({T})({S_})c->r[0] * ({T})({S_}){self.get(i, ops[0])}; c->r[0] = (uint64_t)_p; "
                        f"c->r[2] = (uint64_t)((unsigned __int128)_p >> 64); "
                        f"c->cf = c->of = {'(c->r[2] != 0)' if m == 'mul' else '(_p != (__int128)(int64_t)c->r[0])'}; }}")
            if w == 32:
                T = 'uint64_t' if m == 'mul' else 'int64_t'
                S_ = 'uint32_t' if m == 'mul' else 'int32_t'
                return (f"{{ {T} _p = ({T})({S_})c->r[0] * ({T})({S_}){self.get(i, ops[0])}; c->r[0] = (uint32_t)_p; "
                        f"c->r[2] = (uint32_t)((uint64_t)_p >> 32); "
                        f"c->cf = c->of = {'((uint32_t)c->r[2] != 0)' if m == 'mul' else '(_p != (int64_t)(int32_t)c->r[0])'}; }}")
            raise LiftError(f"{m} {w}-bit 1-operand tidak didukung")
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
            self.flags_valid = False
            a = self.get(i, ops[0])
            if len(ops) == 2 and ops[1].type == X.X86_OP_REG:
                if self.f.md.reg_name(ops[1].reg) != 'cl':
                    raise LiftError("Shift dengan register selain CL")
                cm = 0x3F if w == 64 else 0x1F
                if m == 'shr':
                    e = f"({CTYPE[w]})({a} >> ((uint8_t)c->r[1] & {cm}))"
                elif m == 'shl':
                    e = f"({CTYPE[w]})({a} << ((uint8_t)c->r[1] & {cm}))"
                else:
                    e = f"({CTYPE[w]})(({STYPE[w]}){a} >> ((uint8_t)c->r[1] & {cm}))"
                return self.put(i, ops[0], e)
            cnt = ops[1].imm if len(ops) == 2 else 1
            cnt &= 0x3F if w == 64 else 0x1F
            if cnt == 0:
                return ""
            if m == 'shr':
                e = f"({CTYPE[w]})({a} >> {cnt})"
            elif m == 'shl':
                e = f"({CTYPE[w]})({a} << {cnt})"
            else:
                e = f"({CTYPE[w]})(({STYPE[w]}){a} >> {cnt})"
            return self.put(i, ops[0], e)
        if m in ('rol', 'ror'):
            # Flag CF/OF dari rotasi tidak dimodelkan: pembacaan flag setelahnya menghentikan generator.
            self.flags_valid = False
            a = self.get(i, ops[0])
            cm = 0x3F if w == 64 else 0x1F
            if len(ops) == 2 and ops[1].type == X.X86_OP_REG:
                if self.f.md.reg_name(ops[1].reg) != 'cl':
                    raise LiftError("Rotasi dengan register selain CL")
                n = f"((unsigned)((uint8_t)c->r[1] & {cm}) % {w})"
            else:
                n = f"{((ops[1].imm if len(ops) == 2 else 1) & cm) % w}u"
            T = CTYPE[w]
            if m == 'rol':
                e = f"({T})((({T}){a} << {n}) | (({T}){a} >> (({w}u - {n}) % {w}u)))"
            else:
                e = f"({T})((({T}){a} >> {n}) | (({T}){a} << (({w}u - {n}) % {w}u)))"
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
            if len(ops) == 3:
                a, b = self.get(i, ops[1]), self.get(i, ops[2], w)
            elif len(ops) == 2:
                a, b = self.get(i, ops[0]), self.get(i, ops[1], w)
            else:
                raise LiftError("imul 1-operand tidak didukung")
            W2 = '__int128' if w == 64 else 'int64_t'
            # CF = OF = hasil bertanda tidak muat di lebar tujuan
            return (f"{{ {W2} _p = ({W2})({STYPE[w]}){a} * ({W2})({STYPE[w]}){b}; {CTYPE[w]} _r = ({CTYPE[w]})_p; "
                    f"c->cf = c->of = _p != ({W2})({STYPE[w]})_r; {self.put(i, ops[0], '_r')} }}")
        if m.startswith('cmov'):
            cc = 'j' + m[4:]
            if cc not in self.COND:
                raise LiftError(f"Kondisi {m} tidak didukung")
            self.need_flags(i, cc)
            src = self.get(i, ops[1])
            # cmov 32-bit selalu meng-zero-extend tujuan, termasuk saat kondisi salah.
            return f"if ({self.COND[cc]}) {{ {self.put(i, ops[0], src)} }} else {{ {self.put(i, ops[0], self.get(i, ops[0]))} }}"
        if m == 'cdqe':
            return "c->r[0] = (uint64_t)(int64_t)(int32_t)c->r[0];"
        if m == 'cwde':
            return "c->r[0] = (uint64_t)(uint32_t)(int32_t)(int16_t)c->r[0];"
        if m == 'cdq':
            return "c->r[2] = (uint64_t)(uint32_t)(((int32_t)c->r[0]) < 0 ? 0xFFFFFFFFu : 0u);"
        if m == 'cqo':
            return "c->r[2] = ((int64_t)c->r[0]) < 0 ? ~0ull : 0ull;"
        if m.startswith('set'):
            cc = 'j' + m[3:]
            if cc not in self.COND:
                raise LiftError(f"Kondisi {m} tidak didukung")
            self.need_flags(i, cc)
            return self.put(i, ops[0], f"(uint8_t)(({self.COND[cc]}) ? 1 : 0)")
        if m == 'not':
            return self.put(i, ops[0], f"({CTYPE[w]})~{self.get(i, ops[0])}")
        if m == 'neg':
            self.flags_valid = True
            return (f"{{ {CTYPE[w]} _a = {self.get(i, ops[0])}, _r = ({CTYPE[w]})(0 - _a); c->zf = _r == 0; "
                    f"c->sf = ({STYPE[w]})_r < 0; c->cf = _a != 0; c->of = _a == ({CTYPE[w]})(1ull << {w - 1}); "
                    f"{self.put(i, ops[0], '_r')} }}")
        if m == 'div':
            if w not in (32, 64):
                raise LiftError("div hanya 32/64-bit")
            self.flags_valid = False
            T, W2 = CTYPE[w], ('unsigned __int128' if w == 64 else 'uint64_t')
            return (f"{{ {T} _d = {self.get(i, ops[0])}; if (_d == 0) trap(\"#DE div 0\"); "
                    f"{W2} _n = (({W2})({T})c->r[2] << {w}) | ({T})c->r[0]; {W2} _q = _n / _d; "
                    f"if (_q >> {w}) trap(\"#DE overflow\"); "
                    f"c->r[0] = (uint64_t)({T})_q; c->r[2] = (uint64_t)({T})(_n % _d); }}")
        if m == 'idiv':
            if w not in (32, 64):
                raise LiftError("idiv hanya 32/64-bit")
            self.flags_valid = False
            T, S, W2 = CTYPE[w], STYPE[w], ('__int128' if w == 64 else 'int64_t')
            U2 = 'unsigned __int128' if w == 64 else 'uint64_t'
            return (f"{{ {S} _d = ({S}){self.get(i, ops[0])}; if (_d == 0) trap(\"#DE idiv 0\"); "
                    f"{W2} _n = ({W2})((({U2})({T})c->r[2] << {w}) | ({T})c->r[0]); "
                    f"if (_d == -1 && _n == ({W2})(({U2})1 << {2 * w - 1})) trap(\"#DE idiv overflow\"); "
                    f"{W2} _q = _n / _d; if (_q > ({W2})(({U2})1 << {w - 1}) - 1 || _q < -({W2})(({U2})1 << {w - 1})) trap(\"#DE idiv overflow\"); "
                    f"c->r[0] = (uint64_t)({T})_q; c->r[2] = (uint64_t)({T})(_n % _d); }}")
        if m in ('bsr', 'bsf'):
            # sumber 0: ZF=1 dan tujuan tidak diubah (perilaku Intel/AMD aktual); flag lain tak terdefinisi
            self.flags_valid = True
            T = CTYPE[w]
            f = f"(unsigned)({w - 1} - __builtin_clzll((uint64_t)_v) + {64 - w})" if m == 'bsr' else "(unsigned)__builtin_ctzll((uint64_t)_v)"
            return (f"{{ {T} _v = {self.get(i, ops[1])}; c->zf = _v == 0; if (_v) {{ {self.put(i, ops[0], f)} }} }}")
        if m == 'bswap':
            return self.put(i, ops[0], f"__builtin_bswap{w}({self.get(i, ops[0])})")
        if m.startswith('rep ') and m.split()[1] in ('stosb', 'stosw', 'stosd', 'stosq', 'movsb', 'movsw', 'movsd', 'movsq'):
            # DF=0 selalu (lifter menolak std), sehingga arah maju
            k = m.split()[1]; n = {'b': 1, 'w': 2, 'd': 4, 'q': 8}[k[-1]]
            if k.startswith('stos'):
                return (f"while (c->r[1]) {{ wr{8 * n}(c, c->r[7], (uint{8 * n}_t)c->r[0]); c->r[7] += {n}; c->r[1]--; }}")
            return (f"while (c->r[1]) {{ wr{8 * n}(c, c->r[7], rd{8 * n}(c, c->r[6])); c->r[7] += {n}; c->r[6] += {n}; c->r[1]--; }}")
        if m == 'cpuid':
            # profil CPU disediakan harness (sama untuk referensi & rekompilasi); tanpa profil -> trap
            return f'if (!rt_cpuid) rt_trapf(c, "cpuid di 0x{i.address:x}: profil CPU tidak tersedia"); rt_cpuid(c);'
        if m == 'xgetbv':
            return f'if (!rt_xgetbv) rt_trapf(c, "xgetbv di 0x{i.address:x}: tidak tersedia"); rt_xgetbv(c);'
        if m in ('rdtsc', 'rdtscp'):
            return f'rt_trapf(c, "{m} di 0x{i.address:x}: pencacah waktu CPU belum dimodelkan");'
        if m == 'push':
            return f"c->r[4] -= 8; wr64(c, c->r[4], {self.get(i, ops[0], 64)});"
        if m == 'pop':
            return f"{{ uint64_t _v = rd64(c, c->r[4]); c->r[4] += 8; {self.put(i, ops[0], '_v')} }}"
        if m == 'call' and self.f.iat_slot(i):
            # ABI sama dengan x86: impor melihat [rsp] = alamat kembali, argumen ke-5+ di [rsp+0x28]
            ra = i.address + i.size
            return (f"c->r[4] -= 8; wr64(c, c->r[4], 0x{ra:x}ull); c->cs[c->csn++ % RT_CS_DEPTH] = 0x{i.address:x}ull; "
                    f"{imp_call(self.f.iat_slot(i), i.address)} c->csn--; c->r[4] += 8;")
        if m == 'call':
            ra = i.address + i.size
            self.flags_valid = False
            if ops[0].type == X.X86_OP_IMM:
                t = ops[0].imm & 0xFFFFFFFFFFFFFFFF
                tgt = f"f_{t:x}(c);"
                what = f"call {t:#x}"
            else:
                # operand dibaca SEBELUM push alamat kembali (semantik x86)
                tgt = f"recomp_dispatch(c, _t, 0x{i.address:x}ull);"
                what = "call tidak langsung"
            pre = f"uint64_t _t = {self.get(i, ops[0], 64)}; " if ops[0].type != X.X86_OP_IMM else ""
            return (f"{{ {pre}c->r[4] -= 8; wr64(c, c->r[4], 0x{ra:x}ull); c->cs[c->csn++ % RT_CS_DEPTH] = 0x{i.address:x}ull; "
                    f"{tgt} c->csn--; if (c->last_ret != 0x{ra:x}ull) trap(\"alamat kembali salah setelah {what} di {i.address:#x}\"); }}")
        if m == 'ret':
            done = f"c->last_done = 0x{self.f.entry:x}ull; "
            if ops:
                return done + f"c->last_ret = rd64(c, c->r[4]); c->r[4] += 8 + {ops[0].imm}; return;"
            return done + "c->last_ret = rd64(c, c->r[4]); c->r[4] += 8; return;"
        if m == 'jmp' and i.address in self.f.jtables:
            cases = " ".join(f"case 0x{t:x}ull: goto L_{t:x};" for t in self.f.jtables[i.address])
            return (f"rt_stat.jt++; switch ({self.get(i, ops[0], 64)}) {{ {cases} default: rt_trapf(c, \"jump table di 0x{i.address:x}: "
                    f"target 0x%llx di luar tabel\", (unsigned long long){self.get(i, ops[0], 64)}); }}")
        if m == 'jmp' and self.f.iat_slot(i):
            # tail call ke impor: sama dengan thunk impor
            return imp_call(self.f.iat_slot(i), i.address) + " c->last_ret = rd64(c, c->r[4]); c->r[4] += 8; return;"
        if m == 'jmp' and ops[0].type != X.X86_OP_IMM:
            return f"{{ uint64_t _t = {self.get(i, ops[0], 64)}; recomp_dispatch(c, _t, 0x{i.address:x}ull); return; }}"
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
    args = sys.argv[1:]
    partial = any_pe = False
    use_tables = True
    max_funcs = 1 << 30
    stops = set()
    extra_roots = []
    split = 0
    while args and args[0].startswith('--'):
        o = args.pop(0)
        if o == '--partial':
            partial = True
        elif o == '--any-pe':
            any_pe = True
        elif o == '--no-tables':
            use_tables = False
        elif o == '--tables-1':
            # isi tabel (vtable) hanya diambil dari fungsi yang BUKAN berasal dari tabel: satu tingkat
            use_tables = 'one'
        elif o == '--max-funcs':
            max_funcs = int(args.pop(0))
        elif o == '--split':
            # badan fungsi ditulis ke OUT.partN.c (masing-masing N fungsi) agar bisa dikompilasi paralel
            split = int(args.pop(0))
        elif o == '--stop':
            # titik pemeriksaan: setiap call/jmp/dispatch ke VA ini memanggil rt_stop() milik harness
            stops.add(int(args.pop(0), 16))
        elif o == '--roots-file':
            extra_roots += [int(l.split()[0], 16) for l in open(args.pop(0)) if l.strip() and not l.startswith('#')]
        else:
            raise LiftError(f"opsi tidak dikenal {o}")
    exe, out = args[0], args[1]
    roots = [int(a, 16) for a in args[2:]] + extra_roots
    img = Image(exe, any_pe)
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    md.detail = True
    KNOWN_ENTRIES.update(roots)
    done, todo, funcs, stubs = set(), list(roots), [], {}
    import glob as _g
    for old in _g.glob(out + '.part*.c'):
        os.remove(old)
    parts, part_fo, total = [], None, 0
    body_tmp = open(out + '.bodies.tmp', 'w') if not split else None

    def emit(f):
        nonlocal_state[0] += 1
        body = Emitter(f).lift()
        if split:
            if (nonlocal_state[0] - 1) % split == 0:
                if nonlocal_state[1]:
                    nonlocal_state[1].close()
                pn = f"{out}.part{len(parts)}.c"
                parts.append(pn)
                nonlocal_state[1] = open(pn, 'w')
                nonlocal_state[1].write(f'#include "{os.path.basename(out)}.h"\n')
            nonlocal_state[1].write(body + "\n\n")
        else:
            body_tmp.write(body + "\n\n")
    nonlocal_state = [0, None]
    origin = {r: 'root' for r in roots}
    while todo:
        e = todo.pop(0)
        if e in done:
            continue
        done.add(e)
        if e in stops:
            continue
        if len(funcs) >= max_funcs:
            stubs[e] = "di luar batas --max-funcs"
            continue
        f = FuncLifter(img, e, md, partial)
        try:
            f.discover()
        except LiftError as ex:
            if not partial:
                raise
            stubs[e] = str(ex)
            continue
        funcs.append(f)
        emit(f)
        f.ninsns = len(f.insns)
        total += f.ninsns
        f.insns = {}
        f.md = None
        for t in sorted(f.callees):
            KNOWN_ENTRIES.add(t)
            origin.setdefault(t, 'direct')
            todo.append(t)
        for t in sorted(f.fptrs):
            KNOWN_ENTRIES.add(t)
            origin.setdefault(t, 'fptr')
            todo.append(t)
        if use_tables and not (use_tables == 'one' and origin.get(e) == 'table'):
            for t in sorted(f.tables):
                KNOWN_ENTRIES.add(t)
                origin.setdefault(t, 'table')
                todo.append(t)
    if nonlocal_state[1]:
        nonlocal_state[1].close()
    if body_tmp:
        body_tmp.close()
    funcs.sort(key=lambda x: x.entry)
    stops_hit = sorted(stops & done)
    all_entries = sorted([f.entry for f in funcs] + list(stubs) + stops_hit)
    iat = sorted(img.iat.items())
    with open(out + '.h', 'w') as fh:
        fh.write("/* Dihasilkan oleh x64recomp.py dari PE sha256 " + img.sha256 + ". Jangan diedit manual. */\n")
        fh.write('#include "recomp_rt.h"\n')
        fh.write("void recomp_dispatch(cpu_t *c, uint64_t t, uint64_t from);\n")
        for sym in sorted({imp_symbol(sl) for _, sl in iat}):
            fh.write(f"void {sym}(cpu_t *c) __attribute__((weak));\n")
        for e in all_entries:
            fh.write(f"__attribute__((visibility(\"hidden\"))) void f_{e:x}(cpu_t *c);\n")
    with open(out, 'w') as fo:
        fo.write("/* Dihasilkan oleh x64recomp.py dari PE sha256 " + img.sha256 + ".\n")
        fo.write(f"   {len(funcs)} fungsi, {total} instruksi x86-64. Jangan diedit manual. */\n")
        fo.write(f'#include "{os.path.basename(out)}.h"\n')
        for e, why in sorted(stubs.items()):
            fo.write(f'void f_{e:x}(cpu_t *c) {{ rt_trapf(c, "fungsi 0x{e:x} belum dapat direkompilasi: %s", {cstr(why)}); }}\n')
        for e in stops_hit:
            fo.write(f"void f_{e:x}(cpu_t *c) {{ rt_stop(c, 0x{e:x}ull); }}\n")
        if not split:
            with open(out + '.bodies.tmp') as bt:
                for chunk in iter(lambda: bt.read(1 << 20), ''):
                    fo.write(chunk)
            os.remove(out + '.bodies.tmp')
        fo.write("static const struct { uint64_t va; rt_fn f; } FUNCS[] = {\n")
        for e in all_entries:
            fo.write(f"  {{0x{e:x}ull, f_{e:x}}},\n")
        fo.write("};\n")
        fo.write("static const struct { uint64_t slot; const char *name; rt_fn f; } IMPORTS[] = {\n")
        for va, sl in iat:
            fo.write(f'  {{0x{va:x}ull, "{sl[0]}!{sl[1]}", {imp_symbol(sl)}}},\n')
        fo.write("  {0, 0, 0}\n};\n")
        fo.write(f"#define NFUNCS {len(all_entries)}\n#define NIMPORTS {len(iat)}\n")
        fo.write("""
void recomp_init(cpu_t *c) {
    (void)c;
    for (unsigned k = 0; k < NIMPORTS; k++) rt_poke64(IMPORTS[k].slot, RT_IMPORT_SENTINEL_BASE + k * RT_IMPORT_SENTINEL_STEP);
}

void recomp_dispatch(cpu_t *c, uint64_t t, uint64_t from) {
    unsigned lo = 0, hi = NFUNCS;
    while (lo < hi) { unsigned mid = (lo + hi) / 2; if (FUNCS[mid].va < t) lo = mid + 1; else hi = mid; }
    if (lo < NFUNCS && FUNCS[lo].va == t) { rt_stat.ind_func++; FUNCS[lo].f(c); return; }
    if (t >= RT_IMPORT_SENTINEL_BASE && (t - RT_IMPORT_SENTINEL_BASE) % RT_IMPORT_SENTINEL_STEP == 0 &&
        (t - RT_IMPORT_SENTINEL_BASE) / RT_IMPORT_SENTINEL_STEP < NIMPORTS) {
        unsigned k = (unsigned)((t - RT_IMPORT_SENTINEL_BASE) / RT_IMPORT_SENTINEL_STEP);
        if (!IMPORTS[k].f) rt_trapf(c, "impor %s belum diimplementasikan (dipanggil tidak langsung dari 0x%llx)", IMPORTS[k].name, (unsigned long long)from);
        rt_stat.ind_import++;
        IMPORTS[k].f(c); """ + POISON + """
        c->last_ret = rd64(c, c->r[4]); c->r[4] += 8;
        return;
    }
    if (rt_dispatch_extern && rt_dispatch_extern(c, t, from)) {
        rt_stat.ind_import++; """ + POISON + """
        c->last_ret = rd64(c, c->r[4]); c->r[4] += 8;
        return;
    }
    char b[160];
    rt_trapf(c, "dispatch tidak langsung gagal: pemanggil 0x%llx -> tujuan 0x%llx (%s)",
             (unsigned long long)from, (unsigned long long)t, rt_classify(t, b, sizeof b));
}
""")
        for e in all_entries:
            fo.write(f"void recomp_{e:x}(cpu_t *c) {{ c->r[4] -= 8; wr64(c, c->r[4], RECOMP_RET_SENTINEL); "
                     f"f_{e:x}(c); if (c->last_ret != RECOMP_RET_SENTINEL) trap(\"alamat kembali salah\"); }}\n")
    stats = {
        "functions": len(funcs), "instructions": total, "stubs": stubs and {f"{k:#x}": v for k, v in stubs.items()},
        "origin": {k: sum(1 for f in funcs if origin.get(f.entry) == k) for k in ('root', 'direct', 'fptr', 'table')},
        "indirect_calls": sum(len(f.icalls) for f in funcs), "indirect_tail_jumps": sum(len(f.itails) for f in funcs),
        "jump_tables": sum(len(f.jtables) for f in funcs),
        "jump_table_targets": sum(len(v) for f in funcs for v in f.jtables.values()),
        "import_thunks": sum(1 for f in funcs if f.import_thunk),
        "imports_used": sorted(f"{d}!{n}" for d, n in IMPORTS_USED),
        "partial_traps": [(f"{a:#x}", f"{b:#x}", w) for a, b, w in PARTIAL_TRAPS]
                         + [(f"{a:#x}", f"{f.entry:#x}", w) for f in funcs for a, w in f.bad.items()],
    }
    json.dump(stats, open(out + ".json", "w"), indent=1)
    if IMPORTS_USED:
        print("impor yang dipanggil langsung:", ", ".join(f"{d}!{n}" for d, n in sorted(IMPORTS_USED)))
    print(f"{len(funcs)} fungsi, {total} instruksi; call tidak langsung {stats['indirect_calls']}, "
          f"jmp tidak langsung {stats['indirect_tail_jumps']}, jump table {stats['jump_tables']} "
          f"({stats['jump_table_targets']} target), callback/fptr {stats['origin']['fptr']}, dari vtable/tabel {stats['origin']['table']}, "
          f"trap parsial {len(stats['partial_traps'])}, stub fungsi gagal {len(stubs)}")
    if len(funcs) <= 12:
        print("  ", ", ".join(f"{f.entry:#x}({f.ninsns})" for f in funcs))


if __name__ == '__main__':
    try:
        main()
    except LiftError as e:
        print("LIFT ERROR:", e, file=sys.stderr)
        sys.exit(2)
