#include "recomp_rt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#define PAGE 4096ull
#define MAXSEC 32
#define HBITS 18

typedef struct { char name[9]; uint64_t va; uint32_t vsize, rawptr, rawsize, ch; } sec_t;

static uint8_t *g_file;
static size_t g_flen;
static uint64_t g_base;
static sec_t g_sec[MAXSEC];
static int g_nsec;

typedef struct { uint64_t key; uint8_t *mem; int writable; } slot_t;
static slot_t g_pages[1u << HBITS];

static cpu_t *g_cur;
rt_stat_t rt_stat;

static void dump_cs(cpu_t *c) {
    if (!c) return;
    uint32_t n = c->csn < RT_CS_DEPTH ? c->csn : RT_CS_DEPTH;
    fprintf(stderr, "  jalur panggilan (call site, terdalam dulu; kedalaman %u):\n", c->csn);
    for (uint32_t k = 0; k < n; k++)
        fprintf(stderr, "    #%u 0x%llx\n", k, (unsigned long long)c->cs[(c->csn - 1 - k) % RT_CS_DEPTH]);
}

_Noreturn void trap(const char *why) {
    fprintf(stderr, "TRAP: %s\n", why);
    dump_cs(g_cur);
    exit(3);
}

_Noreturn void rt_trapf(cpu_t *c, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "TRAP: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    dump_cs(c ? c : g_cur);
    exit(3);
}

typedef struct { uint64_t va, size; int writable; } region_t;
static region_t g_reg[8192];
static int g_nreg;

int rt_map(uint64_t va, uint64_t size, int writable) {
    if (g_nreg == 8192 || size == 0) return -1;
    for (int i = 0; i < g_nreg; i++)
        if (va < g_reg[i].va + g_reg[i].size && g_reg[i].va < va + size) return -1;
    g_reg[g_nreg++] = (region_t){ va, size, writable };
    return 0;
}

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

int rt_load_image(const char *path, char *err, size_t errlen) {
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(err, errlen, "tidak bisa membuka %s", path); return -1; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    g_file = malloc((size_t)n);
    if (!g_file || fread(g_file, 1, (size_t)n, f) != (size_t)n) { fclose(f); snprintf(err, errlen, "gagal membaca"); return -1; }
    fclose(f);
    g_flen = (size_t)n;
    if (g_flen < 0x400 || g_file[0] != 'M' || g_file[1] != 'Z') { snprintf(err, errlen, "bukan PE"); return -1; }
    uint32_t pe = le32(g_file + 0x3c);
    if (pe + 0x108 > g_flen || memcmp(g_file + pe, "PE\0\0", 4) != 0) { snprintf(err, errlen, "header PE rusak"); return -1; }
    if (le16(g_file + pe + 4) != 0x8664) { snprintf(err, errlen, "bukan x86-64"); return -1; }
    uint16_t nsec = le16(g_file + pe + 6), opt = le16(g_file + pe + 20);
    const uint8_t *oh = g_file + pe + 24;
    if (le16(oh) != 0x20b) { snprintf(err, errlen, "bukan PE32+"); return -1; }
    g_base = le32(oh + 24) | (uint64_t)le32(oh + 28) << 32;
    const uint8_t *sh = oh + opt;
    if (nsec > MAXSEC) { snprintf(err, errlen, "terlalu banyak section"); return -1; }
    for (int i = 0; i < nsec; i++, sh += 40) {
        sec_t *s = &g_sec[i];
        memcpy(s->name, sh, 8); s->name[8] = 0;
        s->vsize = le32(sh + 8); s->va = g_base + le32(sh + 12);
        s->rawsize = le32(sh + 16); s->rawptr = le32(sh + 20); s->ch = le32(sh + 36);
        if ((uint64_t)s->rawptr + s->rawsize > g_flen) { snprintf(err, errlen, "section di luar file"); return -1; }
    }
    g_nsec = nsec;
    return 0;
}

