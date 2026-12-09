/*
 * Vektor uji bersama. Dipakai identik oleh:
 *  - test_recomp.c (kode hasil rekompilasi, x86-64 host atau ARM64 Android), dan
 *  - native_ref.c  (byte x86-64 asli NSUNSC.exe dijalankan native di laptop, sebagai ground truth).
 * Keluaran teks keduanya harus identik byte-per-byte.
 *
 * Selain dibandingkan dengan byte asli, setiap keluaran juga dicek terhadap oracle independen:
 *  - MT19937 referensi (Matsumoto & Nishimura), ditulis dari spesifikasi publik;
 *  - hash nama Nucc sesuai disassembly 0x140eba300.
 * Oracle hanya alat pemeriksa; yang diuji tetap kode game hasil rekompilasi.
 */
#ifndef VECTORS_H
#define VECTORS_H
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include "recomp_rt.h"

#define VA_MT_STATE 0x14974c700ull
#define VA_MT_INDEX 0x1420ce620ull

typedef struct {
    uint64_t (*hash)(uint64_t va, uint64_t len, uint64_t seed); /* 0x140eba300 */
    void (*srand)(uint32_t seed);                                 /* 0x14132d580 */
    uint32_t (*rand)(void);                                       /* 0x14132d1f0 nuccRand */
    uint32_t (*randi)(uint32_t n);                                /* 0x1410ac040 ccRandICore */
    uint64_t (*put)(const void *buf, size_t len);                 /* salin input ke memori guest, kembalikan VA */
    uint32_t (*peek32)(uint64_t va);                              /* baca global game (state MT) */
} api_t;

/* ---- oracle ---- */
typedef struct { uint32_t mt[624]; int i; } mtref_t;
static void mtref_seed(mtref_t *m, uint32_t s) {
    m->mt[0] = s;
    for (int i = 1; i < 624; i++) m->mt[i] = 1812433253u * (m->mt[i - 1] ^ (m->mt[i - 1] >> 30)) + (uint32_t)i;
    m->i = 624;
}
static uint32_t mtref_next(mtref_t *m) {
    if (m->i >= 624) {
        for (int k = 0; k < 624; k++) {
            uint32_t y = (m->mt[k] & 0x80000000u) | (m->mt[(k + 1) % 624] & 0x7fffffffu);
            m->mt[k] = m->mt[(k + 397) % 624] ^ (y >> 1) ^ ((y & 1u) ? 0x9908b0dfu : 0u);
        }
        m->i = 0;
    }
    uint32_t y = m->mt[m->i++];
    y ^= y >> 11; y ^= (y << 7) & 0x9d2c5680u; y ^= (y << 15) & 0xefc60000u; y ^= y >> 18;
    return y;
}
static uint64_t hashref(const uint8_t *p, uint64_t len, uint64_t h) {
    while (len) {
        uint8_t c = p[--len];
        uint64_t v = (c >= 'A' && c <= 'Z') ? (uint64_t)c + 0x20 : c;
        h = (h * 33u) ^ v;
    }
    return h;
}
static uint64_t xs_state = 0x9E3779B97F4A7C15ull;
static uint64_t xs(void) { xs_state ^= xs_state << 13; xs_state ^= xs_state >> 7; xs_state ^= xs_state << 17; return xs_state; }

/* ---- laporan ---- */
static unsigned long g_total, g_oracle_fail;
static void hex32(const uint8_t d[32], char out[65]) { for (int i = 0; i < 32; i++) sprintf(out + 2 * i, "%02x", d[i]); }
static void report(const char *name, sha256_ctx *s, unsigned long n) {
    uint8_t d[32]; char h[65];
    sha256_final(s, d); hex32(d, h);
    printf("%-34s n=%-9lu sha256=%s\n", name, n, h);
    g_total += n;
}
static void ofail(const char *what, unsigned long idx, uint64_t got, uint64_t want) {
    if (g_oracle_fail++ < 10) printf("ORACLE FAIL %s #%lu got=%llu want=%llu\n", what, idx, (unsigned long long)got, (unsigned long long)want);
}
static void mt_state_digest(const api_t *api, sha256_ctx *s) {
    for (int i = 0; i < 624; i++) { uint32_t v = api->peek32(VA_MT_STATE + 4u * (uint64_t)i); sha256_update(s, &v, 4); }
    uint32_t idx = api->peek32(VA_MT_INDEX); sha256_update(s, &idx, 4);
}
/* Bandingkan state internal game dengan oracle (setelah keluaran yang sama). */
static void mt_state_check(const api_t *api, const mtref_t *m, const char *what) {
    uint32_t idx = api->peek32(VA_MT_INDEX);
    if ((int)idx != m->i) { ofail(what, 0, idx, (uint64_t)m->i); return; }
    for (int i = 0; i < 624; i++) {
        uint32_t v = api->peek32(VA_MT_STATE + 4u * (uint64_t)i);
        if (v != m->mt[i]) { ofail(what, (unsigned long)i, v, m->mt[i]); return; }
    }
}

