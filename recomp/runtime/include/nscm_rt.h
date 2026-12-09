/*
 * NarutoStorm CM — inti runtime untuk kode hasil static recompilation (x86-64 Windows → C → ARM64 native).
 *
 * Kode C yang dihasilkan nscm-recomp hanya bergantung pada header ini. Tidak ada emulator,
 * JIT, VM, Wine, Box64 atau FEX: setiap fungsi guest sudah menjadi fungsi C yang dikompilasi
 * ahead-of-time; header ini menyediakan state register, akses memori, flag, dan helper SSE.
 *
 * Model memori: image PE dipetakan pada alamat 64-bit di proses host, sehingga pointer guest
 * == pointer host (x86-64 dan ARM64 sama-sama little-endian 64-bit).
 */
#ifndef NSCM_RT_H
#define NSCM_RT_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ state */

typedef union nscm_xmm {
    uint8_t  b[16];
    uint16_t w[8];
    uint32_t d[4];
    uint64_t q[2];
    int8_t   sb[16];
    int16_t  sw[8];
    int32_t  sd[4];
    int64_t  sq[2];
    float    f[4];
    double   g[2];
} nscm_xmm;

enum { NSCM_RAX, NSCM_RCX, NSCM_RDX, NSCM_RBX, NSCM_RSP, NSCM_RBP, NSCM_RSI, NSCM_RDI,
       NSCM_R8, NSCM_R9, NSCM_R10, NSCM_R11, NSCM_R12, NSCM_R13, NSCM_R14, NSCM_R15 };

typedef struct nscm_ctx {
    uint64_t r[16];
    nscm_xmm x[16];
    uint8_t cf, pf, af, zf, sf, of, df, pad_;
    uint32_t mxcsr;
    uint64_t gs_base;
    uint64_t fs_base;
    void* thread;          /* nscm_thread milik runtime */
} nscm_ctx;

typedef void (*nscm_fn)(nscm_ctx*);

/* Basis image aktual (diisi loader). Alamat statis dari kode guest = basis + RVA. */
extern uintptr_t nscm_image_base;
#define NSCM_VA(rva) ((uint64_t)nscm_image_base + (uint64_t)(rva))

/* ---------------------------------------------------------- runtime hooks */

/* Pindah kendali ke alamat guest (fungsi hasil rekompilasi atau thunk import). */
void nscm_dispatch(nscm_ctx* c, uint64_t target);
/* Instruksi yang belum didukung / trap: melaporkan alamat dan menghentikan thread guest. */
void nscm_unimpl(nscm_ctx* c, uint64_t rva, const char* what) __attribute__((noreturn));
void nscm_trap(nscm_ctx* c, uint64_t rva, const char* what) __attribute__((noreturn));
void nscm_cpuid(nscm_ctx* c);
void nscm_rdtsc(nscm_ctx* c);
void nscm_xgetbv(nscm_ctx* c);
void nscm_rep_movs(nscm_ctx* c, int size, int rep);
void nscm_rep_stos(nscm_ctx* c, int size, int rep);
void nscm_rep_lods(nscm_ctx* c, int size, int rep);
void nscm_rep_cmps(nscm_ctx* c, int size, int rep /*0 none,1 repe,2 repne*/);
void nscm_rep_scas(nscm_ctx* c, int size, int rep);

/* ------------------------------------------------------------ memory */

#define NSCM_P(a) ((void*)(uintptr_t)(a))
static inline uint8_t  nscm_rd8 (uint64_t a) { uint8_t  v; memcpy(&v, NSCM_P(a), 1); return v; }
static inline uint16_t nscm_rd16(uint64_t a) { uint16_t v; memcpy(&v, NSCM_P(a), 2); return v; }
static inline uint32_t nscm_rd32(uint64_t a) { uint32_t v; memcpy(&v, NSCM_P(a), 4); return v; }
static inline uint64_t nscm_rd64(uint64_t a) { uint64_t v; memcpy(&v, NSCM_P(a), 8); return v; }
static inline void nscm_wr8 (uint64_t a, uint64_t v) { uint8_t  t = (uint8_t)v;  memcpy(NSCM_P(a), &t, 1); }
static inline void nscm_wr16(uint64_t a, uint64_t v) { uint16_t t = (uint16_t)v; memcpy(NSCM_P(a), &t, 2); }
static inline void nscm_wr32(uint64_t a, uint64_t v) { uint32_t t = (uint32_t)v; memcpy(NSCM_P(a), &t, 4); }
static inline void nscm_wr64(uint64_t a, uint64_t v) { memcpy(NSCM_P(a), &v, 8); }
static inline nscm_xmm nscm_rdx128(uint64_t a) { nscm_xmm v; memcpy(&v, NSCM_P(a), 16); return v; }
static inline void nscm_wrx128(uint64_t a, const nscm_xmm* v) { memcpy(NSCM_P(a), v, 16); }

static inline void nscm_push(nscm_ctx* c, uint64_t v) { c->r[NSCM_RSP] -= 8; nscm_wr64(c->r[NSCM_RSP], v); }
static inline uint64_t nscm_pop(nscm_ctx* c) { uint64_t v = nscm_rd64(c->r[NSCM_RSP]); c->r[NSCM_RSP] += 8; return v; }

/* ------------------------------------------------------------- flags */

#define NSCM_MASK(bits) ((bits) >= 64 ? ~0ull : ((1ull << (bits)) - 1))
#define NSCM_SEXT(v, bits) ((bits) >= 64 ? (uint64_t)(v) : (uint64_t)(((int64_t)((uint64_t)(v) << (64 - (bits)))) >> (64 - (bits))))

static inline uint8_t nscm_parity(uint64_t r) { return (uint8_t)!__builtin_parity((unsigned)(r & 0xff)); }

