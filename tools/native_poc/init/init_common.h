/*
 * Titik pemeriksaan inisialisasi: jalankan fungsi init game dari state image segar, lalu catat
 * state yang terlihat (register non-volatil, halaman memori yang berubah). Sama untuk referensi
 * x86-64 asli dan hasil rekompilasi; laporan keduanya di-diff.
 */
#ifndef INIT_COMMON_H
#define INIT_COMMON_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_rt.h"
#include "w32.h"

#define NSUNSC_SHA "cecf0405b5ac00b9b9c95e8ff594bde5f8543413b6308f74991c701218b20d1e"
/* TEB/TLS/stack guest di rentang yang lolos uji reservasi Pad 6 */
#define G_TEB       0x400000000ull
#define G_TLSARRAY  0x400001000ull
#define G_TLSBLOCK  0x400002000ull
#define G_STACK_LO  0x400100000ull
#define G_STACK_HI  0x400900000ull
#define G_SP0       (G_STACK_HI - 0x1000)
/* IMAGE_TLS_DIRECTORY NSUNSC.exe */
#define TLS_TMPL_LO 0x141CD6960ull
#define TLS_TMPL_HI 0x141CD9D8Dull
#define TLS_INDEX_VA 0x149752C10ull
#define ENTRY_VA     0x1414426CCull   /* AddressOfEntryPoint (wWinMainCRTStartup) */
#define WINMAIN_VA   0x1406110D0ull   /* titik henti default */
#define TLS_CB_TABLE 0x141760B90ull   /* AddressOfCallBacks */
#define G_SP_TOP     (G_SP0 - 8)      /* rsp guest awal: seolah-olah di dalam call (rsp = 8 mod 16) */

typedef struct {
    void (*rd)(uint64_t va, void *p, size_t n);
    void (*wr)(uint64_t va, const void *p, size_t n);
    int (*page)(uint64_t va, uint8_t out[4096]);   /* isi halaman saat ini; 0 = sama dengan awal (tak disentuh) */
} side_t;

static void teb_setup(const side_t *s) {
    uint64_t v;
    v = G_TEB; s->wr(G_TEB + 0x30, &v, 8);
    v = G_TLSARRAY; s->wr(G_TEB + 0x58, &v, 8);
    v = G_TLSBLOCK; s->wr(G_TLSARRAY, &v, 8);            /* indeks TLS exe = 0 (nilai awal di image) */
    uint8_t b[256];
    for (uint64_t a = TLS_TMPL_LO; a < TLS_TMPL_HI; a += sizeof b) {
        size_t n = (size_t)(TLS_TMPL_HI - a < sizeof b ? TLS_TMPL_HI - a : sizeof b);
        s->rd(a, b, n); s->wr(G_TLSBLOCK + (a - TLS_TMPL_LO), b, n);
    }
}

/* callback TLS dari image (dibaca lewat sisi) */
static int tls_callbacks(const side_t *s, uint64_t *cb, int max) {
    int n = 0; uint64_t v;
    for (; n < max; n++) { s->rd(TLS_CB_TABLE + 8ull * (uint64_t)n, &v, 8); if (!v) break; cb[n] = v; }
    return n;
}
static void hex32(const uint8_t *d, char *o) { for (int i = 0; i < 32; i++) sprintf(o + 2 * i, "%02x", d[i]); }

/* Laporan: register + setiap halaman yang berubah dari isi awal pada rentang yang diperiksa. */
static void report(const side_t *s, const uint64_t *regs, FILE *out) {
    fprintf(out, "PROGRESS initterm_xc_selesai=%llu terakhir=0x%llx berikut=0x%llx\n", (unsigned long long)w32_progress.initterm_done,
            (unsigned long long)w32_progress.initterm_last, (unsigned long long)w32_progress.initterm_next);
    if (regs) {
    static const char *RN[16] = { "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15" };
    static const int NONVOL[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 13, 14, 15 };   /* argumen + non-volatil */
    for (unsigned k = 0; k < sizeof NONVOL / sizeof *NONVOL; k++) fprintf(out, "REG %s=%016llx\n", RN[NONVOL[k]], (unsigned long long)regs[NONVOL[k]]);
    }
    uint64_t rva[64 + 1024], rlen[64 + 1024]; int nr = 0;
    rva[nr] = 0x141f66000ull; rlen[nr++] = 0x7c30000ull;          /* .data + BSS */
    rva[nr] = 0x149cef000ull; rlen[nr++] = 0x3000ull;             /* .msvcjmc */
    rva[nr] = G_TEB; rlen[nr++] = 0x6000ull;                      /* TEB + TLS */
    nr += w32_committed(rva + nr, rlen + nr, 1024);
    sha256_ctx all; sha256_init(&all);
    unsigned long changed = 0, scanned = 0;
    static uint8_t cur[4096], ini[4096];
    for (int r = 0; r < nr; r++)
        for (uint64_t a = rva[r]; a < rva[r] + rlen[r]; a += 4096) {
            scanned++;
            if (!s->page(a, cur)) continue;
            rt_page_initial(a, ini);
            if (memcmp(cur, ini, 4096) == 0) continue;
            uint8_t d[32]; char h[65]; sha256(cur, 4096, d); hex32(d, h);
            fprintf(out, "PAGE %016llx %s\n", (unsigned long long)a, h);
            const char *dd = getenv("NSCM_DUMP_DIR");
            if (dd) { char fn[512]; snprintf(fn, sizeof fn, "%s/%016llx.bin", dd, (unsigned long long)a); FILE *f = fopen(fn, "wb"); if (f) { fwrite(cur, 1, 4096, f); fclose(f); } }
            sha256_update(&all, &a, 8); sha256_update(&all, d, 32); changed++;
        }
    for (int r = 3; r < nr && r < 3 + 1024; r++) fprintf(out, "COMMIT %016llx +%llx\n", (unsigned long long)rva[r], (unsigned long long)rlen[r]);
    const char *dd = getenv("NSCM_DUMP_DIR");
    if (dd) for (uint64_t a = G_SP0 - 0x8000; a < G_STACK_HI; a += 4096) {   /* stack guest: hanya untuk diagnosis */
        char fn[512]; snprintf(fn, sizeof fn, "%s/stack_%016llx.bin", dd, (unsigned long long)a);
        if (s->page(a, cur)) { FILE *f = fopen(fn, "wb"); if (f) { fwrite(cur, 1, 4096, f); fclose(f); } }
    }
    uint8_t d[32]; char h[65]; sha256_final(&all, d); hex32(d, h);
    fprintf(out, "SUMMARY halaman_diperiksa=%lu halaman_berubah=%lu region_commit=%d DIGEST %s\n", scanned, changed, nr - 3, h);
}
#endif
