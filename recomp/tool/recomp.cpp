// nscm-recomp: static recompiler x86-64 PE (Windows) → C portabel untuk runtime native NarutoStorm CM.
//
// Alur: baca PE → temukan fungsi (.pdata, entry, export, TLS, target call, pointer kode dari relokasi)
// → decode tiap fungsi dengan Zydis (recursive descent) → terjemahkan tiap instruksi ke C yang
// memanipulasi nscm_ctx (lihat runtime/include/nscm_rt.h) → tulis file C + tabel fungsi + laporan.
// Instruksi yang belum didukung TIDAK ditebak: dikeluarkan sebagai nscm_unimpl() dan dihitung di laporan.
#include <Zydis/Zydis.h>

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "pe.hpp"

using namespace nscm;
namespace fs = std::filesystem;

struct Insn {
    uint32_t rva = 0;
    bool ok = false;
    ZydisDecodedInstruction in{};
    ZydisDecodedOperand op[ZYDIS_MAX_OPERAND_COUNT]{};
    uint32_t next() const { return rva + in.length; }
};

struct Func {
    uint32_t entry = 0;
    std::map<uint32_t, Insn> insns;
    std::set<uint32_t> labels;
    std::set<uint32_t> tailJumps;   // insn rva yang lompatannya = tail call
    bool indirectJmp = false;
};

struct Stats {
    uint64_t insns = 0, unsupported = 0, decodeFail = 0;
    std::map<std::string, uint64_t> unsupportedByMnemonic;
    std::map<std::string, uint64_t> mnemonics;
    uint64_t indirectCalls = 0, indirectJumps = 0, avx = 0, x87 = 0;
};

static std::string hex(uint64_t v) { char b[32]; snprintf(b, sizeof b, "0x%" PRIx64, v); return b; }
static std::string fname(uint32_t rva) { char b[32]; snprintf(b, sizeof b, "nscm_f_%08x", rva); return b; }
static std::string lbl(uint32_t rva) { char b[32]; snprintf(b, sizeof b, "L_%08x", rva); return b; }
static std::string lower(std::string s) { for (auto& ch : s) ch = (char)tolower((unsigned char)ch); return s; }

class Recompiler {
public:
    Pe& pe;
    ZydisDecoder dec{};
    ZydisFormatter fmt{};
    std::set<uint32_t> pdataPrimary;
    std::vector<std::pair<uint32_t, uint32_t>> pdataRanges;
    std::set<uint32_t> entries;
    std::deque<uint32_t> work;
    std::map<uint32_t, Func> funcs;
    std::set<uint32_t> relocSet;
    std::map<uint32_t, std::vector<std::pair<uint32_t, uint32_t>>> rangesOf;  // entry utama -> rentang .pdata
    Stats st;
    bool comments = true;

    explicit Recompiler(Pe& p) : pe(p) {
        ZydisDecoderInit(&dec, ZYDIS_MACHINE_MODE_LONG_64, ZYDIS_STACK_WIDTH_64);
        ZydisFormatterInit(&fmt, ZYDIS_FORMATTER_STYLE_INTEL);
        for (auto& f : pe.pdata) {
            pdataRanges.push_back({f.begin, f.end});
            if (!pe.chainParent.count(f.begin)) pdataPrimary.insert(f.begin);
            rangesOf[pe.primaryOf(f.begin)].push_back({f.begin, f.end});
        }
        std::sort(pdataRanges.begin(), pdataRanges.end());
        relocSet.insert(pe.relocs.begin(), pe.relocs.end());
    }
    // Nilai absolut di dalam instruksi yang punya relokasi DIR64 → ikut basis image aktual.
    std::string absolute(uint64_t v, uint32_t site) {
        if (relocSet.count(site) && v >= pe.imageBase && v < pe.imageBase + pe.sizeOfImage) return "NSCM_VA(" + hex(v - pe.imageBase) + ")";
        return hex(v) + "ull";
    }

    bool insidePdata(uint32_t rva) const {
        auto it = std::upper_bound(pdataRanges.begin(), pdataRanges.end(), std::make_pair(rva, UINT32_MAX));
        if (it == pdataRanges.begin()) return false;
        --it;
        return rva >= it->first && rva < it->second;
    }
    void addEntry(uint32_t rva) {
        if (!pe.isExec(rva)) return;
        if (entries.insert(rva).second) work.push_back(rva);
    }
    bool knownEntry(uint32_t rva) const { return pdataPrimary.count(rva) || entries.count(rva); }
    // Pointer kode (relokasi / lea): diterima bila awal fungsi .pdata atau di luar semua rentang .pdata (fungsi leaf).
    void addCodePointer(uint32_t rva) {
        if (!pe.isExec(rva)) return;
        if (pdataPrimary.count(rva) || !insidePdata(rva)) addEntry(rva);
    }

    bool decode(uint32_t rva, Insn& out) {
        size_t avail = 0;
        const uint8_t* p = pe.at(rva, &avail);
        out.rva = rva;
        if (!p || !avail) return out.ok = false;
        out.ok = ZYAN_SUCCESS(ZydisDecoderDecodeFull(&dec, p, avail, &out.in, out.op));
        return out.ok;
    }

    bool target(const Insn& I, uint64_t& t) {
        ZyanU64 r = 0;
        if (!ZYAN_SUCCESS(ZydisCalcAbsoluteAddress(&I.in, &I.op[0], I.rva, &r))) return false;
        t = r; return true;
    }

    void seed(const std::vector<uint32_t>& extra) {
        addEntry(pe.entry);
        for (auto e : pe.exports) addEntry(e);
        for (auto e : pe.tlsCallbacks) addEntry(e);
        for (auto p : pdataPrimary) addEntry(p);
        for (auto e : extra) addEntry(e);
        for (auto site : pe.relocs) {
            try {
                uint64_t v = pe.rd<uint64_t>(site);
                if (v >= pe.imageBase && v < pe.imageBase + pe.sizeOfImage) addCodePointer((uint32_t)(v - pe.imageBase));
            } catch (...) {}
        }
    }

    void discover() {
        while (!work.empty()) {
            uint32_t e = work.front(); work.pop_front();
            if (funcs.count(e)) continue;
            analyze(e);
        }
    }