static inline void nscm_fl_szp(nscm_ctx* c, uint64_t r, int bits) {
    r &= NSCM_MASK(bits);
    c->zf = r == 0;
    c->sf = (uint8_t)((r >> (bits - 1)) & 1);
    c->pf = nscm_parity(r);
}
static inline void nscm_fl_logic(nscm_ctx* c, uint64_t r, int bits) {
    c->cf = 0; c->of = 0; c->af = 0;
    nscm_fl_szp(c, r, bits);
}
static inline void nscm_fl_add(nscm_ctx* c, uint64_t a, uint64_t b, uint64_t r, int bits, int cin) {
    uint64_t m = NSCM_MASK(bits);
    a &= m; b &= m; r &= m;
    c->cf = (uint8_t)(r < a || (cin && r == a));
    c->of = (uint8_t)((((a ^ r) & (b ^ r)) >> (bits - 1)) & 1);
    c->af = (uint8_t)(((a ^ b ^ r) >> 4) & 1);
    nscm_fl_szp(c, r, bits);
}
static inline void nscm_fl_sub(nscm_ctx* c, uint64_t a, uint64_t b, uint64_t r, int bits, int cin) {
    uint64_t m = NSCM_MASK(bits);
    a &= m; b &= m; r &= m;
    c->cf = (uint8_t)(a < b || (cin && a == b));
    c->of = (uint8_t)((((a ^ b) & (a ^ r)) >> (bits - 1)) & 1);
    c->af = (uint8_t)(((a ^ b ^ r) >> 4) & 1);
    nscm_fl_szp(c, r, bits);
}

/* Kondisi jcc/setcc/cmovcc. */
#define NSCM_CC_O(c)  ((c)->of)
#define NSCM_CC_NO(c) (!(c)->of)
#define NSCM_CC_B(c)  ((c)->cf)
#define NSCM_CC_NB(c) (!(c)->cf)
#define NSCM_CC_Z(c)  ((c)->zf)
#define NSCM_CC_NZ(c) (!(c)->zf)
#define NSCM_CC_BE(c) ((c)->cf || (c)->zf)
#define NSCM_CC_NBE(c) (!(c)->cf && !(c)->zf)
#define NSCM_CC_S(c)  ((c)->sf)
#define NSCM_CC_NS(c) (!(c)->sf)
#define NSCM_CC_P(c)  ((c)->pf)
#define NSCM_CC_NP(c) (!(c)->pf)
#define NSCM_CC_L(c)  ((c)->sf != (c)->of)
#define NSCM_CC_NL(c) ((c)->sf == (c)->of)
#define NSCM_CC_LE(c) ((c)->zf || (c)->sf != (c)->of)
#define NSCM_CC_NLE(c) (!(c)->zf && (c)->sf == (c)->of)

static inline uint64_t nscm_rflags(const nscm_ctx* c) {
    return 0x202u | (uint64_t)c->cf | ((uint64_t)c->pf << 2) | ((uint64_t)c->af << 4) | ((uint64_t)c->zf << 6) |
           ((uint64_t)c->sf << 7) | ((uint64_t)c->df << 10) | ((uint64_t)c->of << 11);
}
static inline void nscm_set_rflags(nscm_ctx* c, uint64_t f) {
    c->cf = f & 1; c->pf = (f >> 2) & 1; c->af = (f >> 4) & 1; c->zf = (f >> 6) & 1;
    c->sf = (f >> 7) & 1; c->df = (f >> 10) & 1; c->of = (f >> 11) & 1;
}

/* ------------------------------------------------- shifts & rotates */

static inline uint64_t nscm_shl(nscm_ctx* c, uint64_t a, unsigned n, int bits) {
    uint64_t m = NSCM_MASK(bits); a &= m;
    if (!n) return a;
    uint64_t r = n >= 64 ? 0 : (a << n) & m;
    c->cf = n <= (unsigned)bits ? (uint8_t)((a >> (bits - n)) & 1) : 0;
    c->of = (uint8_t)(((r >> (bits - 1)) & 1) ^ c->cf);
    c->af = 0;
    nscm_fl_szp(c, r, bits);
    return r;
}
static inline uint64_t nscm_shr(nscm_ctx* c, uint64_t a, unsigned n, int bits) {
    uint64_t m = NSCM_MASK(bits); a &= m;
    if (!n) return a;
    uint64_t r = n >= 64 ? 0 : a >> n;
    c->cf = n <= 64 ? (uint8_t)((a >> (n - 1)) & 1) : 0;
    c->of = (uint8_t)((a >> (bits - 1)) & 1);
    c->af = 0;
    nscm_fl_szp(c, r, bits);
    return r;
}
static inline uint64_t nscm_sar(nscm_ctx* c, uint64_t a, unsigned n, int bits) {
    uint64_t m = NSCM_MASK(bits);
    int64_t s = (int64_t)NSCM_SEXT(a & m, bits);
    if (!n) return a & m;
    uint64_t r = (uint64_t)(n >= 64 ? (s < 0 ? -1 : 0) : (s >> n)) & m;
    c->cf = (uint8_t)(((n >= 64 ? (s < 0 ? -1 : 0) : (s >> (n - 1)))) & 1);
    c->of = 0; c->af = 0;
    nscm_fl_szp(c, r, bits);
    return r;
}
static inline uint64_t nscm_rol(nscm_ctx* c, uint64_t a, unsigned n, int bits) {
    uint64_t m = NSCM_MASK(bits); a &= m;
    if (!n) return a;
    unsigned k = n % (unsigned)bits;
    uint64_t r = k ? ((a << k) | (a >> (bits - k))) & m : a;
    c->cf = (uint8_t)(r & 1);
    c->of = (uint8_t)(((r >> (bits - 1)) & 1) ^ c->cf);
    return r;
}
static inline uint64_t nscm_ror(nscm_ctx* c, uint64_t a, unsigned n, int bits) {
    uint64_t m = NSCM_MASK(bits); a &= m;
    if (!n) return a;
    unsigned k = n % (unsigned)bits;
    uint64_t r = k ? ((a >> k) | (a << (bits - k))) & m : a;
    c->cf = (uint8_t)((r >> (bits - 1)) & 1);
    c->of = (uint8_t)(c->cf ^ ((r >> (bits - 2)) & 1));
    return r;
}
static inline uint64_t nscm_shld(nscm_ctx* c, uint64_t d, uint64_t s, unsigned n, int bits) {
    uint64_t m = NSCM_MASK(bits); d &= m; s &= m;
    if (!n) return d;
    uint64_t r = ((d << n) | (s >> (bits - n))) & m;
    c->cf = (uint8_t)((d >> (bits - n)) & 1);
    c->of = (uint8_t)(((r ^ d) >> (bits - 1)) & 1);
    nscm_fl_szp(c, r, bits);
    return r;
}
static inline uint64_t nscm_shrd(nscm_ctx* c, uint64_t d, uint64_t s, unsigned n, int bits) {
    uint64_t m = NSCM_MASK(bits); d &= m; s &= m;
    if (!n) return d;
    uint64_t r = ((d >> n) | (s << (bits - n))) & m;
    c->cf = (uint8_t)((d >> (n - 1)) & 1);
    c->of = (uint8_t)(((r ^ d) >> (bits - 1)) & 1);
    nscm_fl_szp(c, r, bits);
    return r;
}