uint64_t rt_image_base(void) { return g_base; }
const uint8_t *rt_file_bytes(size_t *len) { *len = g_flen; return g_file; }

int rt_section(const char *name, uint64_t *va, uint32_t *vsize, uint32_t *rawsize) {
    for (int i = 0; i < g_nsec; i++)
        if (strcmp(g_sec[i].name, name) == 0) { *va = g_sec[i].va; *vsize = g_sec[i].vsize; *rawsize = g_sec[i].rawsize; return 0; }
    return -1;
}

static slot_t *lookup(uint64_t key) {
    uint64_t h = (key * 0x9E3779B97F4A7C15ull) >> (64 - HBITS);
    for (uint32_t i = 0; i < (1u << HBITS); i++) {
        slot_t *s = &g_pages[(h + i) & ((1u << HBITS) - 1)];
        if (s->mem == NULL || s->key == key) return s;
    }
    trap("tabel halaman penuh");
}

typedef struct { uint64_t key; uint8_t *mem; int writable; } tlb_t;
static tlb_t g_tlb[256];

uint8_t *rt_page(uint64_t va, int write) {
    uint64_t key = va / PAGE;
    tlb_t *t = &g_tlb[key & 255];
    if (t->mem && t->key == key && (!write || t->writable)) return t->mem + (va % PAGE);
    slot_t *s = lookup(key);
    if (!s->mem) {
        uint64_t pva = key * PAGE;
        int found = 0;
        uint8_t *m = calloc(1, PAGE);
        if (!m) trap("OOM");
        if ((pva >= GUEST_STACK_TOP - GUEST_STACK_SIZE && pva < GUEST_STACK_TOP) ||
            (pva >= GUEST_SCRATCH_BASE && pva < GUEST_SCRATCH_BASE + GUEST_SCRATCH_SIZE)) {
            s->writable = 1; found = 1;
        }
        for (int i = 0; !found && i < g_nreg; i++)
            if (pva >= g_reg[i].va && pva < g_reg[i].va + g_reg[i].size) { s->writable = g_reg[i].writable; found = 1; }
        if (!found) {
            for (int i = 0; i < g_nsec; i++) {
                sec_t *sc = &g_sec[i];
                uint64_t span = sc->vsize > sc->rawsize ? sc->vsize : sc->rawsize;
                if (pva + PAGE <= sc->va || pva >= sc->va + ((span + PAGE - 1) & ~(PAGE - 1))) continue;
                for (uint64_t a = pva; a < pva + PAGE; a++) {
                    if (a >= sc->va && a - sc->va < sc->rawsize) m[a - pva] = g_file[sc->rawptr + (a - sc->va)];
                }
                s->writable = (sc->ch & 0x80000000u) != 0;
                found = 1;
            }
        }
        if (!found) {
            char b[96];
            snprintf(b, sizeof b, "akses ke alamat tak terpetakan 0x%llx", (unsigned long long)va);
            free(m);
            trap(b);
        }
        s->key = key; s->mem = m;
    }
    if (write && !s->writable) {
        char b[96];
        snprintf(b, sizeof b, "tulis ke halaman read-only 0x%llx", (unsigned long long)va);
        trap(b);
    }
    t->key = key; t->mem = s->mem; t->writable = s->writable;
    return s->mem + (va % PAGE);
}

const uint8_t *rt_page_peek(uint64_t va) {
    uint64_t key = va / PAGE, h = (key * 0x9E3779B97F4A7C15ull) >> (64 - HBITS);
    for (uint32_t i = 0; i < (1u << HBITS); i++) {
        slot_t *s = &g_pages[(h + i) & ((1u << HBITS) - 1)];
        if (s->mem == NULL) return NULL;
        if (s->key == key) return s->mem;
    }
    return NULL;
}

void rt_page_initial(uint64_t va, uint8_t out[4096]) {
    uint64_t pva = va & ~(PAGE - 1);
    memset(out, 0, PAGE);
    for (int i = 0; i < g_nsec; i++) {
        sec_t *sc = &g_sec[i];
        for (uint64_t a = pva; a < pva + PAGE; a++)
            if (a >= sc->va && a - sc->va < sc->rawsize && a - sc->va < sc->vsize) out[a - pva] = g_file[sc->rawptr + (a - sc->va)];
    }
}