static void rng_run(const api_t *api, mtref_t *m, sha256_ctx *s, unsigned long count, unsigned long *n, const char *what) {
    for (unsigned long i = 0; i < count; i++) {
        uint32_t v = api->rand(), w = mtref_next(m) >> 1;
        if (v != w) ofail(what, i, v, w);
        sha256_update(s, &v, 4); (*n)++;
    }
}

static int run_vectors(const api_t *api, const uint8_t *rdata, uint64_t rdata_va, uint32_t rdata_len) {
    sha256_ctx s; unsigned long n; mtref_t m; char name[64];

    /* A. nuccRand tanpa seed (harus pertama): jalur index=625 -> seed internal 5489. */
    sha256_init(&s); n = 0; mtref_seed(&m, 5489u);
    rng_run(api, &m, &s, 5000, &n, "unseeded");
    mt_state_check(api, &m, "unseeded-state");
    mt_state_digest(api, &s);
    report("A nuccRand unseeded +state", &s, n);

    /* B. Seed batas: tiap seed 1300 keluaran (melewati twist pada 624 dan 1248) + state penuh. */
    static const uint32_t edge[] = {0u, 1u, 2u, 0x7FFFFFFFu, 0x80000000u, 0x80000001u, 0xFFFFFFFEu, 0xFFFFFFFFu,
                                    5489u, 19650218u, 0x12345678u, 0xDEADBEEFu};
    sha256_init(&s); n = 0;
    for (unsigned k = 0; k < sizeof edge / sizeof edge[0]; k++) {
        api->srand(edge[k]); mtref_seed(&m, edge[k]);
        mt_state_check(api, &m, "seed-state");
        rng_run(api, &m, &s, 1300, &n, "edge-seed");
        mt_state_check(api, &m, "edge-state");
        mt_state_digest(api, &s);
    }
    report("B 12 seed batas x1300 +state", &s, n);

    /* C. 1000 seed acak x 700 keluaran. */
    sha256_init(&s); n = 0;
    for (int k = 0; k < 1000; k++) {
        uint32_t sd = (uint32_t)xs();
        api->srand(sd); mtref_seed(&m, sd);
        rng_run(api, &m, &s, 700, &n, "rand-seed");
    }
    report("C 1000 seed acak x700", &s, n);

    /* D. Deret panjang: 2.000.000 keluaran dari satu seed (3205 kali twist). */
    sha256_init(&s); n = 0;
    api->srand(42u); mtref_seed(&m, 42u);
    rng_run(api, &m, &s, 2000000, &n, "long");
    mt_state_check(api, &m, "long-state");
    report("D 2.000.000 keluaran seed=42", &s, n);

    /* E. Re-seed di tengah deret (index tidak di batas). */
    sha256_init(&s); n = 0;
    for (int k = 0; k < 50; k++) {
        uint32_t sd = (uint32_t)xs(); unsigned long pre = xs() % 1500;
        api->srand(sd); mtref_seed(&m, sd);
        rng_run(api, &m, &s, pre, &n, "pre");
        sd = (uint32_t)xs(); api->srand(sd); mtref_seed(&m, sd);
        rng_run(api, &m, &s, 700, &n, "reseed");
    }
    report("E 50 re-seed tengah deret", &s, n);

    /* F. ccRandICore: n batas + 100.000 n acak; oracle (r | 0x80000000) % (n + 1). */
    static const uint32_t lims[] = {0u, 1u, 2u, 3u, 7u, 100u, 0x7FFFFFFEu, 0x7FFFFFFFu, 0x80000000u, 0x80000001u,
                                    0xFFFFFFFDu, 0xFFFFFFFEu};
    sha256_init(&s); n = 0;
    api->srand(7u); mtref_seed(&m, 7u);
    for (unsigned k = 0; k < sizeof lims / sizeof lims[0]; k++) {
        for (int j = 0; j < 200; j++) {
            uint32_t v = api->randi(lims[k]);
            uint32_t w = (uint32_t)((uint64_t)((mtref_next(&m) >> 1) | 0x80000000u) % ((uint64_t)lims[k] + 1));
            if (v != w) ofail("randi-edge", (unsigned long)j, v, w);
            sha256_update(&s, &v, 4); n++;
        }
    }
    for (int j = 0; j < 100000; j++) {
        uint32_t lim = (uint32_t)xs(); if (lim == 0xFFFFFFFFu) lim = 0;
        uint32_t v = api->randi(lim);
        uint32_t w = (uint32_t)((uint64_t)((mtref_next(&m) >> 1) | 0x80000000u) % ((uint64_t)lim + 1));
        if (v != w) ofail("randi", (unsigned long)j, v, w);
        sha256_update(&s, &v, 4); n++;
    }
    report("F ccRandICore batas+100k acak", &s, n);

    /* G. Hash: panjang 0, semua 1 byte, semua 2 byte, seed batas. */
    static const uint64_t hseeds[] = {0ull, 1ull, 5381ull, 0x7FFFFFFFFFFFFFFFull, 0x8000000000000000ull, 0xFFFFFFFFFFFFFFFFull};
    uint8_t buf2[2];
    sha256_init(&s); n = 0;
    for (unsigned k = 0; k < sizeof hseeds / sizeof hseeds[0]; k++) {
        uint64_t va = api->put("", 0);
        uint64_t h = api->hash(va, 0, hseeds[k]);
        if (h != hseeds[k]) ofail("hash-len0", k, h, hseeds[k]);
        sha256_update(&s, &h, 8); n++;
        for (int b = 0; b < 256; b++) {
            buf2[0] = (uint8_t)b; va = api->put(buf2, 1);
            h = api->hash(va, 1, hseeds[k]);
            uint64_t w = hashref(buf2, 1, hseeds[k]);
            if (h != w) ofail("hash-1byte", (unsigned long)b, h, w);
            sha256_update(&s, &h, 8); n++;
        }
    }
    for (int b = 0; b < 65536; b++) {
        buf2[0] = (uint8_t)b; buf2[1] = (uint8_t)(b >> 8);
        uint64_t va = api->put(buf2, 2);
        uint64_t h = api->hash(va, 2, 5381), w = hashref(buf2, 2, 5381);
        if (h != w) ofail("hash-2byte", (unsigned long)b, h, w);
        sha256_update(&s, &h, 8); n++;
    }
    report("G hash len0/1/2 byte, seed batas", &s, n);

    /* H. 20.000 buffer biner acak (termasuk NUL di tengah), panjang 1..4096, seed acak. */
    static uint8_t big[1u << 20];
    sha256_init(&s); n = 0;
    for (int k = 0; k < 20000; k++) {
        uint32_t len = 1 + (uint32_t)(xs() % 4096); uint64_t sd = xs();
        for (uint32_t i = 0; i < len; i++) big[i] = (uint8_t)xs();
        uint64_t va = api->put(big, len);
        uint64_t h = api->hash(va, len, sd), w = hashref(big, len, sd);
        if (h != w) ofail("hash-rand", (unsigned long)k, h, w);
        sha256_update(&s, &h, 8); n++;
    }
    /* Satu buffer 1 MiB. */
    for (uint32_t i = 0; i < sizeof big; i++) big[i] = (uint8_t)xs();
    {
        uint64_t va = api->put(big, sizeof big);
        uint64_t h = api->hash(va, sizeof big, 5381), w = hashref(big, sizeof big, 5381);
        if (h != w) ofail("hash-1MiB", 0, h, w);
        sha256_update(&s, &h, 8); n++;
    }
    report("H hash 20k buffer acak + 1 MiB", &s, n);

    /* I. Semua string ASCII nyata di .rdata game, dibaca dari alamat aslinya. */
    sha256_init(&s); n = 0;
    uint32_t i = 0;
    while (i < rdata_len) {
        uint32_t j = i;
        while (j < rdata_len && rdata[j] >= 0x20 && rdata[j] < 0x7f) j++;
        uint32_t len = j - i;
        if (j < rdata_len && rdata[j] == 0 && len >= 4 && len <= 256) {
            uint64_t h1 = api->hash(rdata_va + i, len, 5381), h0 = api->hash(rdata_va + i, len, 0);
            if (h1 != hashref(rdata + i, len, 5381)) ofail("hash-rdata", n, h1, hashref(rdata + i, len, 5381));
            sha256_update(&s, &h1, 8); sha256_update(&s, &h0, 8); n += 2;
        }
        i = j + 1;
    }
    report("I hash string .rdata", &s, n);

    snprintf(name, sizeof name, "%lu", g_total);
    printf("TOTAL keluaran %s, oracle mismatch %lu\n", name, g_oracle_fail);
    printf("RESULT %s\n", g_oracle_fail ? "FAIL" : "OK");
    return g_oracle_fail ? 1 : 0;
}
#endif