/* --------------------------------------------------- mul / div */

static inline void nscm_mul1(nscm_ctx* c, uint64_t src, int bits) {
    uint64_t m = NSCM_MASK(bits);
    if (bits == 8) {
        uint64_t p = (c->r[0] & 0xff) * (src & 0xff);
        c->r[0] = (c->r[0] & ~0xffffull) | (p & 0xffff);
        c->cf = c->of = (p >> 8) != 0;
    } else if (bits == 64) {
        unsigned __int128 p = (unsigned __int128)c->r[0] * src;
        c->r[0] = (uint64_t)p; c->r[2] = (uint64_t)(p >> 64);
        c->cf = c->of = c->r[2] != 0;
    } else {
        uint64_t p = (c->r[0] & m) * (src & m);
        uint64_t lo = p & m, hi = (p >> bits) & m;
        if (bits == 32) { c->r[0] = lo; c->r[2] = hi; }
        else { c->r[0] = (c->r[0] & ~m) | lo; c->r[2] = (c->r[2] & ~m) | hi; }
        c->cf = c->of = hi != 0;
    }
}
static inline void nscm_imul1(nscm_ctx* c, uint64_t src, int bits) {
    if (bits == 8) {
        int16_t p = (int16_t)((int8_t)c->r[0] * (int8_t)src);
        c->r[0] = (c->r[0] & ~0xffffull) | (uint16_t)p;
        c->cf = c->of = p != (int8_t)p;
    } else if (bits == 64) {
        __int128 p = (__int128)(int64_t)c->r[0] * (int64_t)src;
        c->r[0] = (uint64_t)p; c->r[2] = (uint64_t)((unsigned __int128)p >> 64);
        c->cf = c->of = p != (int64_t)p;
    } else {
        uint64_t m = NSCM_MASK(bits);
        int64_t p = (int64_t)NSCM_SEXT(c->r[0], bits) * (int64_t)NSCM_SEXT(src, bits);
        uint64_t lo = (uint64_t)p & m, hi = ((uint64_t)p >> bits) & m;
        if (bits == 32) { c->r[0] = lo; c->r[2] = hi; }
        else { c->r[0] = (c->r[0] & ~m) | lo; c->r[2] = (c->r[2] & ~m) | hi; }
        c->cf = c->of = p != (int64_t)NSCM_SEXT((uint64_t)p, bits);
    }
}
/* imul 2/3 operand: hasil terpotong, CF=OF=overflow bertanda. */
static inline uint64_t nscm_imul2(nscm_ctx* c, uint64_t a, uint64_t b, int bits) {
    if (bits == 64) {
        __int128 p = (__int128)(int64_t)a * (int64_t)b;
        c->cf = c->of = p != (int64_t)p;
        return (uint64_t)p;
    }
    int64_t p = (int64_t)NSCM_SEXT(a, bits) * (int64_t)NSCM_SEXT(b, bits);
    c->cf = c->of = p != (int64_t)NSCM_SEXT((uint64_t)p, bits);
    return (uint64_t)p & NSCM_MASK(bits);
}
static inline void nscm_div1(nscm_ctx* c, uint64_t src, int bits, uint64_t rva) {
    uint64_t m = NSCM_MASK(bits);
    src &= m;
    if (!src) nscm_trap(c, rva, "#DE divide by zero");
    if (bits == 8) {
        uint64_t n = c->r[0] & 0xffff, q = n / src, r = n % src;
        if (q > 0xff) nscm_trap(c, rva, "#DE divide overflow");
        c->r[0] = (c->r[0] & ~0xffffull) | (r << 8) | q;
    } else if (bits == 64) {
        unsigned __int128 n = ((unsigned __int128)c->r[2] << 64) | c->r[0];
        unsigned __int128 q = n / src;
        if (q >> 64) nscm_trap(c, rva, "#DE divide overflow");
        c->r[2] = (uint64_t)(n % src); c->r[0] = (uint64_t)q;
    } else {
        uint64_t n = ((c->r[2] & m) << bits) | (c->r[0] & m), q = n / src, r = n % src;
        if (q > m) nscm_trap(c, rva, "#DE divide overflow");
        if (bits == 32) { c->r[0] = q; c->r[2] = r; }
        else { c->r[0] = (c->r[0] & ~m) | q; c->r[2] = (c->r[2] & ~m) | r; }
    }
}
static inline void nscm_idiv1(nscm_ctx* c, uint64_t src, int bits, uint64_t rva) {
    uint64_t m = NSCM_MASK(bits);
    int64_t d = (int64_t)NSCM_SEXT(src, bits);
    if (!d) nscm_trap(c, rva, "#DE divide by zero");
    if (bits == 8) {
        int64_t n = (int16_t)c->r[0], q = n / d, r = n % d;
        if (q > 127 || q < -128) nscm_trap(c, rva, "#DE divide overflow");
        c->r[0] = (c->r[0] & ~0xffffull) | (((uint64_t)r & 0xff) << 8) | ((uint64_t)q & 0xff);
    } else if (bits == 64) {
        __int128 n = (__int128)(((unsigned __int128)c->r[2] << 64) | c->r[0]);
        if (d == -1 && n == (__int128)INT64_MIN) nscm_trap(c, rva, "#DE divide overflow");
        __int128 q = n / d;
        if (q != (int64_t)q) nscm_trap(c, rva, "#DE divide overflow");
        c->r[2] = (uint64_t)(int64_t)(n % d); c->r[0] = (uint64_t)(int64_t)q;
    } else {
        int64_t n = (int64_t)(((c->r[2] & m) << bits) | (c->r[0] & m));
        n = (int64_t)NSCM_SEXT((uint64_t)n, bits * 2);
        int64_t q = n / d, r = n % d;
        if (q != (int64_t)NSCM_SEXT((uint64_t)q & m, bits)) nscm_trap(c, rva, "#DE divide overflow");
        if (bits == 32) { c->r[0] = (uint64_t)q & m; c->r[2] = (uint64_t)r & m; }
        else { c->r[0] = (c->r[0] & ~m) | ((uint64_t)q & m); c->r[2] = (c->r[2] & ~m) | ((uint64_t)r & m); }
    }
}