void rt_cpu_init(cpu_t *c) {
    memset(c, 0, sizeof *c);
    c->r[4] = GUEST_STACK_TOP - 0x1000;
    g_cur = c;
}

void rt_poke64(uint64_t va, uint64_t v) {
    for (int k = 0; k < 8; k++) {
        uint8_t *p = rt_page(va + k, 0);
        *p = (uint8_t)(v >> (8 * k));
    }
}

/* Entri .pdata primer (bukan chained unwind) = awal fungsi yang diketahui. */
int rt_is_func_start(uint64_t va) {
    uint32_t pe = le32(g_file + 0x3c);
    const uint8_t *oh = g_file + pe + 24;
    uint32_t exrva = le32(oh + 112 + 3 * 8), exsz = le32(oh + 112 + 3 * 8 + 4);
    for (int i = 0; i < g_nsec; i++) {
        sec_t *sc = &g_sec[i];
        if (g_base + exrva < sc->va || g_base + exrva >= sc->va + sc->rawsize) continue;
        const uint8_t *p = g_file + sc->rawptr + (g_base + exrva - sc->va);
        uint32_t want = (uint32_t)(va - g_base);
        uint32_t lo = 0, hi = exsz / 12;
        while (lo < hi) {
            uint32_t mid = (lo + hi) / 2, b = le32(p + mid * 12);
            if (b < want) lo = mid + 1; else hi = mid;
        }
        if (lo < exsz / 12 && le32(p + lo * 12) == want) {
            uint32_t urva = le32(p + lo * 12 + 8);
            for (int j = 0; j < g_nsec; j++) {
                sec_t *u = &g_sec[j];
                if (g_base + urva >= u->va && g_base + urva < u->va + u->rawsize)
                    return ((g_file[u->rawptr + (g_base + urva - u->va)] >> 3) & 4) == 0;
            }
        }
        return 0;
    }
    return 0;
}

/* Apakah va adalah nilai pointer yang direlokasi (DIR64) di image = alamat fungsi yang diambil. */
static int addr_taken(uint64_t va) {
    uint32_t pe = le32(g_file + 0x3c);
    const uint8_t *oh = g_file + pe + 24;
    uint32_t rrva = le32(oh + 112 + 5 * 8), rsz = le32(oh + 112 + 5 * 8 + 4);
    for (int i = 0; i < g_nsec; i++) {
        sec_t *sc = &g_sec[i];
        if (!rsz || g_base + rrva < sc->va || g_base + rrva >= sc->va + sc->rawsize) continue;
        const uint8_t *p = g_file + sc->rawptr + (g_base + rrva - sc->va), *end = p + rsz;
        while (p + 8 <= end) {
            uint32_t page = le32(p), size = le32(p + 4);
            if (size < 8) break;
            for (uint32_t k = 8; k + 2 <= size; k += 2) {
                uint16_t e = le16(p + k);
                if (e >> 12 != 10) continue;
                uint64_t slot = g_base + page + (e & 0xFFF), v = 0;
                for (int j = 0; j < g_nsec; j++) {
                    sec_t *d = &g_sec[j];
                    if (slot >= d->va && slot + 8 <= d->va + d->rawsize) { memcpy(&v, g_file + d->rawptr + (slot - d->va), 8); break; }
                }
                if (v == va) return 1;
            }
            p += size;
        }
    }
    return 0;
}

static const uint8_t *file_at_rva(uint32_t rva) {
    for (int i = 0; i < g_nsec; i++)
        if (g_base + rva >= g_sec[i].va && g_base + rva < g_sec[i].va + g_sec[i].rawsize)
            return g_file + g_sec[i].rawptr + (g_base + rva - g_sec[i].va);
    return NULL;
}

