/* Vektor uji diferensial M1: sama untuk referensi x86-64 asli dan hasil rekompilasi. */
#ifndef M1_VECTORS_H
#define M1_VECTORS_H
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "recomp_rt.h"

typedef uint64_t u64;
static u64 m1_rotl(u64 x, int r) { return (x << r) | (x >> (64 - r)); }
/* Implementasi ext.dll!ext_mix (sama di kedua sisi). */
static u64 ext_mix_impl(u64 a, u64 b) { return (m1_rotl(a, 9) ^ (b * 0x100000001b3ull)) + 0x1234; }

/* Ekspor PE dari byte file (hanya untuk menemukan alamat fungsi uji). */
static uint32_t m1_le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static const uint8_t *m1_rva(const uint8_t *f, uint32_t rva) {
    uint32_t pe = m1_le32(f + 0x3c); uint16_t ns = f[pe + 6] | f[pe + 7] << 8, opt = f[pe + 20] | f[pe + 21] << 8;
    const uint8_t *sh = f + pe + 24 + opt;
    for (int i = 0; i < ns; i++, sh += 40) {
        uint32_t va = m1_le32(sh + 12), sz = m1_le32(sh + 16), rp = m1_le32(sh + 20);
        if (rva >= va && rva < va + sz) return f + rp + (rva - va);
    }
    return NULL;
}
static u64 m1_export(const char *name) {
    size_t n; const uint8_t *f = rt_file_bytes(&n);
    uint32_t pe = m1_le32(f + 0x3c); const uint8_t *oh = f + pe + 24;
    u64 base = m1_le32(oh + 24) | (u64)m1_le32(oh + 28) << 32;
    const uint8_t *ed = m1_rva(f, m1_le32(oh + 112));
    uint32_t nn = m1_le32(ed + 24);
    const uint8_t *fn = m1_rva(f, m1_le32(ed + 28)), *nm = m1_rva(f, m1_le32(ed + 32)), *ord = m1_rva(f, m1_le32(ed + 36));
    for (uint32_t i = 0; i < nn; i++)
        if (strcmp((const char *)m1_rva(f, m1_le32(nm + 4 * i)), name) == 0)
            return base + m1_le32(fn + 4 * (ord[2 * i] | ord[2 * i + 1] << 8));
    fprintf(stderr, "ekspor %s tidak ada\n", name);
    return 0;
}
/* Slot IAT untuk dll!name. */
static __attribute__((unused)) u64 m1_iat_slot(const char *fname) {
    size_t n; const uint8_t *f = rt_file_bytes(&n);
    uint32_t pe = m1_le32(f + 0x3c); const uint8_t *oh = f + pe + 24;
    u64 base = m1_le32(oh + 24) | (u64)m1_le32(oh + 28) << 32;
    for (const uint8_t *d = m1_rva(f, m1_le32(oh + 112 + 8)); m1_le32(d + 12); d += 20) {
        const uint8_t *ilt = m1_rva(f, m1_le32(d)); uint32_t iat = m1_le32(d + 16);
        for (int k = 0; m1_le32(ilt + 8 * k); k++)
            if (strcmp((const char *)m1_rva(f, m1_le32(ilt + 8 * k) + 2), fname) == 0) return base + iat + 8 * k;
    }
    return 0;
}

static const char *M1_TESTS[] = { "t_fptr", "t_virtual", "t_callback", "t_tail", "t_switch_clang",
                                   "t_switch_msvc", "t_switch_msvc_byte", "t_import_ptr",
                                   "m2_cmpxchg", "m2_xchg_xadd", "m2_bt", "m2_sbb_adc", "m2_rot", "m2_mul", "m2_sse", "m2_gs",
                                   "m2_fp32", "m2_fp64", "m2_cvt",
                                   "m2_packed_mov", "m2_packed_fp", "m2_int_misc" };
/* Nilai batas float (pola bit): +-0, subnormal min/max, normal min, maks, +-inf, QNaN/SNaN dgn payload,
   indefinite, tie pembulatan, 2^31, 2^63, dsb. */
static const uint32_t FE[] = { 0x00000000, 0x80000000, 0x00000001, 0x80000001, 0x007FFFFF, 0x00800000, 0x7F7FFFFF,
    0xFF7FFFFF, 0x7F800000, 0xFF800000, 0x7FC00000, 0xFFC00000, 0x7FC12345, 0x7F800001, 0xFF812345, 0x3F800000,
    0xBF800000, 0x3FC00000, 0x40200000, 0x3DCCCCCD, 0x4F000000, 0xCF000000, 0x4F000001, 0x5F000000, 0xDF000000,
    0x3F000000, 0x40400000, 0x7149F2CA, 0x0DA24260, 0x34000000, 0x4B000001, 0xCB7FFFFF };
