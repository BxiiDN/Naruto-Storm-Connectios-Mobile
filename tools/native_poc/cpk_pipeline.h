/*
 * Uji pipeline aset CPK memakai kode game:
 *   1. baca byte entri mentah dari arsip CPK nyata (offset & ukuran dari daftar cpk_select.py);
 *   2. dekripsi in-place: callback Nucc 0x14136a140 (didaftarkan nuccCriFsLoaderImpl::Load
 *      lewat criFsLoader_SetInplaceDecryptionCbFunc);
 *   3. ukuran hasil: 0x1414ed3d4 (codec CRILAYLA, GetDecompressedSize);
 *   4. dekompresi: 0x1414ed338 (codec CRILAYLA, Decompress) bila FileSize != ExtractSize.
 * Langkah 2-4 dijalankan oleh kode game (native x86-64 di referensi, hasil rekompilasi di ARM64).
 * Harness hanya menyalin byte masuk/keluar dan mencatat SHA-256 hasil.
 */
#ifndef CPK_PIPELINE_H
#define CPK_PIPELINE_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "recomp_rt.h"

#define MAX_ENTRY (16u << 20)

typedef struct {
    uint64_t src, dst, obj;                                        /* alamat buffer di sisi pemanggil */
    void (*write)(uint64_t va, const uint8_t *b, size_t n);
    void (*read)(uint64_t va, uint8_t *b, size_t n);
    uint32_t (*decrypt)(uint64_t buf, uint32_t size);              /* 0x14136a140 */
    int32_t (*getsize)(uint64_t src, uint32_t size);               /* 0x1414ed3d4 */
    int64_t (*decompress)(uint64_t obj, uint64_t src, uint64_t n, uint64_t dst, uint32_t dn); /* 0x1414ed338 */
} cpk_api_t;

static void cpk_hex(const uint8_t *d, int n, char *o) { for (int i = 0; i < n; i++) sprintf(o + 2 * i, "%02x", d[i]); }

static int run_cpk(const cpk_api_t *api, const char *root, const char *list) {
    FILE *lf = fopen(list, "r");
    if (!lf) { fprintf(stderr, "daftar %s tidak ada\n", list); return 2; }
    static uint8_t in[MAX_ENTRY], out[MAX_ENTRY + 0x100];
    char line[2048], cpk[512], name[1024], path[1024], cur[1024] = "";
    FILE *cf = NULL;
    unsigned long entries = 0, comp = 0, size_ok = 0, nucc = 0, xfbin = 0, fails = 0;
    unsigned long long bytes_in = 0, bytes_out = 0;
    sha256_ctx all; sha256_init(&all);
    while (fgets(line, sizeof line, lf)) {
        unsigned long long off; unsigned fsz, esz;
        if (sscanf(line, "%511[^\t]\t%llu\t%u\t%u\t%1023[^\n]", cpk, &off, &fsz, &esz, name) != 5) continue;
        if (fsz > MAX_ENTRY || esz > MAX_ENTRY) continue;
        if (strcmp(cpk, cur) != 0) {
            if (cf) fclose(cf);
            snprintf(path, sizeof path, "%s/%s", root, cpk);
            cf = fopen(path, "rb");
            if (!cf) { fprintf(stderr, "tidak bisa membuka %s\n", path); return 2; }
            snprintf(cur, sizeof cur, "%s", cpk);
        }
        if (fseeko(cf, (off_t)off, SEEK_SET) != 0 || fread(in, 1, fsz, cf) != fsz) { fprintf(stderr, "baca gagal %s\n", name); return 2; }
        api->write(api->src, in, fsz);
        uint32_t dr = api->decrypt(api->src, fsz);
        size_t olen;
        int32_t gs = 0; int64_t dn = 0;
        if (fsz != esz) {
            comp++;
            gs = api->getsize(api->src, fsz);
            if ((uint32_t)gs == esz) size_ok++;
            dn = api->decompress(api->obj, api->src, fsz, api->dst, esz);
            if (dn <= 0 || (uint64_t)dn > esz) { olen = 0; fails++; }
            else olen = (size_t)dn;
            if (olen) api->read(api->dst, out, olen);
        } else {
            olen = fsz;
            api->read(api->src, out, olen);
        }
        if (olen != esz) fails++;
        size_t nl = strlen(name);
        int is_xfbin = nl > 6 && strcmp(name + nl - 6, ".xfbin") == 0;
        if (is_xfbin) { xfbin++; if (olen >= 4 && memcmp(out, "NUCC", 4) == 0) nucc++; }
        uint8_t d[32]; char h[65];
        sha256(out, olen, d); cpk_hex(d, 32, h);
        sha256_update(&all, d, 32);
        printf("%s\t%s\tin=%u out=%zu ret=%u size=%d dec=%lld sha256=%s\n", cpk, name, fsz, olen, dr, gs, (long long)dn, h);
        entries++; bytes_in += fsz; bytes_out += olen;
    }
    if (cf) fclose(cf);
    fclose(lf);
    uint8_t d[32]; char h[65];
    sha256_final(&all, d); cpk_hex(d, 32, h);
    printf("TOTAL entri=%lu terkompresi=%lu ukuran_cocok=%lu xfbin_berawal_NUCC=%lu/%lu gagal=%lu masuk=%llu keluar=%llu\n",
           entries, comp, size_ok, nucc, xfbin, fails, bytes_in, bytes_out);
    printf("DIGEST %s\n", h);
    printf("RESULT %s\n", fails ? "FAIL" : "OK");
    return fails ? 1 : 0;
}
#endif