static int is_export(uint64_t va) {
    uint32_t pe = le32(g_file + 0x3c);
    const uint8_t *oh = g_file + pe + 24;
    uint32_t erva = le32(oh + 112), esz = le32(oh + 116);
    const uint8_t *ed = esz ? file_at_rva(erva) : NULL;
    if (!ed) return 0;
    const uint8_t *fn = file_at_rva(le32(ed + 28));
    for (uint32_t i = 0; fn && i < le32(ed + 20); i++)
        if (le32(fn + 4 * i) && g_base + le32(fn + 4 * i) == va) return 1;
    return 0;
}

const char *rt_classify(uint64_t va, char *buf, size_t n) {
    for (int i = 0; i < g_nsec; i++) {
        sec_t *sc = &g_sec[i];
        if (va < sc->va || va >= sc->va + sc->vsize) continue;
        if (sc->ch & 0x20000000u) {
            if (rt_is_func_start(va)) snprintf(buf, n, "awal fungsi game (.pdata) di %s, belum direkompilasi", sc->name);
            else if (is_export(va)) snprintf(buf, n, "fungsi ekspor di %s, belum direkompilasi", sc->name);
            else if (addr_taken(va)) snprintf(buf, n, "fungsi game (alamatnya ada di vtable/tabel data) di %s, belum direkompilasi", sc->name);
            else snprintf(buf, n, "alamat kode di %s yang BUKAN awal fungsi yang diketahui", sc->name);
        } else snprintf(buf, n, "alamat data di section %s (bukan kode)", sc->name);
        return buf;
    }
    if (va >= RT_IMPORT_SENTINEL_BASE && va < RT_IMPORT_SENTINEL_BASE + 0x100000) snprintf(buf, n, "sentinel impor");
    else snprintf(buf, n, "alamat di luar image (bukan kode game)");
    return buf;
}

static const uint32_t K[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
static void blk(sha256_ctx *s, const uint8_t *p) {
    uint32_t w[64], a, b, c, d, e, f, g, h;
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4*i] << 24 | p[4*i+1] << 16 | p[4*i+2] << 8 | p[4*i+3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i-15], 7) ^ ROR(w[i-15], 18) ^ (w[i-15] >> 3);
        uint32_t s1 = ROR(w[i-2], 17) ^ ROR(w[i-2], 19) ^ (w[i-2] >> 10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3]; e = s->h[4]; f = s->h[5]; g = s->h[6]; h = s->h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        uint32_t t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}
void sha256_init(sha256_ctx *s) {
    static const uint32_t iv[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    memcpy(s->h, iv, sizeof iv); s->n = 0; s->blen = 0;
}
void sha256_update(sha256_ctx *s, const void *d, size_t n) {
    const uint8_t *p = d;
    s->n += n;
    while (n) {
        size_t k = 64 - s->blen; if (k > n) k = n;
        memcpy(s->buf + s->blen, p, k); s->blen += k; p += k; n -= k;
        if (s->blen == 64) { blk(s, s->buf); s->blen = 0; }
    }
}
void sha256_final(sha256_ctx *s, uint8_t out[32]) {
    uint64_t bits = s->n * 8;
    uint8_t pad = 0x80, z = 0;
    sha256_update(s, &pad, 1);
    while (s->blen != 56) sha256_update(s, &z, 1);
    uint8_t L[8];
    for (int i = 0; i < 8; i++) L[i] = (uint8_t)(bits >> (56 - 8 * i));
    sha256_update(s, L, 8);
    for (int i = 0; i < 8; i++) { out[4*i] = (uint8_t)(s->h[i] >> 24); out[4*i+1] = (uint8_t)(s->h[i] >> 16); out[4*i+2] = (uint8_t)(s->h[i] >> 8); out[4*i+3] = (uint8_t)s->h[i]; }
}
void sha256(const uint8_t *data, size_t len, uint8_t out[32]) { sha256_ctx s; sha256_init(&s); sha256_update(&s, data, len); sha256_final(&s, out); }
