// Pembaca PE32+ (x86-64) untuk nscm-recomp. Hanya membaca file; tidak menjalankan apa pun.
#pragma once
#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace nscm {

struct Section {
    std::string name;
    uint32_t va = 0, vsize = 0, raw = 0, rawSize = 0, chars = 0;
    bool exec() const { return chars & 0x20000000u; }
    bool contains(uint32_t rva) const { return rva >= va && rva < va + std::max(vsize, rawSize); }
};

struct Import {
    std::string dll, name;
    uint16_t ordinal = 0;
    bool byOrdinal = false;
    uint32_t iatRva = 0;
};

struct RuntimeFunction { uint32_t begin, end, unwind; };

inline uint32_t crc32(const uint8_t* p, size_t n) {
    static uint32_t table[256];
    static bool init = false;
    if (!init) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        init = true;
    }
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) c = table[(c ^ p[i]) & 0xff] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

class Pe {
public:
    std::vector<uint8_t> file;
    uint64_t imageBase = 0;
    uint32_t entry = 0, sizeOfImage = 0, sizeOfHeaders = 0, timestamp = 0, checksum = 0;
    uint16_t machine = 0, subsystem = 0, characteristics = 0;
    std::vector<Section> sections;
    std::vector<Import> imports;
    std::vector<RuntimeFunction> pdata;            // apa adanya dari .pdata
    std::map<uint32_t, uint32_t> chainParent;      // begin fragmen -> begin fungsi induk
    std::vector<uint32_t> relocs;                  // RVA lokasi IMAGE_REL_BASED_DIR64
    std::vector<uint32_t> exports;
    std::vector<uint32_t> tlsCallbacks;            // RVA
    uint32_t tlsDirRva = 0, tlsDirSize = 0;
    std::string pdbPath;

    explicit Pe(const std::string& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) throw std::runtime_error("tidak bisa membuka " + path);
        file.assign(std::istreambuf_iterator<char>(f), {});
        parse();
    }

    uint32_t fileCrc() const { return crc32(file.data(), file.size()); }

    const Section* sectionOf(uint32_t rva) const {
        for (auto& s : sections) if (s.contains(rva)) return &s;
        return nullptr;
    }
    bool isExec(uint32_t rva) const { auto s = sectionOf(rva); return s && s->exec(); }

    // Pointer ke byte file untuk RVA, dan sisa byte yang tersedia di section itu.
    const uint8_t* at(uint32_t rva, size_t* avail = nullptr) const {
        if (rva < sizeOfHeaders && rva < file.size()) { if (avail) *avail = sizeOfHeaders - rva; return file.data() + rva; }
        for (auto& s : sections) {
            if (rva >= s.va && rva < s.va + s.rawSize) {
                uint32_t off = s.raw + (rva - s.va);
                if (off >= file.size()) return nullptr;
                if (avail) *avail = std::min<size_t>(s.rawSize - (rva - s.va), file.size() - off);
                return file.data() + off;
            }
        }
        return nullptr;
    }
    template <class T> T rd(uint32_t rva) const {
        size_t n = 0; auto p = at(rva, &n);
        if (!p || n < sizeof(T)) throw std::runtime_error("RVA di luar file");
        T v; std::memcpy(&v, p, sizeof(T)); return v;
    }
    std::string cstr(uint32_t rva, size_t max = 512) const {
        size_t n = 0; auto p = at(rva, &n);
        if (!p) return {};
        std::string s;
        for (size_t i = 0; i < n && i < max && p[i]; i++) s.push_back((char)p[i]);
        return s;
    }

    // Akar fungsi untuk entri .pdata (mengikuti rantai UNW_FLAG_CHAININFO).
    uint32_t primaryOf(uint32_t begin) const {
        uint32_t b = begin;
        for (int guard = 0; guard < 32; guard++) {
            auto it = chainParent.find(b);
            if (it == chainParent.end()) return b;
            b = it->second;
        }
        return b;
    }