/* ---------------------------------------------------------- bits */

static inline uint64_t nscm_bsf(nscm_ctx* c, uint64_t dst, uint64_t s, int bits) {
    s &= NSCM_MASK(bits);
    if (!s) { c->zf = 1; return dst; }
    c->zf = 0; return (uint64_t)__builtin_ctzll(s);
}
static inline uint64_t nscm_bsr(nscm_ctx* c, uint64_t dst, uint64_t s, int bits) {
    s &= NSCM_MASK(bits);
    if (!s) { c->zf = 1; return dst; }
    c->zf = 0; return (uint64_t)(63 - __builtin_clzll(s));
}
static inline uint64_t nscm_tzcnt(nscm_ctx* c, uint64_t s, int bits) {
    s &= NSCM_MASK(bits);
    uint64_t r = s ? (uint64_t)__builtin_ctzll(s) : (uint64_t)bits;
    c->cf = s == 0; c->zf = r == 0; return r;
}
static inline uint64_t nscm_lzcnt(nscm_ctx* c, uint64_t s, int bits) {
    s &= NSCM_MASK(bits);
    uint64_t r = s ? (uint64_t)(__builtin_clzll(s) - (64 - bits)) : (uint64_t)bits;
    c->cf = s == 0; c->zf = r == 0; return r;
}
static inline uint64_t nscm_popcnt(nscm_ctx* c, uint64_t s, int bits) {
    s &= NSCM_MASK(bits);
    c->cf = c->of = c->sf = c->af = c->pf = 0; c->zf = s == 0;
    return (uint64_t)__builtin_popcountll(s);
}
static inline uint64_t nscm_bswap(uint64_t v, int bits) {
    return bits == 64 ? __builtin_bswap64(v) : (uint64_t)__builtin_bswap32((uint32_t)v);
}

/* --------------------------------------------------- floating point */

/* Konversi x86: NaN/di luar jangkauan → "integer indefinite" (0x80..0). */
static inline uint64_t nscm_cvt_f2i(double v, int bits, int truncate) {
    double t = truncate ? trunc(v) : nearbyint(v);
    if (bits == 32) {
        if (!(t >= -2147483648.0 && t < 2147483648.0)) return 0x80000000u;
        return (uint32_t)(int32_t)t;
    }
    if (!(t >= -9223372036854775808.0 && t < 9223372036854775808.0)) return 0x8000000000000000ull;
    return (uint64_t)(int64_t)t;
}
/* MIN/MAX x86: jika salah satu NaN atau keduanya nol, hasil = operand kedua (src). */
static inline float  nscm_minf(float a, float b)   { return a < b ? a : b; }
static inline float  nscm_maxf(float a, float b)   { return a > b ? a : b; }
static inline double nscm_mind(double a, double b) { return a < b ? a : b; }
static inline double nscm_maxd(double a, double b) { return a > b ? a : b; }

static inline void nscm_ucomis(nscm_ctx* c, double a, double b) {
    c->of = c->sf = c->af = 0;
    if (a != a || b != b) { c->zf = c->pf = c->cf = 1; return; }
    c->pf = 0; c->zf = a == b; c->cf = a < b;
}
static inline int nscm_fcmp(double a, double b, int pred) {
    int un = a != a || b != b;
    switch (pred & 7) {
    case 0: return !un && a == b;
    case 1: return !un && a < b;
    case 2: return !un && a <= b;
    case 3: return un;
    case 4: return un || a != b;
    case 5: return un || !(a < b);
    case 6: return un || !(a <= b);
    default: return !un;
    }
}

/* Aturan NaN SSE x86: kedua NaN → operand pertama (dest) di-quiet; satu NaN → NaN itu di-quiet;
 * NaN dari operasi tidak valid → "default NaN" x86 (bit tanda 1). ARM64 berbeda (default NaN positif,
 * urutan operand bisa ditukar compiler), jadi hasil aritmetika selalu dinormalkan di sini. */
