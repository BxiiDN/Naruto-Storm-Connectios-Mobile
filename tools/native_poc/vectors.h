/*
 * Vektor uji bersama. Dipakai identik oleh:
 *  - test_recomp.c (kode hasil rekompilasi, x86-64 host atau ARM64 Android), dan
 *  - native_ref.c  (byte x86-64 asli NSUNSC.exe dijalankan native di laptop, sebagai ground truth).
 * Keluaran teks keduanya harus identik byte-per-byte.
 */
#ifndef VECTORS_H
#define VECTORS_H
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "recomp_rt.h"

typedef struct {
    uint64_t (*hash)(uint64_t va, uint64_t len, uint64_t seed); /* 0x140eba300 */
    void (*srand)(uint32_t seed);                                 /* 0x14132d580 */
    uint32_t (*rand)(void);                                       /* 0x14132d1f0 nuccRand */
    uint32_t (*randi)(uint32_t n);                                /* 0x1410ac040 ccRandICore */
} api_t;

static void hex32(const uint8_t d[32], char out[65]) {
    for (int i = 0; i < 32; i++) sprintf(out + 2 * i, "%02x", d[i]);
}

static void report(const char *name, sha256_ctx *s, unsigned long n, const uint64_t *first, int nf) {
    uint8_t d[32]; char h[65];
    sha256_final(s, d); hex32(d, h);
    printf("%-26s n=%-7lu sha256=%s first=", name, n, h);
    for (int i = 0; i < nf; i++) printf("%s%llu", i ? "," : "", (unsigned long long)first[i]);
    printf("\n");
}

/* rdata: salinan isi .rdata dari file dan alamat virtualnya; string diumpankan via VA guest. */
static int run_vectors(const api_t *api, const uint8_t *rdata, uint64_t rdata_va, uint32_t rdata_len) {
    sha256_ctx s; uint64_t first[5]; unsigned long n; int fails = 0;

    /* 1) nuccRand tanpa seed: jalur seed internal 0x1571 (5489). */
    sha256_init(&s); n = 0;
    for (int i = 0; i < 5000; i++) {
        uint32_t v = api->rand();
        if (i < 5) first[i] = v;
        sha256_update(&s, &v, 4); n++;
    }
    report("nuccRand(unseeded)", &s, n, first, 5);
    /* Oracle independen: MT19937 referensi, init_genrand(5489) -> 3499211612; nuccRand = >> 1. */
    if (first[0] != (3499211612u >> 1)) { printf("ORACLE FAIL: MT19937 pertama %llu\n", (unsigned long long)first[0]); fails++; }
    else printf("oracle MT19937(5489)[0]>>1 = %u OK\n", 3499211612u >> 1);

    /* 2) seed eksplisit + ccRandICore. */
    static const uint32_t seeds[] = {0u, 1u, 5489u, 0x12345678u, 0xDEADBEEFu, 0xFFFFFFFFu};
    for (unsigned k = 0; k < sizeof seeds / sizeof seeds[0]; k++) {
        char name[64];
        api->srand(seeds[k]);
        sha256_init(&s); n = 0;
        for (int i = 0; i < 3000; i++) {
            uint32_t v = api->rand();
            if (i < 3) first[i] = v;
            sha256_update(&s, &v, 4); n++;
        }
        for (int i = 0; i < 2000; i++) {
            uint32_t lim = (uint32_t)((i * 7919u) % 100000u);
            uint32_t v = api->randi(lim);
            if (v > lim) { printf("RANGE FAIL ccRandICore(%u)=%u\n", lim, v); fails++; }
            if (i < 2) first[3 + i] = v;
            sha256_update(&s, &v, 4); n++;
        }
        snprintf(name, sizeof name, "seed=0x%08x", seeds[k]);
        report(name, &s, n, first, 5);
    }

    /* 3) Hash nama Nucc atas semua string ASCII nyata di .rdata game. */
    sha256_init(&s); n = 0;
    uint32_t i = 0;
    while (i < rdata_len) {
        uint32_t j = i;
        while (j < rdata_len && rdata[j] >= 0x20 && rdata[j] < 0x7f) j++;
        uint32_t len = j - i;
        if (j < rdata_len && rdata[j] == 0 && len >= 4 && len <= 256) {
            uint64_t h1 = api->hash(rdata_va + i, len, 5381);
            uint64_t h0 = api->hash(rdata_va + i, len, 0);
            if (n < 5) first[n] = h1;
            sha256_update(&s, &h1, 8); sha256_update(&s, &h0, 8); n++;
        }
        i = j + 1;
    }
    report("NuccHash(.rdata strings)", &s, n, first, 5);
    printf("RESULT %s\n", fails ? "FAIL" : "OK");
    return fails;
}
#endif