    void analyze(uint32_t e) {
        Func& f = funcs[e];
        f.entry = e;
        f.labels.insert(e);
        std::deque<uint32_t> q{e};
        for (;;) {
        while (!q.empty()) {
            uint32_t a = q.front(); q.pop_front();
            if (f.insns.count(a)) continue;
            if (f.insns.size() > 200000) break;
            Insn I;
            if (!decode(a, I)) { f.insns[a] = I; continue; }
            f.insns[a] = I;
            auto m = I.in.mnemonic;
            auto cat = I.in.meta.category;
            // Pointer ke kode lewat lea [rip+x] (callback, tabel virtual buatan sendiri).
            if (m == ZYDIS_MNEMONIC_LEA && I.op[1].mem.base == ZYDIS_REGISTER_RIP) {
                uint64_t t = (uint64_t)((int64_t)I.next() + I.op[1].mem.disp.value);
                if (t < pe.sizeOfImage) addCodePointer((uint32_t)t);
            }
            if (m == ZYDIS_MNEMONIC_RET || m == ZYDIS_MNEMONIC_INT3 || m == ZYDIS_MNEMONIC_UD2 || m == ZYDIS_MNEMONIC_HLT ||
                m == ZYDIS_MNEMONIC_INT || m == ZYDIS_MNEMONIC_IRETQ)
                continue;
            if (cat == ZYDIS_CATEGORY_UNCOND_BR) {
                uint64_t t;
                if (I.op[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE && target(I, t)) {
                    uint32_t tr = (uint32_t)t;
                    if (tr != e && knownEntry(tr)) { f.tailJumps.insert(a); addEntry(tr); }
                    else { f.labels.insert(tr); q.push_back(tr); }
                } else {
                    f.indirectJmp = true;
                }
                continue;
            }
            if (cat == ZYDIS_CATEGORY_COND_BR) {
                uint64_t t;
                if (target(I, t)) {
                    uint32_t tr = (uint32_t)t;
                    if (tr != e && knownEntry(tr)) { f.tailJumps.insert(a); addEntry(tr); }
                    else { f.labels.insert(tr); q.push_back(tr); }
                }
                q.push_back(I.next());
                continue;
            }
            if (cat == ZYDIS_CATEGORY_CALL) {
                uint64_t t;
                if (I.op[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE && target(I, t)) addEntry((uint32_t)t);
                q.push_back(I.next());
                continue;
            }
            q.push_back(I.next());
        }
            // jmp tidak langsung: pulihkan jump table lalu decode targetnya (diulang sampai tidak ada target baru).
            if (!f.indirectJmp) break;
            bool added = false;
            for (uint32_t t : jumpTableTargets(f)) {
                f.labels.insert(t);
                if (!f.insns.count(t)) { q.push_back(t); added = true; }
            }
            if (!added) break;
        }
        // Label untuk fallthrough yang tidak berurutan.
        for (auto it = f.insns.begin(); it != f.insns.end(); ++it) {
            auto nx = std::next(it);
            const Insn& I = it->second;
            if (!I.ok || !fallsThrough(I)) continue;
            if (nx == f.insns.end() || nx->first != I.next()) f.labels.insert(I.next());
        }
        if (f.indirectJmp) for (auto& kv : f.insns) f.labels.insert(kv.first);
    }

    // Target harus berada di rentang fungsi (dari .pdata termasuk fragmen berantai), atau 64 KiB setelah entry bila tanpa .pdata.
    bool inFunc(uint32_t e, uint32_t t) const {
        auto it = rangesOf.find(e);
        if (it != rangesOf.end()) {
            for (auto& r : it->second) if (t >= r.first && t < r.second) return true;
            return false;
        }
        return t >= e && t < e + 0x10000 && pe.isExec(t);
    }

    // Jump table gaya clang (int32 relatif terhadap alamat tabel, alamat dari lea [rip+T]) dan
    // gaya MSVC (RVA 32-bit, [base + idx*4 + tabelRVA] dengan base = __ImageBase dari lea [rip+0]).
    std::set<uint32_t> jumpTableTargets(const Func& f) {
        std::set<uint32_t> out;
        bool hasImageBase = false;
        std::vector<uint32_t> leaTargets, msvcTables;
        for (auto& kv : f.insns) {
            const Insn& I = kv.second;
            if (!I.ok) continue;
            for (int i = 0; i < I.in.operand_count_visible; i++) {
                const auto& o = I.op[i];
                if (o.type != ZYDIS_OPERAND_TYPE_MEMORY) continue;
                if (I.in.mnemonic == ZYDIS_MNEMONIC_LEA && o.mem.base == ZYDIS_REGISTER_RIP) {
                    int64_t t = (int64_t)I.next() + o.mem.disp.value;
                    if (t == 0) hasImageBase = true;
                    else if (t > 0 && t < (int64_t)pe.sizeOfImage) leaTargets.push_back((uint32_t)t);
                } else if (o.mem.base != ZYDIS_REGISTER_RIP && o.mem.base != ZYDIS_REGISTER_NONE && o.mem.index != ZYDIS_REGISTER_NONE &&
                           o.mem.scale == 4 && o.mem.disp.value > 0 && o.mem.disp.value < (int64_t)pe.sizeOfImage) {
                    msvcTables.push_back((uint32_t)o.mem.disp.value);
                }
            }
        }
        for (uint32_t T : leaTargets) {
            for (uint32_t k = 0; k < 4096; k++) {
                int32_t v;
                try { v = pe.rd<int32_t>(T + 4 * k); } catch (...) { break; }
                int64_t t = (int64_t)T + v;
                if (t <= 0 || t >= (int64_t)pe.sizeOfImage || !inFunc(f.entry, (uint32_t)t)) break;
                out.insert((uint32_t)t);
            }
        }
        if (hasImageBase) {
            for (uint32_t T : msvcTables) {
                for (uint32_t k = 0; k < 4096; k++) {
                    uint32_t t;
                    try { t = pe.rd<uint32_t>(T + 4 * k); } catch (...) { break; }
                    if (!inFunc(f.entry, t)) break;
                    out.insert(t);
                }
            }
        }
        return out;
    }

    static bool fallsThrough(const Insn& I) {
        auto m = I.in.mnemonic;
        if (m == ZYDIS_MNEMONIC_RET || m == ZYDIS_MNEMONIC_INT3 || m == ZYDIS_MNEMONIC_UD2 || m == ZYDIS_MNEMONIC_HLT ||
            m == ZYDIS_MNEMONIC_INT || m == ZYDIS_MNEMONIC_IRETQ)
            return false;
        return I.in.meta.category != ZYDIS_CATEGORY_UNCOND_BR;
    }

    // ------------------------------------------------------------------ operand helpers

    struct GprInfo { int idx; int bits; bool high8; };
    static bool gpr(ZydisRegister r, GprInfo& g) {
        auto cls = ZydisRegisterGetClass(r);
        if (cls != ZYDIS_REGCLASS_GPR8 && cls != ZYDIS_REGCLASS_GPR16 && cls != ZYDIS_REGCLASS_GPR32 && cls != ZYDIS_REGCLASS_GPR64) return false;
        ZydisRegister big = ZydisRegisterGetLargestEnclosing(ZYDIS_MACHINE_MODE_LONG_64, r);
        g.idx = ZydisRegisterGetId(big);
        g.bits = ZydisRegisterGetWidth(ZYDIS_MACHINE_MODE_LONG_64, r);
        g.high8 = r == ZYDIS_REGISTER_AH || r == ZYDIS_REGISTER_CH || r == ZYDIS_REGISTER_DH || r == ZYDIS_REGISTER_BH;
        return true;
    }
    static int xmmIdx(ZydisRegister r) {
        return ZydisRegisterGetClass(r) == ZYDIS_REGCLASS_XMM ? ZydisRegisterGetId(r) : -1;
    }

    struct Unsupported { std::string what; };

    std::string ea(const Insn& I, int i) {
        const auto& m = I.op[i].mem;
        std::string e;
        if (m.base == ZYDIS_REGISTER_RIP || m.base == ZYDIS_REGISTER_EIP) {
            uint64_t t = (uint64_t)((int64_t)I.next() + m.disp.value);
            e = "NSCM_VA(" + hex(t) + ")";
        } else {
            std::vector<std::string> parts;
            GprInfo g;
            if (m.base != ZYDIS_REGISTER_NONE) {
                if (!gpr(m.base, g)) throw Unsupported{"base register"};
                parts.push_back(g.bits == 64 ? "c->r[" + std::to_string(g.idx) + "]" : "(uint32_t)c->r[" + std::to_string(g.idx) + "]");
            }
            if (m.index != ZYDIS_REGISTER_NONE) {
                if (!gpr(m.index, g)) throw Unsupported{"index register (VSIB)"};
                std::string r = g.bits == 64 ? "c->r[" + std::to_string(g.idx) + "]" : "(uint32_t)c->r[" + std::to_string(g.idx) + "]";
                parts.push_back(m.scale > 1 ? r + "*" + std::to_string(m.scale) : r);
            }
            if (m.disp.value) {
                uint32_t site = I.rva + I.in.raw.disp.offset;
                if (m.base == ZYDIS_REGISTER_NONE && m.index == ZYDIS_REGISTER_NONE) parts.push_back(absolute((uint64_t)m.disp.value, site));
                else if (relocSet.count(site)) throw Unsupported{"relocated 32-bit displacement"};
                else parts.push_back("(uint64_t)" + std::to_string(m.disp.value) + "LL");
            }
            if (parts.empty()) parts.push_back("0");
            for (size_t k = 0; k < parts.size(); k++) e += (k ? " + " : "") + parts[k];
            e = "(uint64_t)(" + e + ")";
        }
        if (I.in.address_width == 32) e = "(uint64_t)(uint32_t)(" + e + ")";
        if (m.segment == ZYDIS_REGISTER_GS) e = "(c->gs_base + " + e + ")";
        else if (m.segment == ZYDIS_REGISTER_FS) e = "(c->fs_base + " + e + ")";
        return e;
    }

    static std::string memRd(const std::string& a, int bits) {
        switch (bits) {
        case 8: return "(uint64_t)nscm_rd8(" + a + ")";
        case 16: return "(uint64_t)nscm_rd16(" + a + ")";
        case 32: return "(uint64_t)nscm_rd32(" + a + ")";
        case 64: return "nscm_rd64(" + a + ")";
        }
        throw Unsupported{"memory read " + std::to_string(bits)};
    }
    static std::string memWr(const std::string& a, int bits, const std::string& v) {
        switch (bits) {
        case 8: return "nscm_wr8(" + a + ", " + v + ");";
        case 16: return "nscm_wr16(" + a + ", " + v + ");";
        case 32: return "nscm_wr32(" + a + ", " + v + ");";
        case 64: return "nscm_wr64(" + a + ", " + v + ");";
        }
        throw Unsupported{"memory write " + std::to_string(bits)};
    }

    // Nilai operand sebagai uint64_t (zero-extended pada lebar operand; immediate di-sign-extend lalu di-mask).
    std::string rd(const Insn& I, int i, int bitsHint = 0) {
        const auto& o = I.op[i];
        switch (o.type) {
        case ZYDIS_OPERAND_TYPE_REGISTER: {
            GprInfo g;
            if (!gpr(o.reg.value, g)) throw Unsupported{std::string("register ") + ZydisRegisterGetString(o.reg.value)};
            std::string r = "c->r[" + std::to_string(g.idx) + "]";
            if (g.high8) return "((" + r + " >> 8) & 0xff)";
            if (g.bits == 64) return r;
            if (g.bits == 32) return "(uint64_t)(uint32_t)" + r;
            if (g.bits == 16) return "(uint64_t)(uint16_t)" + r;
            return "(uint64_t)(uint8_t)" + r;
        }
        case ZYDIS_OPERAND_TYPE_MEMORY:
            if (o.mem.type == ZYDIS_MEMOP_TYPE_AGEN) return ea(I, i);
            return memRd(ea(I, i), o.size);
        case ZYDIS_OPERAND_TYPE_IMMEDIATE: {
            int bits = bitsHint ? bitsHint : o.size;
            uint64_t v = o.imm.is_signed ? (uint64_t)o.imm.value.s : o.imm.value.u;
            if (bits < 64) v &= (1ull << bits) - 1;
            for (int k = 0; k < 2; k++)
                if (I.in.raw.imm[k].size == 64 && relocSet.count(I.rva + I.in.raw.imm[k].offset)) return absolute(v, I.rva + I.in.raw.imm[k].offset);
            return hex(v) + "ull";
        }
        default:
            throw Unsupported{"operand type"};
        }
    }
    std::string wr(const Insn& I, int i, const std::string& v) {
        const auto& o = I.op[i];
        if (o.type == ZYDIS_OPERAND_TYPE_MEMORY) return memWr(ea(I, i), o.size, v);
        if (o.type != ZYDIS_OPERAND_TYPE_REGISTER) throw Unsupported{"write to non-register"};
        GprInfo g;
        if (!gpr(o.reg.value, g)) throw Unsupported{std::string("write register ") + ZydisRegisterGetString(o.reg.value)};
        std::string r = "c->r[" + std::to_string(g.idx) + "]";
        if (g.high8) return r + " = (" + r + " & ~0xff00ull) | ((uint64_t)(uint8_t)(" + v + ") << 8);";
        if (g.bits == 64) return r + " = (uint64_t)(" + v + ");";
        if (g.bits == 32) return r + " = (uint64_t)(uint32_t)(" + v + ");";
        if (g.bits == 16) return r + " = (" + r + " & ~0xffffull) | (uint64_t)(uint16_t)(" + v + ");";
        return r + " = (" + r + " & ~0xffull) | (uint64_t)(uint8_t)(" + v + ");";
    }
    static std::string sext(const std::string& v, int bits) { return "NSCM_SEXT(" + v + ", " + std::to_string(bits) + ")"; }
    static std::string mask(int bits) { return bits >= 64 ? "~0ull" : hex((1ull << bits) - 1) + "ull"; }
    static std::string utype(int bits) { return bits == 8 ? "uint8_t" : bits == 16 ? "uint16_t" : bits == 32 ? "uint32_t" : "uint64_t"; }

    // Operand XMM sumber → statement yang mendefinisikan `nscm_xmm s`.
    std::string xsrc(const Insn& I, int i, const char* name = "s") {
        const auto& o = I.op[i];
        std::string n = name;
        if (o.type == ZYDIS_OPERAND_TYPE_REGISTER) {
            int x = xmmIdx(o.reg.value);
            if (x >= 0) return "nscm_xmm " + n + " = c->x[" + std::to_string(x) + "];";
            GprInfo g;
            if (gpr(o.reg.value, g)) return "nscm_xmm " + n + "; memset(&" + n + ", 0, 16); " + n + ".q[0] = " + rd(I, i) + ";";
            throw Unsupported{std::string("vector register ") + ZydisRegisterGetString(o.reg.value)};
        }
        if (o.type == ZYDIS_OPERAND_TYPE_MEMORY) {
            std::string a = ea(I, i);
            if (o.size == 128) return "nscm_xmm " + n + " = nscm_rdx128(" + a + ");";
            std::string s = "nscm_xmm " + n + "; memset(&" + n + ", 0, 16); ";
            switch (o.size) {
            case 8: return s + n + ".b[0] = nscm_rd8(" + a + ");";
            case 16: return s + n + ".w[0] = nscm_rd16(" + a + ");";
            case 32: return s + n + ".d[0] = nscm_rd32(" + a + ");";
            case 64: return s + n + ".q[0] = nscm_rd64(" + a + ");";
            }
            throw Unsupported{"xmm memory size " + std::to_string(o.size)};
        }
        if (o.type == ZYDIS_OPERAND_TYPE_IMMEDIATE) return "nscm_xmm " + n + "; memset(&" + n + ", 0, 16); " + n + ".q[0] = " + rd(I, i) + ";";
        throw Unsupported{"xmm operand"};
    }
    std::string xdst(const Insn& I, int i) {
        int x = I.op[i].type == ZYDIS_OPERAND_TYPE_REGISTER ? xmmIdx(I.op[i].reg.value) : -1;
        if (x < 0) throw Unsupported{"xmm destination"};
        return "c->x[" + std::to_string(x) + "]";
    }
    int imm8(const Insn& I, int i) {
        if (I.op[i].type != ZYDIS_OPERAND_TYPE_IMMEDIATE) throw Unsupported{"expected imm8"};
        return (int)(I.op[i].imm.value.u & 0xff);
    }

    // ------------------------------------------------------------------ lifting

    std::string condOf(ZydisMnemonic m, const char* prefix) {
        std::string s = ZydisMnemonicGetString(m);
        s = s.substr(strlen(prefix));
        for (auto& ch : s) ch = (char)toupper((unsigned char)ch);
        static const std::set<std::string> ok = {"O", "NO", "B", "NB", "Z", "NZ", "BE", "NBE", "S", "NS", "P", "NP", "L", "NL", "LE", "NLE"};
        if (!ok.count(s)) throw Unsupported{"condition " + s};
        return "NSCM_CC_" + s + "(c)";
    }

    std::string jumpTo(const Func& f, const Insn& I, uint32_t t) {
        if (f.tailJumps.count(I.rva)) {
            if (funcs.count(t) || entries.count(t)) return fname(t) + "(c); return;";
            return "nscm_dispatch(c, NSCM_VA(" + hex(t) + ")); return;";
        }
        return "goto " + lbl(t) + ";";
    }

    bool isMem(const Insn& I, int i) const { return I.op[i].type == ZYDIS_OPERAND_TYPE_MEMORY; }

    std::string lift(Func& f, const Insn& I) {
        const auto m = I.in.mnemonic;
        const int nv = I.in.operand_count_visible;
        const int N = nv ? I.op[0].size : I.in.operand_width;
        const bool lock = I.in.attributes & ZYDIS_ATTRIB_HAS_LOCK;
        std::ostringstream o;
        const std::string M = mask(N);
        const std::string NS = std::to_string(N);

        if (I.in.encoding != ZYDIS_INSTRUCTION_ENCODING_LEGACY) { st.avx++; throw Unsupported{"AVX/VEX"}; }
        if (I.in.meta.category == ZYDIS_CATEGORY_X87_ALU || I.in.meta.isa_set == ZYDIS_ISA_SET_X87) { st.x87++; throw Unsupported{"x87"}; }

        auto alu = [&](const char* op, bool write, bool isSub, int carry /*0 none,1 adc,2 sbb*/) {
            std::string b = rd(I, 1, N);
            if (I.op[1].type == ZYDIS_OPERAND_TYPE_REGISTER || isMem(I, 1)) b = rd(I, 1);
            if (lock && isMem(I, 0) && !carry && write) {
                std::string ty = utype(N), fn;
                if (std::string(op) == "+") fn = "__atomic_fetch_add";
                else if (std::string(op) == "-") fn = "__atomic_fetch_sub";
                else if (std::string(op) == "&") fn = "__atomic_fetch_and";
                else if (std::string(op) == "|") fn = "__atomic_fetch_or";
                else fn = "__atomic_fetch_xor";
                o << "{ uint64_t b = " << b << "; uint64_t a = (uint64_t)" << fn << "((" << ty << "*)NSCM_P(" << ea(I, 0) << "), (" << ty
                  << ")b, __ATOMIC_SEQ_CST); uint64_t r = (a " << op << " b) & " << M << "; ";
            } else {
                o << "{ uint64_t a = " << rd(I, 0) << ", b = " << b << "; uint64_t r = (a " << op << " b";
                if (carry) o << (carry == 1 ? " + c->cf" : " - c->cf");
                o << ") & " << M << "; ";
            }
            std::string cin = carry ? "c->cf" : "0";
            if (std::string(op) == "+") o << "nscm_fl_add(c, a, b, r, " << NS << ", " << cin << "); ";
            else if (isSub) o << "nscm_fl_sub(c, a, b, r, " << NS << ", " << cin << "); ";
            else o << "nscm_fl_logic(c, r, " << NS << "); ";
            if (write && !(lock && isMem(I, 0) && !carry)) o << wr(I, 0, "r");
            o << " }";
        };

        switch (m) {
        case ZYDIS_MNEMONIC_NOP: case ZYDIS_MNEMONIC_PAUSE: case ZYDIS_MNEMONIC_ENDBR64: case ZYDIS_MNEMONIC_LFENCE:
        case ZYDIS_MNEMONIC_SFENCE: case ZYDIS_MNEMONIC_PREFETCHT0: case ZYDIS_MNEMONIC_PREFETCHT1: case ZYDIS_MNEMONIC_PREFETCHT2:
        case ZYDIS_MNEMONIC_PREFETCHNTA: case ZYDIS_MNEMONIC_PREFETCHW: case ZYDIS_MNEMONIC_PREFETCH:
            return "/* nop */";
        case ZYDIS_MNEMONIC_MFENCE: return "__atomic_thread_fence(__ATOMIC_SEQ_CST);";
        case ZYDIS_MNEMONIC_INT3: return "nscm_trap(c, " + hex(I.rva) + ", \"int3\");";
        case ZYDIS_MNEMONIC_UD2: return "nscm_trap(c, " + hex(I.rva) + ", \"ud2\");";
        case ZYDIS_MNEMONIC_HLT: return "nscm_trap(c, " + hex(I.rva) + ", \"hlt\");";
        case ZYDIS_MNEMONIC_INT: return "nscm_trap(c, " + hex(I.rva) + ", \"int " + hex(I.op[0].imm.value.u) + " (__fastfail?)\");";
        case ZYDIS_MNEMONIC_CPUID: return "nscm_cpuid(c);";
        case ZYDIS_MNEMONIC_RDTSC: return "nscm_rdtsc(c);";
        case ZYDIS_MNEMONIC_XGETBV: return "nscm_xgetbv(c);";

        case ZYDIS_MNEMONIC_MOV:
            if (I.op[0].type == ZYDIS_OPERAND_TYPE_REGISTER && ZydisRegisterGetClass(I.op[0].reg.value) == ZYDIS_REGCLASS_SEGMENT) throw Unsupported{"mov sreg"};
            return wr(I, 0, rd(I, 1, N));
        case ZYDIS_MNEMONIC_MOVZX: return wr(I, 0, rd(I, 1));
        case ZYDIS_MNEMONIC_MOVSX: case ZYDIS_MNEMONIC_MOVSXD: return wr(I, 0, sext(rd(I, 1), I.op[1].size));
        case ZYDIS_MNEMONIC_LEA: return wr(I, 0, ea(I, 1));
        case ZYDIS_MNEMONIC_MOVBE: return wr(I, 0, "nscm_bswap(" + rd(I, 1) + ", " + NS + ")");
        case ZYDIS_MNEMONIC_MOVNTI: return wr(I, 0, rd(I, 1));

        case ZYDIS_MNEMONIC_XCHG:
            if (isMem(I, 0) || isMem(I, 1)) {
                int mi = isMem(I, 0) ? 0 : 1, ri = 1 - mi;
                o << "{ uint64_t v = (uint64_t)__atomic_exchange_n((" << utype(N) << "*)NSCM_P(" << ea(I, mi) << "), (" << utype(N) << ")" << rd(I, ri)
                  << ", __ATOMIC_SEQ_CST); " << wr(I, ri, "v") << " }";
                return o.str();
            }
            o << "{ uint64_t a = " << rd(I, 0) << ", b = " << rd(I, 1) << "; " << wr(I, 0, "b") << " " << wr(I, 1, "a") << " }";
            return o.str();

        case ZYDIS_MNEMONIC_PUSH:
            if (N != 64) throw Unsupported{"push " + NS};
            return "{ uint64_t v = " + (I.op[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE ? hex((uint64_t)I.op[0].imm.value.s) + "ull" : rd(I, 0)) + "; nscm_push(c, v); }";
        case ZYDIS_MNEMONIC_POP:
            if (N != 64) throw Unsupported{"pop " + NS};
            return "{ uint64_t v = nscm_pop(c); " + wr(I, 0, "v") + " }";
        case ZYDIS_MNEMONIC_PUSHFQ: return "nscm_push(c, nscm_rflags(c));";
        case ZYDIS_MNEMONIC_POPFQ: return "nscm_set_rflags(c, nscm_pop(c));";
        case ZYDIS_MNEMONIC_LAHF:
            return "c->r[0] = (c->r[0] & ~0xff00ull) | ((uint64_t)((c->sf << 7) | (c->zf << 6) | (c->af << 4) | (c->pf << 2) | 2 | c->cf) << 8);";
        case ZYDIS_MNEMONIC_SAHF:
            return "{ uint64_t f = (c->r[0] >> 8) & 0xff; c->sf = (f >> 7) & 1; c->zf = (f >> 6) & 1; c->af = (f >> 4) & 1; c->pf = (f >> 2) & 1; c->cf = f & 1; }";
        case ZYDIS_MNEMONIC_CLC: return "c->cf = 0;";
        case ZYDIS_MNEMONIC_STC: return "c->cf = 1;";
        case ZYDIS_MNEMONIC_CMC: return "c->cf ^= 1;";
        case ZYDIS_MNEMONIC_CLD: return "c->df = 0;";
        case ZYDIS_MNEMONIC_STD: return "c->df = 1;";

        case ZYDIS_MNEMONIC_ADD: alu("+", true, false, 0); return o.str();
        case ZYDIS_MNEMONIC_ADC: alu("+", true, false, 1); return o.str();
        case ZYDIS_MNEMONIC_SUB: alu("-", true, true, 0); return o.str();
        case ZYDIS_MNEMONIC_SBB: alu("-", true, true, 2); return o.str();
        case ZYDIS_MNEMONIC_CMP: alu("-", false, true, 0); return o.str();
        case ZYDIS_MNEMONIC_AND: alu("&", true, false, 0); return o.str();
        case ZYDIS_MNEMONIC_OR: alu("|", true, false, 0); return o.str();
        case ZYDIS_MNEMONIC_XOR: alu("^", true, false, 0); return o.str();
        case ZYDIS_MNEMONIC_TEST: alu("&", false, false, 0); return o.str();

        case ZYDIS_MNEMONIC_INC: case ZYDIS_MNEMONIC_DEC: {
            const char* op = m == ZYDIS_MNEMONIC_INC ? "+" : "-";
            o << "{ uint8_t cf = c->cf; ";
            if (lock && isMem(I, 0))
                o << "uint64_t a = (uint64_t)" << (m == ZYDIS_MNEMONIC_INC ? "__atomic_fetch_add" : "__atomic_fetch_sub") << "((" << utype(N)
                  << "*)NSCM_P(" << ea(I, 0) << "), 1, __ATOMIC_SEQ_CST); ";
            else
                o << "uint64_t a = " << rd(I, 0) << "; ";
            o << "uint64_t r = (a " << op << " 1) & " << M << "; ";
            o << (m == ZYDIS_MNEMONIC_INC ? "nscm_fl_add" : "nscm_fl_sub") << "(c, a, 1, r, " << NS << ", 0); c->cf = cf; ";
            if (!(lock && isMem(I, 0))) o << wr(I, 0, "r");
            o << " }";
            return o.str();
        }
        case ZYDIS_MNEMONIC_NEG:
            o << "{ uint64_t a = " << rd(I, 0) << "; uint64_t r = (0 - a) & " << M << "; nscm_fl_sub(c, 0, a, r, " << NS
              << ", 0); c->cf = (a & " << M << ") != 0; " << wr(I, 0, "r") << " }";
            return o.str();
        case ZYDIS_MNEMONIC_NOT: return wr(I, 0, "~" + rd(I, 0));

        case ZYDIS_MNEMONIC_IMUL:
            if (nv == 1) return "nscm_imul1(c, " + rd(I, 0) + ", " + NS + ");";
            if (nv == 2) return "{ uint64_t r = nscm_imul2(c, " + rd(I, 0) + ", " + rd(I, 1) + ", " + NS + "); " + wr(I, 0, "r") + " }";
            return "{ uint64_t r = nscm_imul2(c, " + rd(I, 1) + ", " + rd(I, 2, N) + ", " + NS + "); " + wr(I, 0, "r") + " }";
        case ZYDIS_MNEMONIC_MUL: return "nscm_mul1(c, " + rd(I, 0) + ", " + NS + ");";
        case ZYDIS_MNEMONIC_DIV: return "nscm_div1(c, " + rd(I, 0) + ", " + NS + ", " + hex(I.rva) + ");";
        case ZYDIS_MNEMONIC_IDIV: return "nscm_idiv1(c, " + rd(I, 0) + ", " + NS + ", " + hex(I.rva) + ");";

        case ZYDIS_MNEMONIC_CBW: return "c->r[0] = (c->r[0] & ~0xffffull) | (uint64_t)(uint16_t)(int16_t)(int8_t)c->r[0];";
        case ZYDIS_MNEMONIC_CWDE: return "c->r[0] = (uint64_t)(uint32_t)(int32_t)(int16_t)c->r[0];";
        case ZYDIS_MNEMONIC_CDQE: return "c->r[0] = (uint64_t)(int64_t)(int32_t)c->r[0];";
        case ZYDIS_MNEMONIC_CWD: return "c->r[2] = (c->r[2] & ~0xffffull) | (((int16_t)c->r[0] < 0) ? 0xffffull : 0);";
        case ZYDIS_MNEMONIC_CDQ: return "c->r[2] = ((int32_t)c->r[0] < 0) ? 0xffffffffull : 0;";
        case ZYDIS_MNEMONIC_CQO: return "c->r[2] = ((int64_t)c->r[0] < 0) ? ~0ull : 0;";

        case ZYDIS_MNEMONIC_SHL: case ZYDIS_MNEMONIC_SHR: case ZYDIS_MNEMONIC_SAR:
        case ZYDIS_MNEMONIC_ROL: case ZYDIS_MNEMONIC_ROR: {
            const char* fn = m == ZYDIS_MNEMONIC_SHL ? "nscm_shl" : m == ZYDIS_MNEMONIC_SHR ? "nscm_shr"
                           : m == ZYDIS_MNEMONIC_SAR ? "nscm_sar" : m == ZYDIS_MNEMONIC_ROL ? "nscm_rol" : "nscm_ror";
            std::string cnt = nv >= 2 ? rd(I, 1) : "1";
            o << "{ unsigned n = (unsigned)(" << cnt << ") & " << (N == 64 ? "63" : "31") << "; uint64_t r = " << fn << "(c, " << rd(I, 0) << ", n, "
              << NS << "); " << wr(I, 0, "r") << " }";
            return o.str();
        }
        case ZYDIS_MNEMONIC_SHLD: case ZYDIS_MNEMONIC_SHRD:
            o << "{ unsigned n = (unsigned)(" << rd(I, 2) << ") & " << (N == 64 ? "63" : "31") << "; uint64_t r = "
              << (m == ZYDIS_MNEMONIC_SHLD ? "nscm_shld" : "nscm_shrd") << "(c, " << rd(I, 0) << ", " << rd(I, 1) << ", n, " << NS << "); "
              << wr(I, 0, "r") << " }";
            return o.str();

        case ZYDIS_MNEMONIC_BT: case ZYDIS_MNEMONIC_BTS: case ZYDIS_MNEMONIC_BTR: case ZYDIS_MNEMONIC_BTC: {
            bool regOff = I.op[1].type == ZYDIS_OPERAND_TYPE_REGISTER;
            if (isMem(I, 0) && regOff) {
                int sh = N == 64 ? 6 : N == 32 ? 5 : 4;
                o << "{ int64_t off = (int64_t)" << sext(rd(I, 1), N) << "; uint64_t ad = " << ea(I, 0) << " + (uint64_t)((off >> " << sh << ") * "
                  << N / 8 << "); unsigned bit = (unsigned)(off & " << (N - 1) << "); uint64_t v = " << memRd("ad", N) << "; c->cf = (v >> bit) & 1; ";
                if (m == ZYDIS_MNEMONIC_BTS) o << memWr("ad", N, "v | (1ull << bit)");
                if (m == ZYDIS_MNEMONIC_BTR) o << memWr("ad", N, "v & ~(1ull << bit)");
                if (m == ZYDIS_MNEMONIC_BTC) o << memWr("ad", N, "v ^ (1ull << bit)");
                o << " }";
                return o.str();
            }
            o << "{ unsigned bit = (unsigned)(" << rd(I, 1) << ") & " << (N - 1) << "; uint64_t v = " << rd(I, 0) << "; c->cf = (v >> bit) & 1; ";
            if (m == ZYDIS_MNEMONIC_BTS) o << wr(I, 0, "v | (1ull << bit)");
            if (m == ZYDIS_MNEMONIC_BTR) o << wr(I, 0, "v & ~(1ull << bit)");
            if (m == ZYDIS_MNEMONIC_BTC) o << wr(I, 0, "v ^ (1ull << bit)");
            o << " }";
            return o.str();
        }
        case ZYDIS_MNEMONIC_BSF: return "{ uint64_t r = nscm_bsf(c, " + rd(I, 0) + ", " + rd(I, 1) + ", " + NS + "); " + wr(I, 0, "r") + " }";
        case ZYDIS_MNEMONIC_BSR: return "{ uint64_t r = nscm_bsr(c, " + rd(I, 0) + ", " + rd(I, 1) + ", " + NS + "); " + wr(I, 0, "r") + " }";
        case ZYDIS_MNEMONIC_TZCNT: return "{ uint64_t r = nscm_tzcnt(c, " + rd(I, 1) + ", " + NS + "); " + wr(I, 0, "r") + " }";
        case ZYDIS_MNEMONIC_LZCNT: return "{ uint64_t r = nscm_lzcnt(c, " + rd(I, 1) + ", " + NS + "); " + wr(I, 0, "r") + " }";
        case ZYDIS_MNEMONIC_POPCNT: return "{ uint64_t r = nscm_popcnt(c, " + rd(I, 1) + ", " + NS + "); " + wr(I, 0, "r") + " }";
        case ZYDIS_MNEMONIC_BSWAP: return wr(I, 0, "nscm_bswap(" + rd(I, 0) + ", " + NS + ")");

        case ZYDIS_MNEMONIC_XADD:
            if (isMem(I, 0)) {
                o << "{ uint64_t b = " << rd(I, 1) << "; uint64_t a = (uint64_t)__atomic_fetch_add((" << utype(N) << "*)NSCM_P(" << ea(I, 0) << "), ("
                  << utype(N) << ")b, __ATOMIC_SEQ_CST); uint64_t r = (a + b) & " << M << "; nscm_fl_add(c, a, b, r, " << NS << ", 0); " << wr(I, 1, "a") << " }";
                return o.str();
            }
            o << "{ uint64_t a = " << rd(I, 0) << ", b = " << rd(I, 1) << "; uint64_t r = (a + b) & " << M << "; nscm_fl_add(c, a, b, r, " << NS
              << ", 0); " << wr(I, 1, "a") << " " << wr(I, 0, "r") << " }";
            return o.str();
        case ZYDIS_MNEMONIC_CMPXCHG: {
            std::string acc = N == 64 ? "c->r[0]" : "(c->r[0] & " + M + ")";
            if (isMem(I, 0)) {
                o << "{ " << utype(N) << " exp = (" << utype(N) << ")c->r[0]; uint64_t a = exp; int ok = __atomic_compare_exchange_n((" << utype(N)
                  << "*)NSCM_P(" << ea(I, 0) << "), &exp, (" << utype(N) << ")" << rd(I, 1)
                  << ", 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); uint64_t d = exp; nscm_fl_sub(c, a, d, (a - d) & " << M << ", " << NS << ", 0); ";
            } else {
                o << "{ uint64_t a = " << acc << ", d = " << rd(I, 0) << "; int ok = a == d; nscm_fl_sub(c, a, d, (a - d) & " << M << ", " << NS
                  << ", 0); if (ok) { " << wr(I, 0, rd(I, 1)) << " } ";
            }
            if (N == 64) o << "if (!ok) c->r[0] = d; }";
            else if (N == 32) o << "if (!ok) c->r[0] = (uint32_t)d; }";
            else o << "if (!ok) c->r[0] = (c->r[0] & ~" << M << ") | d; }";
            return o.str();
        }
        case ZYDIS_MNEMONIC_CMPXCHG16B:
            o << "{ unsigned __int128* p = (unsigned __int128*)NSCM_P(" << ea(I, 0) << "); unsigned __int128 exp = ((unsigned __int128)c->r[2] << 64) | c->r[0]; "
              << "unsigned __int128 des = ((unsigned __int128)c->r[1] << 64) | c->r[3]; unsigned __int128 old = __sync_val_compare_and_swap(p, exp, des); "
              << "c->zf = old == exp; if (!c->zf) { c->r[0] = (uint64_t)old; c->r[2] = (uint64_t)(old >> 64); } }";
            return o.str();

        case ZYDIS_MNEMONIC_MOVSB: case ZYDIS_MNEMONIC_MOVSW: case ZYDIS_MNEMONIC_MOVSQ:
        case ZYDIS_MNEMONIC_STOSB: case ZYDIS_MNEMONIC_STOSW: case ZYDIS_MNEMONIC_STOSD: case ZYDIS_MNEMONIC_STOSQ:
        case ZYDIS_MNEMONIC_LODSB: case ZYDIS_MNEMONIC_LODSW: case ZYDIS_MNEMONIC_LODSD: case ZYDIS_MNEMONIC_LODSQ:
        case ZYDIS_MNEMONIC_CMPSB: case ZYDIS_MNEMONIC_CMPSW: case ZYDIS_MNEMONIC_CMPSQ:
        case ZYDIS_MNEMONIC_SCASB: case ZYDIS_MNEMONIC_SCASW: case ZYDIS_MNEMONIC_SCASD: case ZYDIS_MNEMONIC_SCASQ:
            return stringOp(I);
        case ZYDIS_MNEMONIC_MOVSD:
            if (I.in.meta.category == ZYDIS_CATEGORY_STRINGOP) return stringOp(I);
            return sseMov(I, 64);
        case ZYDIS_MNEMONIC_CMPSD:
            if (I.in.meta.category == ZYDIS_CATEGORY_STRINGOP) return stringOp(I);
            return "{ " + xsrc(I, 1) + " nscm_cmpsd(&" + xdst(I, 0) + ", &s, " + std::to_string(imm8(I, 2)) + "); }";

        case ZYDIS_MNEMONIC_RET: {
            uint64_t imm = nv >= 1 && I.op[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE ? I.op[0].imm.value.u : 0;
            return "c->r[4] += " + std::to_string(8 + imm) + "; return;";
        }
        case ZYDIS_MNEMONIC_CALL: {
            uint64_t t;
            if (I.op[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE && target(I, t)) {
                if (!funcs.count((uint32_t)t) && !entries.count((uint32_t)t))
                    return "nscm_push(c, NSCM_VA(" + hex(I.next()) + ")); nscm_dispatch(c, NSCM_VA(" + hex(t) + "));";
                return "nscm_push(c, NSCM_VA(" + hex(I.next()) + ")); " + fname((uint32_t)t) + "(c);";
            }
            st.indirectCalls++;
            return "{ uint64_t t = " + rd(I, 0) + "; nscm_push(c, NSCM_VA(" + hex(I.next()) + ")); nscm_dispatch(c, t); }";
        }
        case ZYDIS_MNEMONIC_JMP: {
            uint64_t t;
            if (I.op[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE && target(I, t)) return jumpTo(f, I, (uint32_t)t);
            st.indirectJumps++;
            return "nscm_jt = " + rd(I, 0) + "; goto L_indirect;";
        }
        case ZYDIS_MNEMONIC_JRCXZ: case ZYDIS_MNEMONIC_JECXZ: {
            uint64_t t; target(I, t);
            return std::string("if (") + (m == ZYDIS_MNEMONIC_JRCXZ ? "c->r[1] == 0" : "(uint32_t)c->r[1] == 0") + ") { " + jumpTo(f, I, (uint32_t)t) + " }";
        }
        case ZYDIS_MNEMONIC_LOOP: {
            uint64_t t; target(I, t);
            return "if (--c->r[1] != 0) { " + jumpTo(f, I, (uint32_t)t) + " }";
        }
        default: break;
        }

        std::string mn = ZydisMnemonicGetString(m);
        if (I.in.meta.category == ZYDIS_CATEGORY_COND_BR && mn[0] == 'j') {
            uint64_t t; target(I, t);
            return "if (" + condOf(m, "j") + ") { " + jumpTo(f, I, (uint32_t)t) + " }";
        }
        if (mn.rfind("set", 0) == 0 && I.in.meta.category == ZYDIS_CATEGORY_SETCC) return wr(I, 0, condOf(m, "set"));
        if (mn.rfind("cmov", 0) == 0 && I.in.meta.category == ZYDIS_CATEGORY_CMOV) {
            return "{ uint64_t v = " + condOf(m, "cmov") + " ? " + rd(I, 1) + " : " + rd(I, 0) + "; " + wr(I, 0, "v") + " }";
        }
        return liftSse(I, mn);
    }

    std::string stringOp(const Insn& I) {
        std::string mn = ZydisMnemonicGetString(I.in.mnemonic);
        char sz = mn.back();
        int size = sz == 'b' ? 1 : sz == 'w' ? 2 : sz == 'd' ? 4 : 8;
        int rep = 0;
        if (I.in.attributes & ZYDIS_ATTRIB_HAS_REP) rep = 1;
        if (I.in.attributes & ZYDIS_ATTRIB_HAS_REPE) rep = 1;
        if (I.in.attributes & ZYDIS_ATTRIB_HAS_REPNE) rep = 2;
        std::string base = mn.substr(0, 4);
        return "nscm_rep_" + base + "(c, " + std::to_string(size) + ", " + std::to_string(rep) + ");";
    }

    std::string sseMov(const Insn& I, int lane) {
        // movss / movsd (SSE): reg<-reg: lane rendah saja; reg<-mem: zero-extend; mem<-reg: simpan lane rendah.
        std::string fld = lane == 32 ? "d[0]" : "q[0]";
        if (isMem(I, 0)) return (lane == 32 ? memWr(ea(I, 0), 32, xdst(I, 1) + ".d[0]") : memWr(ea(I, 0), 64, xdst(I, 1) + ".q[0]"));
        if (isMem(I, 1)) return "{ " + xsrc(I, 1) + " " + xdst(I, 0) + " = s; }";
        return xdst(I, 0) + "." + fld + " = " + xdst(I, 1) + "." + fld + ";";
    }

    std::string liftSse(const Insn& I, const std::string& mn) {
        static const std::set<std::string> binary = {
            "addps", "subps", "mulps", "divps", "minps", "maxps", "addpd", "subpd", "mulpd", "divpd", "minpd", "maxpd",
            "addss", "subss", "mulss", "divss", "minss", "maxss", "addsd", "subsd", "mulsd", "divsd", "minsd", "maxsd",
            "sqrtss", "sqrtsd", "sqrtps", "sqrtpd", "rcpps", "rsqrtps", "rcpss", "rsqrtss",
            "andps", "andnps", "orps", "xorps", "andpd", "andnpd", "orpd", "xorpd", "pand", "pandn", "por", "pxor",
            "unpcklps", "unpckhps", "unpcklpd", "unpckhpd", "punpcklbw", "punpckhbw", "punpcklwd", "punpckhwd",
            "punpckldq", "punpckhdq", "punpcklqdq", "punpckhqdq", "paddb", "paddw", "paddd", "paddq", "psubb", "psubw", "psubd", "psubq",
            "pcmpeqb", "pcmpeqw", "pcmpeqd", "pcmpgtb", "pcmpgtw", "pcmpgtd", "pminub", "pmaxub", "pminsw", "pmaxsw",
            "pminsd", "pmaxsd", "pminud", "pmaxud", "pmullw", "pmulld", "pmuludq", "pmulhw", "pmulhuw", "pmaddwd", "psadbw",
            "pavgb", "pavgw", "packsswb", "packuswb", "packssdw", "packusdw", "paddsb", "psubsb", "paddusb", "psubusb",
            "paddsw", "psubsw", "paddusw", "psubusw", "cvtdq2ps", "cvttps2dq", "cvtps2dq", "cvtdq2pd", "cvtps2pd", "cvtpd2ps",
            "cvttpd2dq", "cvtss2sd", "cvtsd2ss"};
        static const std::set<std::string> withImm = {"shufps", "shufpd", "pshufd", "pshuflw", "pshufhw", "cmpps", "cmppd", "cmpss"};
        static const std::set<std::string> full = {"movaps", "movups", "movapd", "movupd", "movdqa", "movdqu", "lddqu", "movntps", "movntpd", "movntdq"};
        std::ostringstream o;
        if (binary.count(mn)) return "{ " + xsrc(I, 1) + " nscm_" + mn + "(&" + xdst(I, 0) + ", &s); }";
        if (withImm.count(mn)) return "{ " + xsrc(I, 1) + " nscm_" + mn + "(&" + xdst(I, 0) + ", &s, " + std::to_string(imm8(I, 2)) + "); }";
        if (full.count(mn)) {
            if (isMem(I, 0)) return "nscm_wrx128(" + ea(I, 0) + ", &" + xdst(I, 1) + ");";
            return "{ " + xsrc(I, 1) + " " + xdst(I, 0) + " = s; }";
        }
        if (mn == "movss") return sseMov(I, 32);
        if (mn == "movd" || mn == "movq") {
            int bits = mn == "movd" ? 32 : 64;
            bool dstX = I.op[0].type == ZYDIS_OPERAND_TYPE_REGISTER && xmmIdx(I.op[0].reg.value) >= 0;
            if (dstX) {
                if (I.op[1].type == ZYDIS_OPERAND_TYPE_REGISTER && xmmIdx(I.op[1].reg.value) >= 0)
                    return "{ uint64_t v = " + xdst(I, 1) + ".q[0]; " + xdst(I, 0) + ".q[0] = v; " + xdst(I, 0) + ".q[1] = 0; }";
                return "{ uint64_t v = " + rd(I, 1) + "; " + xdst(I, 0) + ".q[0] = v; " + xdst(I, 0) + ".q[1] = 0; }";
            }
            if (I.op[1].type == ZYDIS_OPERAND_TYPE_REGISTER && xmmIdx(I.op[1].reg.value) >= 0)
                return wr(I, 0, bits == 32 ? "(uint64_t)" + xdst(I, 1) + ".d[0]" : xdst(I, 1) + ".q[0]");
            throw Unsupported{mn + " (MMX)"};
        }
        if (mn == "movlps" || mn == "movlpd") {
            if (isMem(I, 0)) return memWr(ea(I, 0), 64, xdst(I, 1) + ".q[0]");
            return xdst(I, 0) + ".q[0] = nscm_rd64(" + ea(I, 1) + ");";
        }
        if (mn == "movhps" || mn == "movhpd") {
            if (isMem(I, 0)) return memWr(ea(I, 0), 64, xdst(I, 1) + ".q[1]");
            return xdst(I, 0) + ".q[1] = nscm_rd64(" + ea(I, 1) + ");";
        }
        if (mn == "movlhps") return xdst(I, 0) + ".q[1] = " + xdst(I, 1) + ".q[0];";
        if (mn == "movhlps") return xdst(I, 0) + ".q[0] = " + xdst(I, 1) + ".q[1];";
        if (mn == "movddup") return "{ " + xsrc(I, 1) + " " + xdst(I, 0) + ".q[0] = s.q[0]; " + xdst(I, 0) + ".q[1] = s.q[0]; }";
        if (mn == "movsldup") return "{ " + xsrc(I, 1) + " nscm_xmm r; r.d[0] = r.d[1] = s.d[0]; r.d[2] = r.d[3] = s.d[2]; " + xdst(I, 0) + " = r; }";
        if (mn == "movshdup") return "{ " + xsrc(I, 1) + " nscm_xmm r; r.d[0] = r.d[1] = s.d[1]; r.d[2] = r.d[3] = s.d[3]; " + xdst(I, 0) + " = r; }";
        if (mn == "movmskps" || mn == "movmskpd" || mn == "pmovmskb") return wr(I, 0, "(uint64_t)nscm_" + mn + "(&" + xdst(I, 1) + ")");
        if (mn == "cvtsi2ss" || mn == "cvtsi2sd") {
            int sb = I.op[1].size;
            std::string v = sb == 64 ? "(int64_t)" + rd(I, 1) : "(int32_t)" + rd(I, 1);
            return xdst(I, 0) + (mn == "cvtsi2ss" ? ".f[0] = (float)(" : ".g[0] = (double)(") + v + ");";
        }
        if (mn == "cvttss2si" || mn == "cvtss2si" || mn == "cvttsd2si" || mn == "cvtsd2si") {
            bool single = mn.find("ss") != std::string::npos;
            bool tr = mn[3] == 't';
            return "{ " + xsrc(I, 1) + " " + wr(I, 0, "nscm_cvt_f2i(" + std::string(single ? "s.f[0]" : "s.g[0]") + ", " + std::to_string(I.op[0].size) + ", " + (tr ? "1" : "0") + ")") + " }";
        }
        if (mn == "ucomiss" || mn == "comiss") return "{ " + xsrc(I, 1) + " nscm_ucomis(c, " + xdst(I, 0) + ".f[0], s.f[0]); }";
        if (mn == "ucomisd" || mn == "comisd") return "{ " + xsrc(I, 1) + " nscm_ucomis(c, " + xdst(I, 0) + ".g[0], s.g[0]); }";
        if (mn == "psllw" || mn == "pslld" || mn == "psllq" || mn == "psrlw" || mn == "psrld" || mn == "psrlq" || mn == "psraw" || mn == "psrad") {
            if (I.op[1].type == ZYDIS_OPERAND_TYPE_IMMEDIATE) return "nscm_" + mn + "(&" + xdst(I, 0) + ", " + std::to_string(imm8(I, 1)) + ");";
            return "{ " + xsrc(I, 1) + " nscm_" + mn + "(&" + xdst(I, 0) + ", s.q[0]); }";
        }
        if (mn == "pslldq" || mn == "psrldq") return "nscm_" + mn + "(&" + xdst(I, 0) + ", " + std::to_string(imm8(I, 1)) + ");";
        if (mn == "pextrw") return wr(I, 0, "(uint64_t)" + xdst(I, 1) + ".w[" + std::to_string(imm8(I, 2) & 7) + "]");
        if (mn == "pinsrw") return xdst(I, 0) + ".w[" + std::to_string(imm8(I, 2) & 7) + "] = (uint16_t)" + rd(I, 1) + ";";
        if (mn == "pextrb") return wr(I, 0, "(uint64_t)" + xdst(I, 1) + ".b[" + std::to_string(imm8(I, 2) & 15) + "]");
        if (mn == "pextrd" || mn == "extractps") return wr(I, 0, "(uint64_t)" + xdst(I, 1) + ".d[" + std::to_string(imm8(I, 2) & 3) + "]");
        if (mn == "pextrq") return wr(I, 0, xdst(I, 1) + ".q[" + std::to_string(imm8(I, 2) & 1) + "]");
        if (mn == "pinsrb") return xdst(I, 0) + ".b[" + std::to_string(imm8(I, 2) & 15) + "] = (uint8_t)" + rd(I, 1) + ";";
        if (mn == "pinsrd") return xdst(I, 0) + ".d[" + std::to_string(imm8(I, 2) & 3) + "] = (uint32_t)" + rd(I, 1) + ";";
        if (mn == "pinsrq") return xdst(I, 0) + ".q[" + std::to_string(imm8(I, 2) & 1) + "] = " + rd(I, 1) + ";";
        if (mn == "insertps") {
            int imm = imm8(I, 2);
            o << "{ " << xsrc(I, 1) << " uint32_t v = " << (isMem(I, 1) ? "s.d[0]" : "s.d[" + std::to_string((imm >> 6) & 3) + "]") << "; "
              << xdst(I, 0) << ".d[" << ((imm >> 4) & 3) << "] = v; ";
            for (int k = 0; k < 4; k++) if (imm & (1 << k)) o << xdst(I, 0) << ".d[" << k << "] = 0; ";
            o << "}";
            return o.str();
        }
        if (mn == "roundss" || mn == "roundsd" || mn == "roundps" || mn == "roundpd") {
            int imm = imm8(I, 2);
            std::string d = xdst(I, 0);
            if (mn == "roundss") return "{ " + xsrc(I, 1) + " " + d + ".f[0] = (float)nscm_round(s.f[0], " + std::to_string(imm) + "); }";
            if (mn == "roundsd") return "{ " + xsrc(I, 1) + " " + d + ".g[0] = nscm_round(s.g[0], " + std::to_string(imm) + "); }";
            if (mn == "roundps") return "{ " + xsrc(I, 1) + " for (int i = 0; i < 4; i++) " + d + ".f[i] = (float)nscm_round(s.f[i], " + std::to_string(imm) + "); }";
            return "{ " + xsrc(I, 1) + " for (int i = 0; i < 2; i++) " + d + ".g[i] = nscm_round(s.g[i], " + std::to_string(imm) + "); }";
        }
        if (mn == "ptest") return "{ " + xsrc(I, 1) + " nscm_xmm* d = &" + xdst(I, 0) + "; c->zf = ((d->q[0] & s.q[0]) | (d->q[1] & s.q[1])) == 0; c->cf = ((~d->q[0] & s.q[0]) | (~d->q[1] & s.q[1])) == 0; c->of = c->sf = c->af = c->pf = 0; }";
        if (mn == "blendps") {
            int imm = imm8(I, 2); o << "{ " << xsrc(I, 1);
            for (int k = 0; k < 4; k++) if (imm & (1 << k)) o << " " << xdst(I, 0) << ".d[" << k << "] = s.d[" << k << "];";
            o << " }"; return o.str();
        }
        if (mn == "blendpd") {
            int imm = imm8(I, 2); o << "{ " << xsrc(I, 1);
            for (int k = 0; k < 2; k++) if (imm & (1 << k)) o << " " << xdst(I, 0) << ".q[" << k << "] = s.q[" << k << "];";
            o << " }"; return o.str();
        }
        if (mn == "pblendw") {
            int imm = imm8(I, 2); o << "{ " << xsrc(I, 1);
            for (int k = 0; k < 8; k++) if (imm & (1 << k)) o << " " << xdst(I, 0) << ".w[" << k << "] = s.w[" << k << "];";
            o << " }"; return o.str();
        }
        if (mn == "blendvps") return "{ " + xsrc(I, 1) + " for (int i = 0; i < 4; i++) if (c->x[0].d[i] >> 31) " + xdst(I, 0) + ".d[i] = s.d[i]; }";
        if (mn == "blendvpd") return "{ " + xsrc(I, 1) + " for (int i = 0; i < 2; i++) if (c->x[0].q[i] >> 63) " + xdst(I, 0) + ".q[i] = s.q[i]; }";
        if (mn == "pblendvb") return "{ " + xsrc(I, 1) + " for (int i = 0; i < 16; i++) if (c->x[0].b[i] >> 7) " + xdst(I, 0) + ".b[i] = s.b[i]; }";
        if (mn == "pshufb") return "{ " + xsrc(I, 1) + " nscm_xmm r, *d = &" + xdst(I, 0) + "; for (int i = 0; i < 16; i++) r.b[i] = (s.b[i] & 0x80) ? 0 : d->b[s.b[i] & 15]; *d = r; }";
        if (mn == "palignr") {
            int imm = imm8(I, 2);
            return "{ " + xsrc(I, 1) + " uint8_t t[32]; memcpy(t, &s, 16); memcpy(t + 16, &" + xdst(I, 0) + ", 16); nscm_xmm r; for (int i = 0; i < 16; i++) r.b[i] = (i + " + std::to_string(imm) + ") < 32 ? t[i + " + std::to_string(imm) + "] : 0; " + xdst(I, 0) + " = r; }";
        }
        if (mn == "pabsb" || mn == "pabsw" || mn == "pabsd") {
            std::string f = mn == "pabsb" ? "sb" : mn == "pabsw" ? "sw" : "sd";
            int n = mn == "pabsb" ? 16 : mn == "pabsw" ? 8 : 4;
            return "{ " + xsrc(I, 1) + " for (int i = 0; i < " + std::to_string(n) + "; i++) " + xdst(I, 0) + "." + f + "[i] = s." + f + "[i] < 0 ? -s." + f + "[i] : s." + f + "[i]; }";
        }
        if (mn == "haddps") return "{ " + xsrc(I, 1) + " nscm_xmm r, *d = &" + xdst(I, 0) + "; r.f[0] = nscm_nanf(d->f[0] + d->f[1], d->f[0], d->f[1]); r.f[1] = nscm_nanf(d->f[2] + d->f[3], d->f[2], d->f[3]); r.f[2] = nscm_nanf(s.f[0] + s.f[1], s.f[0], s.f[1]); r.f[3] = nscm_nanf(s.f[2] + s.f[3], s.f[2], s.f[3]); *d = r; }";
        if (mn == "dpps") {
            int imm = imm8(I, 2);
            /* Intel: (p0 + p1) + (p2 + p3), produk lane yang tidak dipilih = +0.0 */
            o << "{ " << xsrc(I, 1) << " nscm_xmm* d = &" << xdst(I, 0) << "; float p[4];";
            for (int k = 0; k < 4; k++) o << " p[" << k << "] = " << ((imm & (0x10 << k)) ? "nscm_nanf(d->f[" + std::to_string(k) + "] * s.f[" + std::to_string(k) + "], d->f[" + std::to_string(k) + "], s.f[" + std::to_string(k) + "])" : std::string("0.0f")) << ";";
            /* Urutan operand NaN diverifikasi terhadap CPU x86 (20.736 kombinasi): p1+p0, p2+p3, t01+t23. */
            o << " float t01 = nscm_nanf(p[1] + p[0], p[1], p[0]), t23 = nscm_nanf(p[2] + p[3], p[2], p[3]); float t = nscm_nanf(t01 + t23, t01, t23);";
            for (int k = 0; k < 4; k++) o << " d->f[" << k << "] = " << ((imm >> k) & 1 ? "t" : "0.0f") << ";";
            o << " }"; return o.str();
        }
        static const char* pmov[] = {"pmovzxbw", "pmovzxbd", "pmovzxbq", "pmovzxwd", "pmovzxwq", "pmovzxdq",
                                     "pmovsxbw", "pmovsxbd", "pmovsxbq", "pmovsxwd", "pmovsxwq", "pmovsxdq"};
        for (auto p : pmov) if (mn == p) {
            bool sx = mn[4] == 's';
            char from = mn[6], to = mn[7];
            auto field = [&](char k, bool sgn) { return std::string(sgn ? "s" : "") + (k == 'b' ? "b" : k == 'w' ? "w" : k == 'd' ? "d" : "q"); };
            int n = to == 'w' ? 8 : to == 'd' ? 4 : 2;
            return "{ " + xsrc(I, 1) + " nscm_xmm r; for (int i = 0; i < " + std::to_string(n) + "; i++) r." + field(to, sx) + "[i] = s." + field(from, sx) + "[i]; " + xdst(I, 0) + " = r; }";
        }
        throw Unsupported{mn};
    }

    // ------------------------------------------------------------------ output

    std::string disasm(const Insn& I) {
        char buf[256];
        if (!ZYAN_SUCCESS(ZydisFormatterFormatInstruction(&fmt, &I.in, I.op, I.in.operand_count_visible, buf, sizeof buf, I.rva, ZYAN_NULL))) return "?";
        std::string s = buf;
        for (auto& ch : s) if (ch == '*' || ch == '/') ch = '_';
        return s;
    }

    void emitFunction(Func& f, std::ostream& out) {
        out << "void " << fname(f.entry) << "(nscm_ctx* c) {\n";
        if (f.indirectJmp) out << "    uint64_t nscm_jt;\n";
        out << "    goto " << lbl(f.entry) << ";\n";
        for (auto it = f.insns.begin(); it != f.insns.end(); ++it) {
            const Insn& I = it->second;
            if (f.labels.count(I.rva)) out << lbl(I.rva) << ":;\n";
            st.insns++;
            std::string code;
            if (!I.ok) {
                st.decodeFail++;
                code = "nscm_unimpl(c, " + hex(I.rva) + ", \"decode failure\");";
            } else {
                std::string mn = ZydisMnemonicGetString(I.in.mnemonic);
                st.mnemonics[mn]++;
                try {
                    code = lift(f, I);
                } catch (const Unsupported& u) {
                    st.unsupported++;
                    st.unsupportedByMnemonic[mn + (u.what == mn ? "" : " [" + u.what + "]")]++;
                    code = "nscm_unimpl(c, " + hex(I.rva) + ", \"" + mn + ": " + u.what + "\");";
                }
            }
            if (comments && I.ok) out << "    /* " << hex(I.rva) << ": " << disasm(I) << " */\n";
            out << "    " << code << "\n";
            auto nx = std::next(it);
            if (I.ok && fallsThrough(I) && (nx == f.insns.end() || nx->first != I.next())) out << "    goto " << lbl(I.next()) << ";\n";
        }
        // Label fallthrough yang menunjuk ke luar kode yang ter-decode (mis. setelah call noreturn).
        for (auto l : f.labels)
            if (!f.insns.count(l)) out << lbl(l) << ":; nscm_dispatch(c, NSCM_VA(" << hex(l) << ")); return;\n";
        if (f.indirectJmp) {
            out << "L_indirect:\n    switch (nscm_jt - (uint64_t)nscm_image_base) {\n";
            for (auto& kv : f.insns) out << "    case " << hex(kv.first) << ": goto " << lbl(kv.first) << ";\n";
            out << "    default: nscm_dispatch(c, nscm_jt); return;\n    }\n";
        }
        out << "}\n\n";
    }

    void write(const fs::path& outDir, size_t perFile, const std::string& srcName) {
        fs::create_directories(outDir);
        {
            std::ofstream h(outDir / "nscm_gen.h");
            h << "/* Dihasilkan oleh nscm-recomp dari " << srcName << ". Turunan kode game: JANGAN dipublikasikan. */\n#pragma once\n#include \"nscm_rt.h\"\n";
            for (auto& kv : funcs) h << "void " << fname(kv.first) << "(nscm_ctx* c);\n";
        }
        size_t idx = 0, count = 0;
        std::ofstream* cur = nullptr;
        std::vector<std::string> files;
        for (auto& kv : funcs) {
            if (!cur || count >= perFile) {
                if (cur) { cur->close(); delete cur; }
                char nm[64]; snprintf(nm, sizeof nm, "nscm_gen_%04zu.c", idx++);
                files.push_back(nm);
                cur = new std::ofstream(outDir / nm);
                *cur << "/* Dihasilkan oleh nscm-recomp. Jangan disunting; jangan dipublikasikan. */\n#include \"nscm_gen.h\"\n"
                     << "#pragma clang diagnostic ignored \"-Wunused-label\"\n\n";
                count = 0;
            }
            emitFunction(kv.second, *cur);
            count++;
        }
        if (cur) { cur->close(); delete cur; }
        std::ofstream t(outDir / "nscm_gen_table.c");
        t << "#include \"nscm_gen.h\"\n#include \"nscm_gen_api.h\"\n\n";
        t << "const nscm_gen_info nscm_gen_image = { " << hex(pe.imageBase) << "ull, " << hex(pe.sizeOfImage) << "u, " << hex(pe.entry) << "u, "
          << hex(pe.timestamp) << "u, " << hex(pe.checksum) << "u, " << pe.file.size() << "ull, " << hex(pe.fileCrc()) << "u };\n\n";
        t << "const nscm_fn_entry nscm_gen_functions[] = {\n";
        for (auto& kv : funcs) t << "    { " << hex(kv.first) << "u, " << fname(kv.first) << " },\n";
        t << "};\nconst uint32_t nscm_gen_function_count = " << funcs.size() << ";\n";
        std::ofstream lst(outDir / "sources.txt");
        for (auto& f : files) lst << f << "\n";
        lst << "nscm_gen_table.c\n";
    }

    void report(const fs::path& path, const std::string& srcName) {
        std::ofstream r(path);
        auto q = [](const std::string& s) {
            std::string o = "\"";
            for (char ch : s) { if (ch == '"' || ch == '\\') o += '\\'; if ((unsigned char)ch >= 0x20) o += ch; }
            return o + "\"";
        };
        double cov = st.insns ? 100.0 * (double)(st.insns - st.unsupported - st.decodeFail) / (double)st.insns : 0;
        r << "{\n  \"tool\": \"nscm-recomp\",\n  \"source\": " << q(srcName) << ",\n";
        r << "  \"image\": {\"imageBase\": " << q(hex(pe.imageBase)) << ", \"sizeOfImage\": " << pe.sizeOfImage << ", \"entry\": " << q(hex(pe.entry))
          << ", \"timestamp\": " << pe.timestamp << ", \"fileSize\": " << pe.file.size() << ", \"crc32\": " << q(hex(pe.fileCrc()))
          << ", \"pdb\": " << q(pe.pdbPath) << "},\n";
        r << "  \"sections\": [";
        for (size_t i = 0; i < pe.sections.size(); i++) {
            auto& s = pe.sections[i];
            r << (i ? ", " : "") << "{\"name\": " << q(s.name) << ", \"rva\": " << q(hex(s.va)) << ", \"vsize\": " << s.vsize << ", \"exec\": " << (s.exec() ? "true" : "false") << "}";
        }
        r << "],\n";
        r << "  \"pdataEntries\": " << pe.pdata.size() << ", \"relocations\": " << pe.relocs.size() << ", \"tlsCallbacks\": " << pe.tlsCallbacks.size() << ",\n";
        r << "  \"functions\": " << funcs.size() << ",\n  \"instructions\": " << st.insns << ",\n  \"unsupported\": " << st.unsupported
          << ",\n  \"decodeFailures\": " << st.decodeFail << ",\n  \"coveragePercent\": " << cov << ",\n";
        r << "  \"avxInstructions\": " << st.avx << ", \"x87Instructions\": " << st.x87 << ", \"indirectCalls\": " << st.indirectCalls
          << ", \"indirectJumps\": " << st.indirectJumps << ",\n";
        std::vector<std::pair<uint64_t, std::string>> un;
        for (auto& kv : st.unsupportedByMnemonic) un.push_back({kv.second, kv.first});
        std::sort(un.rbegin(), un.rend());
        r << "  \"unsupportedByMnemonic\": {";
        for (size_t i = 0; i < un.size(); i++) r << (i ? ", " : "") << q(un[i].second) << ": " << un[i].first;
        r << "},\n";
        std::map<std::string, std::vector<std::string>> byDll;
        for (auto& im : pe.imports) byDll[lower(im.dll)].push_back(im.byOrdinal ? "#" + std::to_string(im.ordinal) : im.name);
        r << "  \"imports\": {";
        bool first = true;
        for (auto& kv : byDll) {
            r << (first ? "" : ", ") << "\n    " << q(kv.first) << ": [";
            for (size_t i = 0; i < kv.second.size(); i++) r << (i ? ", " : "") << q(kv.second[i]);
            r << "]";
            first = false;
        }
        r << "\n  }\n}\n";
    }
};

static void usage() {
    std::cerr << "nscm-recomp <game.exe> [--out DIR] [--report FILE] [--analyze-only] [--entry 0xRVA]... [--per-file N] [--no-comments]\n"
                 "  --analyze-only  hanya laporan cakupan (tanpa menulis C)\n";
}

int main(int argc, char** argv) {
    if (argc < 2) { usage(); return 2; }
    std::string exe, out = "gen", rep;
    bool analyzeOnly = false, comments = true;
    size_t perFile = 400;
    std::vector<uint32_t> extra;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { if (i + 1 >= argc) { usage(); exit(2); } return argv[++i]; };
        if (a == "--out") out = next();
        else if (a == "--report") rep = next();
        else if (a == "--analyze-only") analyzeOnly = true;
        else if (a == "--entry") extra.push_back((uint32_t)std::stoul(next(), nullptr, 0));
        else if (a == "--per-file") perFile = std::stoul(next());
        else if (a == "--no-comments") comments = false;
        else if (a[0] == '-') { usage(); return 2; }
        else exe = a;
    }
    try {
        Pe pe(exe);
        Recompiler rc(pe);
        rc.comments = comments;
        rc.seed(extra);
        rc.discover();
        std::string srcName = fs::path(exe).filename().string();
        if (analyzeOnly) {
            std::ostringstream sink;
            for (auto& kv : rc.funcs) rc.emitFunction(kv.second, sink);
        } else {
            rc.write(out, perFile, srcName);
        }
        if (rep.empty()) rep = analyzeOnly ? "recomp_report.json" : (fs::path(out) / "report.json").string();
        rc.report(rep, srcName);
        double cov = rc.st.insns ? 100.0 * (double)(rc.st.insns - rc.st.unsupported - rc.st.decodeFail) / (double)rc.st.insns : 0;
        fprintf(stderr, "nscm-recomp: %zu fungsi, %" PRIu64 " instruksi, %" PRIu64 " belum didukung, %" PRIu64 " gagal decode (cakupan %.2f%%)\n",
                rc.funcs.size(), rc.st.insns, rc.st.unsupported, rc.st.decodeFail, cov);
        fprintf(stderr, "laporan: %s\n", rep.c_str());
    } catch (const std::exception& e) {
        fprintf(stderr, "nscm-recomp: %s\n", e.what());
        return 1;
    }
    return 0;
}