static inline float nscm_qnanf(float v) { uint32_t u; memcpy(&u, &v, 4); u |= 0x00400000u; memcpy(&v, &u, 4); return v; }
static inline double nscm_qnand(double v) { uint64_t u; memcpy(&u, &v, 8); u |= 0x0008000000000000ull; memcpy(&v, &u, 8); return v; }
static inline float nscm_defnanf(void) { uint32_t u = 0xFFC00000u; float v; memcpy(&v, &u, 4); return v; }
static inline double nscm_defnand(void) { uint64_t u = 0xFFF8000000000000ull; double v; memcpy(&v, &u, 8); return v; }
static inline float nscm_nanf(float r, float a, float b) {
    if (__builtin_expect(r == r, 1)) return r;
    if (a != a) return nscm_qnanf(a);
    if (b != b) return nscm_qnanf(b);
    return nscm_defnanf();
}
static inline double nscm_nand(double r, double a, double b) {
    if (__builtin_expect(r == r, 1)) return r;
    if (a != a) return nscm_qnand(a);
    if (b != b) return nscm_qnand(b);
    return nscm_defnand();
}
/* Operasi satu input (sqrt): input NaN → di-quiet; selain itu default NaN. */
static inline float nscm_nan1f(float r, float b) { return r == r ? r : (b != b ? nscm_qnanf(b) : nscm_defnanf()); }
static inline double nscm_nan1d(double r, double b) { return r == r ? r : (b != b ? nscm_qnand(b) : nscm_defnand()); }

/* Helper SSE umum: dst = dst OP src (lane per lane). Varian *A menormalkan NaN; min/max tidak (src dikembalikan apa adanya). */
#define NSCM_PS2(name, expr) static inline void name(nscm_xmm* d, const nscm_xmm* s) { for (int i = 0; i < 4; i++) { float a = d->f[i], b = s->f[i]; d->f[i] = (expr); } }
#define NSCM_PD2(name, expr) static inline void name(nscm_xmm* d, const nscm_xmm* s) { for (int i = 0; i < 2; i++) { double a = d->g[i], b = s->g[i]; d->g[i] = (expr); } }
#define NSCM_SS2(name, expr) static inline void name(nscm_xmm* d, const nscm_xmm* s) { float a = d->f[0], b = s->f[0]; (void)a; d->f[0] = (expr); }
#define NSCM_SD2(name, expr) static inline void name(nscm_xmm* d, const nscm_xmm* s) { double a = d->g[0], b = s->g[0]; (void)a; d->g[0] = (expr); }
NSCM_PS2(nscm_addps, nscm_nanf(a + b, a, b)) NSCM_PS2(nscm_subps, nscm_nanf(a - b, a, b)) NSCM_PS2(nscm_mulps, nscm_nanf(a * b, a, b)) NSCM_PS2(nscm_divps, nscm_nanf(a / b, a, b))
NSCM_PS2(nscm_minps, nscm_minf(a, b)) NSCM_PS2(nscm_maxps, nscm_maxf(a, b))
NSCM_PD2(nscm_addpd, nscm_nand(a + b, a, b)) NSCM_PD2(nscm_subpd, nscm_nand(a - b, a, b)) NSCM_PD2(nscm_mulpd, nscm_nand(a * b, a, b)) NSCM_PD2(nscm_divpd, nscm_nand(a / b, a, b))
NSCM_PD2(nscm_minpd, nscm_mind(a, b)) NSCM_PD2(nscm_maxpd, nscm_maxd(a, b))
NSCM_SS2(nscm_addss, nscm_nanf(a + b, a, b)) NSCM_SS2(nscm_subss, nscm_nanf(a - b, a, b)) NSCM_SS2(nscm_mulss, nscm_nanf(a * b, a, b)) NSCM_SS2(nscm_divss, nscm_nanf(a / b, a, b))
NSCM_SS2(nscm_minss, nscm_minf(a, b)) NSCM_SS2(nscm_maxss, nscm_maxf(a, b)) NSCM_SS2(nscm_sqrtss, nscm_nan1f(sqrtf(b), b))
NSCM_SD2(nscm_addsd, nscm_nand(a + b, a, b)) NSCM_SD2(nscm_subsd, nscm_nand(a - b, a, b)) NSCM_SD2(nscm_mulsd, nscm_nand(a * b, a, b)) NSCM_SD2(nscm_divsd, nscm_nand(a / b, a, b))
NSCM_SD2(nscm_minsd, nscm_mind(a, b)) NSCM_SD2(nscm_maxsd, nscm_maxd(a, b)) NSCM_SD2(nscm_sqrtsd, nscm_nan1d(sqrt(b), b))
static inline void nscm_sqrtps(nscm_xmm* d, const nscm_xmm* s) { for (int i = 0; i < 4; i++) d->f[i] = nscm_nan1f(sqrtf(s->f[i]), s->f[i]); }
static inline void nscm_sqrtpd(nscm_xmm* d, const nscm_xmm* s) { for (int i = 0; i < 2; i++) d->g[i] = nscm_nan1d(sqrt(s->g[i]), s->g[i]); }
/* rcp/rsqrt x86 adalah aproksimasi 12-bit (hasil bit-per-bit berbeda antar CPU); di sini dihitung presisi penuh. */
static inline void nscm_rcpps(nscm_xmm* d, const nscm_xmm* s) { for (int i = 0; i < 4; i++) d->f[i] = nscm_nan1f(1.0f / s->f[i], s->f[i]); }
static inline void nscm_rsqrtps(nscm_xmm* d, const nscm_xmm* s) { for (int i = 0; i < 4; i++) d->f[i] = nscm_nan1f(1.0f / sqrtf(s->f[i]), s->f[i]); }
static inline void nscm_rcpss(nscm_xmm* d, const nscm_xmm* s) { d->f[0] = nscm_nan1f(1.0f / s->f[0], s->f[0]); }
static inline void nscm_rsqrtss(nscm_xmm* d, const nscm_xmm* s) { d->f[0] = nscm_nan1f(1.0f / sqrtf(s->f[0]), s->f[0]); }