private:
    template <class T> T fileRd(size_t off) const {
        if (off + sizeof(T) > file.size()) throw std::runtime_error("header terpotong");
        T v; std::memcpy(&v, file.data() + off, sizeof(T)); return v;
    }

    void parse() {
        if (file.size() < 0x40 || file[0] != 'M' || file[1] != 'Z') throw std::runtime_error("bukan file PE (MZ)");
        uint32_t pe = fileRd<uint32_t>(0x3C);
        if (fileRd<uint32_t>(pe) != 0x00004550) throw std::runtime_error("tanda tangan PE tidak ada");
        machine = fileRd<uint16_t>(pe + 4);
        uint16_t nsec = fileRd<uint16_t>(pe + 6);
        timestamp = fileRd<uint32_t>(pe + 8);
        uint16_t optSize = fileRd<uint16_t>(pe + 20);
        characteristics = fileRd<uint16_t>(pe + 22);
        size_t opt = pe + 24;
        if (fileRd<uint16_t>(opt) != 0x20b) throw std::runtime_error("bukan PE32+ (64-bit)");
        if (machine != 0x8664) throw std::runtime_error("mesin bukan x86-64");
        entry = fileRd<uint32_t>(opt + 16);
        imageBase = fileRd<uint64_t>(opt + 24);
        sizeOfImage = fileRd<uint32_t>(opt + 56);
        sizeOfHeaders = fileRd<uint32_t>(opt + 60);
        checksum = fileRd<uint32_t>(opt + 64);
        subsystem = fileRd<uint16_t>(opt + 68);
        uint32_t ndirs = fileRd<uint32_t>(opt + 108);
        auto dir = [&](int i, uint32_t& rva, uint32_t& size) {
            rva = size = 0;
            if ((uint32_t)i < ndirs) { rva = fileRd<uint32_t>(opt + 112 + i * 8); size = fileRd<uint32_t>(opt + 116 + i * 8); }
        };
        size_t st = opt + optSize;
        for (int i = 0; i < nsec; i++) {
            size_t o = st + i * 40;
            Section s;
            char nm[9] = {0}; std::memcpy(nm, file.data() + o, 8); s.name = nm;
            s.vsize = fileRd<uint32_t>(o + 8); s.va = fileRd<uint32_t>(o + 12);
            s.rawSize = fileRd<uint32_t>(o + 16); s.raw = fileRd<uint32_t>(o + 20);
            s.chars = fileRd<uint32_t>(o + 36);
            sections.push_back(s);
        }
        uint32_t r, n;
        dir(0, r, n); if (r) parseExports(r);
        dir(1, r, n); if (r) parseImports(r);
        dir(3, r, n); if (r) parsePdata(r, n);
        dir(5, r, n); if (r) parseRelocs(r, n);
        dir(6, r, n); if (r) parseDebug(r, n);
        dir(9, tlsDirRva, tlsDirSize); if (tlsDirRva) parseTls(tlsDirRva);
    }

    void parseExports(uint32_t r) {
        uint32_t nfun = rd<uint32_t>(r + 20), funs = rd<uint32_t>(r + 28);
        for (uint32_t i = 0; i < nfun && i < 100000; i++) {
            uint32_t f = rd<uint32_t>(funs + i * 4);
            if (f && isExecRaw(f)) exports.push_back(f);
        }
    }
    bool isExecRaw(uint32_t rva) const { for (auto& s : sections) if (s.contains(rva)) return s.exec(); return false; }

    void parseImports(uint32_t r) {
        for (uint32_t d = r;; d += 20) {
            uint32_t ilt = rd<uint32_t>(d), nameRva = rd<uint32_t>(d + 12), iat = rd<uint32_t>(d + 16);
            if (!nameRva && !iat) break;
            std::string dll = cstr(nameRva);
            uint32_t lookup = ilt ? ilt : iat;
            for (uint32_t k = 0;; k++) {
                uint64_t e = rd<uint64_t>(lookup + k * 8);
                if (!e) break;
                Import im; im.dll = dll; im.iatRva = iat + k * 8;
                if (e >> 63) { im.byOrdinal = true; im.ordinal = (uint16_t)e; }
                else { im.name = cstr((uint32_t)e + 2); }
                imports.push_back(im);
            }
        }
    }

    void parsePdata(uint32_t r, uint32_t n) {
        for (uint32_t i = 0; i + 12 <= n; i += 12) {
            RuntimeFunction f{rd<uint32_t>(r + i), rd<uint32_t>(r + i + 4), rd<uint32_t>(r + i + 8)};
            if (!f.begin) continue;
            pdata.push_back(f);
            uint32_t ui = f.unwind & ~1u;
            if (f.unwind & 1) {  // indirect: menunjuk RUNTIME_FUNCTION lain
                chainParent[f.begin] = rd<uint32_t>(ui);
                continue;
            }
            try {
                uint8_t vf = rd<uint8_t>(ui), cnt = rd<uint8_t>(ui + 2);
                uint8_t flags = vf >> 3;
                if (flags & 4) {  // UNW_FLAG_CHAININFO
                    uint32_t off = ui + 4 + ((cnt + 1) & ~1u) * 2;
                    uint32_t parent = rd<uint32_t>(off);
                    if (parent && parent != f.begin) chainParent[f.begin] = parent;
                }
            } catch (...) {}
        }
    }

    void parseRelocs(uint32_t r, uint32_t n) {
        uint32_t o = 0;
        while (o + 8 <= n) {
            uint32_t page = rd<uint32_t>(r + o), bs = rd<uint32_t>(r + o + 4);
            if (bs < 8) break;
            for (uint32_t i = 8; i + 2 <= bs; i += 2) {
                uint16_t e = rd<uint16_t>(r + o + i);
                if ((e >> 12) == 10) relocs.push_back(page + (e & 0xfff));
            }
            o += bs;
        }
    }

    void parseDebug(uint32_t r, uint32_t n) {
        for (uint32_t o = 0; o + 28 <= n; o += 28) {
            if (rd<uint32_t>(r + o + 12) != 2) continue;  // CODEVIEW
            uint32_t addr = rd<uint32_t>(r + o + 20);
            if (addr && rd<uint32_t>(addr) == 0x53445352) pdbPath = cstr(addr + 24);
        }
    }

    void parseTls(uint32_t r) {
        uint64_t cb = rd<uint64_t>(r + 24);
        if (!cb) return;
        uint32_t p = (uint32_t)(cb - imageBase);
        for (int i = 0; i < 64; i++) {
            uint64_t v = rd<uint64_t>(p + i * 8);
            if (!v) break;
            tlsCallbacks.push_back((uint32_t)(v - imageBase));
        }
    }
};

}  // namespace nscm