static const uint64_t DE[] = { 0, 0x8000000000000000ull, 1, 0x8000000000000001ull, 0x000FFFFFFFFFFFFFull,
    0x0010000000000000ull, 0x7FEFFFFFFFFFFFFFull, 0x7FF0000000000000ull, 0xFFF0000000000000ull, 0x7FF8000000000000ull,
    0xFFF8000000000000ull, 0x7FF8000000012345ull, 0x7FF0000000000001ull, 0xFFF4000000ABCDEFull, 0x3FF0000000000000ull,
    0xBFF0000000000000ull, 0x3FF8000000000000ull, 0x4004000000000000ull, 0x3FB999999999999Aull, 0x41E0000000000000ull,
    0xC1E0000000000000ull, 0x41DFFFFFFFC00000ull, 0xC1E0000000200000ull, 0x43E0000000000000ull, 0xC3E0000000000000ull,
    0x43DFFFFFFFFFFFFFull, 0x3FE0000000000000ull, 0x4002000000000000ull, 0x36A0000000000000ull, 0x47EFFFFFE0000000ull,
    0x47EFFFFFF0000000ull, 0x380FFFFFE0000000ull };
/* TEB/TLS uji di alamat tetap yang sama untuk kedua sisi (rentang ini lolos uji reservasi di Pad 6). */
#define M1_TEB   0x400000000ull
#define M1_TLSA  0x400001000ull
#define M1_TLSB  0x400002000ull
#define M1_NT (sizeof M1_TESTS / sizeof *M1_TESTS)

static void m1_hex(const uint8_t *d, char *o) { for (int i = 0; i < 32; i++) sprintf(o + 2 * i, "%02x", d[i]); }

/* Isi awal TEB/TLS (sama di kedua sisi); w64 menulis ke memori sisi masing-masing. */
static void m1_teb_init(void (*w64)(u64 va, u64 v)) {
    w64(M1_TEB + 0x30, M1_TEB);
    w64(M1_TEB + 0x58, M1_TLSA);
    w64(M1_TLSA, M1_TLSB);
    for (int k = 0; k < 8; k++) w64(M1_TLSB + 8 * k, 0x1111111111111111ull * (u64)(k + 1));
}

static int m1_run(u64 (*call)(u64 va, u64 a, u64 b)) {
    static const u64 edge[] = { 0, 1, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12, 13, 15, 16, 31, 32, 39, 40, 41, 62, 63, 64, 255,
                                0x7fffffffffffffffull, 0x8000000000000000ull, 0xfffffffffffffffeull, ~0ull };
    const int ne = sizeof edge / sizeof *edge;
    unsigned long total = 0;
    sha256_ctx all; sha256_init(&all);
    for (unsigned t = 0; t < M1_NT; t++) {
        u64 va = m1_export(M1_TESTS[t]);
        if (!va) return 2;
        sha256_ctx s; sha256_init(&s);
        unsigned long n = 0;
        for (int i = 0; i < ne; i++)
            for (int j = 0; j < ne; j++) { u64 r = call(va, edge[i], edge[j]); sha256_update(&s, &r, 8); n++; }
        if (strncmp(M1_TESTS[t], "m2_fp", 5) == 0 || strcmp(M1_TESTS[t], "m2_cvt") == 0 || strcmp(M1_TESTS[t], "m2_packed_fp") == 0) {
            const int nf = sizeof FE / sizeof *FE, nd = sizeof DE / sizeof *DE;
            for (int i = 0; i < nf; i++)
                for (int j = 0; j < nf; j++) {
                    u64 r = call(va, 0xA5A5A5A500000000ull | FE[i], 0x5A5A5A5A00000000ull | FE[j]); sha256_update(&s, &r, 8);
                    r = call(va, (u64)FE[i] << 32 | FE[j], (u64)FE[j] << 32 | FE[i]); sha256_update(&s, &r, 8); n += 2;
                }
            for (int i = 0; i < nd; i++)
                for (int j = 0; j < nd; j++) { u64 r = call(va, DE[i], DE[j]); sha256_update(&s, &r, 8); n++; }
            for (int i = 0; i < nd; i++)
                for (int j = 0; j < nf; j++) { u64 r = call(va, DE[i] ^ FE[j], DE[i]); sha256_update(&s, &r, 8); n++; }
        }
        u64 x = 0x243F6A8885A308D3ull ^ t;
        for (int k = 0; k < 20000; k++) {
            x ^= x << 13; x ^= x >> 7; x ^= x << 17; u64 a = x;
            x ^= x << 13; x ^= x >> 7; x ^= x << 17; u64 b = x;
            u64 r = call(va, a, b); sha256_update(&s, &r, 8); n++;
        }
        uint8_t d[32]; char h[65];
        sha256_final(&s, d); m1_hex(d, h); sha256_update(&all, d, 32);
        printf("%-20s %#llx n=%lu sha256=%s\n", M1_TESTS[t], (unsigned long long)va, n, h);
        total += n;
    }
    uint8_t d[32]; char h[65]; sha256_final(&all, d); m1_hex(d, h);
    printf("TOTAL panggilan %lu DIGEST %s\n", total, h);
    return 0;
}
#endif