static inline void nscm_andps(nscm_xmm* d, const nscm_xmm* s)  { d->q[0] &= s->q[0]; d->q[1] &= s->q[1]; }
static inline void nscm_andnps(nscm_xmm* d, const nscm_xmm* s) { d->q[0] = ~d->q[0] & s->q[0]; d->q[1] = ~d->q[1] & s->q[1]; }
static inline void nscm_orps(nscm_xmm* d, const nscm_xmm* s)   { d->q[0] |= s->q[0]; d->q[1] |= s->q[1]; }
static inline void nscm_xorps(nscm_xmm* d, const nscm_xmm* s)  { d->q[0] ^= s->q[0]; d->q[1] ^= s->q[1]; }

static inline void nscm_cmpps(nscm_xmm* d, const nscm_xmm* s, int p) { for (int i = 0; i < 4; i++) d->d[i] = nscm_fcmp(d->f[i], s->f[i], p) ? ~0u : 0; }
static inline void nscm_cmppd(nscm_xmm* d, const nscm_xmm* s, int p) { for (int i = 0; i < 2; i++) d->q[i] = nscm_fcmp(d->g[i], s->g[i], p) ? ~0ull : 0; }
static inline void nscm_cmpss(nscm_xmm* d, const nscm_xmm* s, int p) { d->d[0] = nscm_fcmp(d->f[0], s->f[0], p) ? ~0u : 0; }
static inline void nscm_cmpsd(nscm_xmm* d, const nscm_xmm* s, int p) { d->q[0] = nscm_fcmp(d->g[0], s->g[0], p) ? ~0ull : 0; }

static inline void nscm_shufps(nscm_xmm* d, const nscm_xmm* s, int imm) {
    nscm_xmm r; r.d[0] = d->d[imm & 3]; r.d[1] = d->d[(imm >> 2) & 3]; r.d[2] = s->d[(imm >> 4) & 3]; r.d[3] = s->d[(imm >> 6) & 3]; *d = r;
}
static inline void nscm_shufpd(nscm_xmm* d, const nscm_xmm* s, int imm) {
    nscm_xmm r; r.q[0] = d->q[imm & 1]; r.q[1] = s->q[(imm >> 1) & 1]; *d = r;
}
static inline void nscm_pshufd(nscm_xmm* d, const nscm_xmm* s, int imm) {
    nscm_xmm r; for (int i = 0; i < 4; i++) r.d[i] = s->d[(imm >> (2 * i)) & 3]; *d = r;
}
static inline void nscm_pshuflw(nscm_xmm* d, const nscm_xmm* s, int imm) {
    nscm_xmm r = *s; for (int i = 0; i < 4; i++) r.w[i] = s->w[(imm >> (2 * i)) & 3]; *d = r;
}
static inline void nscm_pshufhw(nscm_xmm* d, const nscm_xmm* s, int imm) {
    nscm_xmm r = *s; for (int i = 0; i < 4; i++) r.w[4 + i] = s->w[4 + ((imm >> (2 * i)) & 3)]; *d = r;
}
static inline void nscm_unpcklps(nscm_xmm* d, const nscm_xmm* s) { nscm_xmm r; r.d[0] = d->d[0]; r.d[1] = s->d[0]; r.d[2] = d->d[1]; r.d[3] = s->d[1]; *d = r; }
static inline void nscm_unpckhps(nscm_xmm* d, const nscm_xmm* s) { nscm_xmm r; r.d[0] = d->d[2]; r.d[1] = s->d[2]; r.d[2] = d->d[3]; r.d[3] = s->d[3]; *d = r; }
static inline void nscm_unpcklpd(nscm_xmm* d, const nscm_xmm* s) { d->q[1] = s->q[0]; }
static inline void nscm_unpckhpd(nscm_xmm* d, const nscm_xmm* s) { d->q[0] = d->q[1]; d->q[1] = s->q[1]; }
static inline void nscm_punpcklbw(nscm_xmm* d, const nscm_xmm* s) { nscm_xmm r; for (int i = 0; i < 8; i++) { r.b[2*i] = d->b[i]; r.b[2*i+1] = s->b[i]; } *d = r; }
static inline void nscm_punpckhbw(nscm_xmm* d, const nscm_xmm* s) { nscm_xmm r; for (int i = 0; i < 8; i++) { r.b[2*i] = d->b[8+i]; r.b[2*i+1] = s->b[8+i]; } *d = r; }
static inline void nscm_punpcklwd(nscm_xmm* d, const nscm_xmm* s) { nscm_xmm r; for (int i = 0; i < 4; i++) { r.w[2*i] = d->w[i]; r.w[2*i+1] = s->w[i]; } *d = r; }
static inline void nscm_punpckhwd(nscm_xmm* d, const nscm_xmm* s) { nscm_xmm r; for (int i = 0; i < 4; i++) { r.w[2*i] = d->w[4+i]; r.w[2*i+1] = s->w[4+i]; } *d = r; }
#define nscm_punpckldq nscm_unpcklps
#define nscm_punpckhdq nscm_unpckhps
#define nscm_punpcklqdq nscm_unpcklpd
#define nscm_punpckhqdq nscm_unpckhpd

#define NSCM_PI(name, T, N, expr) static inline void name(nscm_xmm* d, const nscm_xmm* s) { T* x = (T*)d; const T* y = (const T*)s; for (int i = 0; i < (N); i++) { T a = x[i], b = y[i]; x[i] = (T)(expr); } }
NSCM_PI(nscm_paddb, uint8_t, 16, a + b) NSCM_PI(nscm_paddw, uint16_t, 8, a + b) NSCM_PI(nscm_paddd, uint32_t, 4, a + b) NSCM_PI(nscm_paddq, uint64_t, 2, a + b)
NSCM_PI(nscm_psubb, uint8_t, 16, a - b) NSCM_PI(nscm_psubw, uint16_t, 8, a - b) NSCM_PI(nscm_psubd, uint32_t, 4, a - b) NSCM_PI(nscm_psubq, uint64_t, 2, a - b)
NSCM_PI(nscm_pcmpeqb, uint8_t, 16, a == b ? 0xff : 0) NSCM_PI(nscm_pcmpeqw, uint16_t, 8, a == b ? 0xffff : 0) NSCM_PI(nscm_pcmpeqd, uint32_t, 4, a == b ? ~0u : 0)
NSCM_PI(nscm_pcmpgtb, int8_t, 16, a > b ? -1 : 0) NSCM_PI(nscm_pcmpgtw, int16_t, 8, a > b ? -1 : 0) NSCM_PI(nscm_pcmpgtd, int32_t, 4, a > b ? -1 : 0)
NSCM_PI(nscm_pminub, uint8_t, 16, a < b ? a : b) NSCM_PI(nscm_pmaxub, uint8_t, 16, a > b ? a : b)
NSCM_PI(nscm_pminsw, int16_t, 8, a < b ? a : b) NSCM_PI(nscm_pmaxsw, int16_t, 8, a > b ? a : b)
NSCM_PI(nscm_pminsd, int32_t, 4, a < b ? a : b) NSCM_PI(nscm_pmaxsd, int32_t, 4, a > b ? a : b)
NSCM_PI(nscm_pminud, uint32_t, 4, a < b ? a : b) NSCM_PI(nscm_pmaxud, uint32_t, 4, a > b ? a : b)
NSCM_PI(nscm_pmullw, int16_t, 8, (int32_t)a * b) NSCM_PI(nscm_pmulld, int32_t, 4, (int64_t)a * b)
NSCM_PI(nscm_pavgb, uint8_t, 16, (a + b + 1) >> 1) NSCM_PI(nscm_pavgw, uint16_t, 8, (a + b + 1) >> 1)
#define nscm_pand nscm_andps
#define nscm_pandn nscm_andnps
#define nscm_por nscm_orps
#define nscm_pxor nscm_xorps
#define nscm_andpd nscm_andps
#define nscm_andnpd nscm_andnps
#define nscm_orpd nscm_orps
#define nscm_xorpd nscm_xorps
static inline void nscm_pmuludq(nscm_xmm* d, const nscm_xmm* s) { d->q[0] = (uint64_t)d->d[0] * s->d[0]; d->q[1] = (uint64_t)d->d[2] * s->d[2]; }
static inline void nscm_pmulhw(nscm_xmm* d, const nscm_xmm* s) { for (int i = 0; i < 8; i++) d->sw[i] = (int16_t)(((int32_t)d->sw[i] * s->sw[i]) >> 16); }
static inline void nscm_pmulhuw(nscm_xmm* d, const nscm_xmm* s) { for (int i = 0; i < 8; i++) d->w[i] = (uint16_t)(((uint32_t)d->w[i] * s->w[i]) >> 16); }
static inline void nscm_pmaddwd(nscm_xmm* d, const nscm_xmm* s) {
    nscm_xmm r; for (int i = 0; i < 4; i++) r.sd[i] = (int32_t)((int32_t)d->sw[2*i] * s->sw[2*i] + (int32_t)d->sw[2*i+1] * s->sw[2*i+1]); *d = r;
}
static inline void nscm_psadbw(nscm_xmm* d, const nscm_xmm* s) {
    for (int h = 0; h < 2; h++) { unsigned t = 0; for (int i = 0; i < 8; i++) { int v = d->b[8*h+i] - s->b[8*h+i]; t += v < 0 ? -v : v; } d->q[h] = t; }
}
static inline int8_t  nscm_sat8(int v)   { return (int8_t)(v > 127 ? 127 : v < -128 ? -128 : v); }
static inline uint8_t nscm_satu8(int v)  { return (uint8_t)(v > 255 ? 255 : v < 0 ? 0 : v); }
static inline int16_t nscm_sat16(int v)  { return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }
static inline uint16_t nscm_satu16(int v) { return (uint16_t)(v > 65535 ? 65535 : v < 0 ? 0 : v); }
static inline void nscm_packsswb(nscm_xmm* d, const nscm_xmm* s) { nscm_xmm r; for (int i = 0; i < 8; i++) { r.sb[i] = nscm_sat8(d->sw[i]); r.sb[8+i] = nscm_sat8(s->sw[i]); } *d = r; }
static inline void nscm_packuswb(nscm_xmm* d, const nscm_xmm* s) { nscm_xmm r; for (int i = 0; i < 8; i++) { r.b[i] = nscm_satu8(d->sw[i]); r.b[8+i] = nscm_satu8(s->sw[i]); } *d = r; }
static inline void nscm_packssdw(nscm_xmm* d, const nscm_xmm* s) { nscm_xmm r; for (int i = 0; i < 4; i++) { r.sw[i] = nscm_sat16(d->sd[i] > 32767 ? 32767 : d->sd[i] < -32768 ? -32768 : d->sd[i]); r.sw[4+i] = nscm_sat16(s->sd[i] > 32767 ? 32767 : s->sd[i] < -32768 ? -32768 : s->sd[i]); } *d = r; }
static inline void nscm_packusdw(nscm_xmm* d, const nscm_xmm* s) { nscm_xmm r; for (int i = 0; i < 4; i++) { int a = d->sd[i], b = s->sd[i]; r.w[i] = (uint16_t)(a < 0 ? 0 : a > 65535 ? 65535 : a); r.w[4+i] = (uint16_t)(b < 0 ? 0 : b > 65535 ? 65535 : b); } *d = r; }
NSCM_PI(nscm_paddsb, int8_t, 16, nscm_sat8(a + b)) NSCM_PI(nscm_psubsb, int8_t, 16, nscm_sat8(a - b))
NSCM_PI(nscm_paddusb, uint8_t, 16, nscm_satu8(a + b)) NSCM_PI(nscm_psubusb, uint8_t, 16, nscm_satu8(a - b))
NSCM_PI(nscm_paddsw, int16_t, 8, nscm_sat16(a + b)) NSCM_PI(nscm_psubsw, int16_t, 8, nscm_sat16(a - b))
NSCM_PI(nscm_paddusw, uint16_t, 8, nscm_satu16(a + b)) NSCM_PI(nscm_psubusw, uint16_t, 8, nscm_satu16(a - b))

/* Geser vektor: count dari xmm/imm; >= lebar lane → nol (psra: isi tanda). */
static inline void nscm_psllw(nscm_xmm* d, uint64_t n) { for (int i = 0; i < 8; i++) d->w[i] = n > 15 ? 0 : (uint16_t)(d->w[i] << n); }
static inline void nscm_pslld(nscm_xmm* d, uint64_t n) { for (int i = 0; i < 4; i++) d->d[i] = n > 31 ? 0 : d->d[i] << n; }
static inline void nscm_psllq(nscm_xmm* d, uint64_t n) { for (int i = 0; i < 2; i++) d->q[i] = n > 63 ? 0 : d->q[i] << n; }
static inline void nscm_psrlw(nscm_xmm* d, uint64_t n) { for (int i = 0; i < 8; i++) d->w[i] = n > 15 ? 0 : (uint16_t)(d->w[i] >> n); }
static inline void nscm_psrld(nscm_xmm* d, uint64_t n) { for (int i = 0; i < 4; i++) d->d[i] = n > 31 ? 0 : d->d[i] >> n; }
static inline void nscm_psrlq(nscm_xmm* d, uint64_t n) { for (int i = 0; i < 2; i++) d->q[i] = n > 63 ? 0 : d->q[i] >> n; }
static inline void nscm_psraw(nscm_xmm* d, uint64_t n) { for (int i = 0; i < 8; i++) d->sw[i] = (int16_t)(d->sw[i] >> (n > 15 ? 15 : n)); }
static inline void nscm_psrad(nscm_xmm* d, uint64_t n) { for (int i = 0; i < 4; i++) d->sd[i] = d->sd[i] >> (n > 31 ? 31 : n); }
static inline void nscm_pslldq(nscm_xmm* d, uint64_t n) { nscm_xmm r; memset(&r, 0, 16); if (n < 16) for (int i = (int)n; i < 16; i++) r.b[i] = d->b[i - n]; *d = r; }
static inline void nscm_psrldq(nscm_xmm* d, uint64_t n) { nscm_xmm r; memset(&r, 0, 16); if (n < 16) for (int i = 0; i + (int)n < 16; i++) r.b[i] = d->b[i + n]; *d = r; }

static inline uint32_t nscm_pmovmskb(const nscm_xmm* s) { uint32_t m = 0; for (int i = 0; i < 16; i++) m |= (uint32_t)(s->b[i] >> 7) << i; return m; }
static inline uint32_t nscm_movmskps(const nscm_xmm* s) { uint32_t m = 0; for (int i = 0; i < 4; i++) m |= (s->d[i] >> 31) << i; return m; }
static inline uint32_t nscm_movmskpd(const nscm_xmm* s) { return (uint32_t)((s->q[0] >> 63) | ((s->q[1] >> 63) << 1)); }

static inline void nscm_cvtdq2ps(nscm_xmm* d, const nscm_xmm* s) { for (int i = 0; i < 4; i++) d->f[i] = (float)s->sd[i]; }
static inline void nscm_cvttps2dq(nscm_xmm* d, const nscm_xmm* s) { for (int i = 0; i < 4; i++) d->d[i] = (uint32_t)nscm_cvt_f2i(s->f[i], 32, 1); }
static inline void nscm_cvtps2dq(nscm_xmm* d, const nscm_xmm* s) { for (int i = 0; i < 4; i++) d->d[i] = (uint32_t)nscm_cvt_f2i(s->f[i], 32, 0); }
static inline void nscm_cvtdq2pd(nscm_xmm* d, const nscm_xmm* s) { int32_t a = s->sd[0], b = s->sd[1]; d->g[0] = a; d->g[1] = b; }
static inline void nscm_cvtps2pd(nscm_xmm* d, const nscm_xmm* s) { float a = s->f[0], b = s->f[1]; d->g[0] = a; d->g[1] = b; }
static inline void nscm_cvtpd2ps(nscm_xmm* d, const nscm_xmm* s) { float a = (float)s->g[0], b = (float)s->g[1]; d->f[0] = a; d->f[1] = b; d->q[1] = 0; }
static inline void nscm_cvttpd2dq(nscm_xmm* d, const nscm_xmm* s) { uint32_t a = (uint32_t)nscm_cvt_f2i(s->g[0], 32, 1), b = (uint32_t)nscm_cvt_f2i(s->g[1], 32, 1); d->d[0] = a; d->d[1] = b; d->q[1] = 0; }
static inline void nscm_cvtss2sd(nscm_xmm* d, const nscm_xmm* s) { d->g[0] = (double)s->f[0]; }
static inline void nscm_cvtsd2ss(nscm_xmm* d, const nscm_xmm* s) { d->f[0] = (float)s->g[0]; }

/* SSE4.1 round: imm bit2=pakai MXCSR (dianggap nearest), bit1:0 mode. */
static inline double nscm_round(double v, int imm) {
    if (v != v) return nscm_qnand(v);
    int mode = (imm & 4) ? 0 : (imm & 3);
    switch (mode) { case 0: return nearbyint(v); case 1: return floor(v); case 2: return ceil(v); default: return trunc(v); }
}

#ifdef __cplusplus
}
#endif
#endif /* NSCM_RT_H */
