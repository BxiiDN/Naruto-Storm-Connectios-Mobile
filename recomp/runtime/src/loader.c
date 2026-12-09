/*
 * Loader image PE: memetakan section dari EXE milik pengguna ke memori (tanpa izin eksekusi —
 * kode x86 tidak pernah dijalankan; yang berjalan adalah fungsi C hasil rekompilasi),
 * menerapkan relokasi, mengisi IAT dengan thunk shim Win32, dan menyiapkan TLS statis.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "rt_internal.h"

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

static uint32_t g_tls_dir, g_tls_size;

static uint32_t crc32_buf(const uint8_t* p, size_t n) {
    static uint32_t table[256];
    static int init;
    if (!init) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        init = 1;
    }
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) c = table[(c ^ p[i]) & 0xff] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static int read_file(const char* path, uint8_t** out, size_t* len) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -errno;
    struct stat st;
    if (fstat(fd, &st) != 0) { int e = -errno; close(fd); return e; }
    uint8_t* buf = malloc((size_t)st.st_size + 1);
    if (!buf) { close(fd); return -ENOMEM; }
    size_t got = 0;
    while (got < (size_t)st.st_size) {
        ssize_t r = read(fd, buf + got, (size_t)st.st_size - got);
        if (r < 0) { if (errno == EINTR) continue; int e = -errno; free(buf); close(fd); return e; }
        if (r == 0) break;
        got += (size_t)r;
    }
    close(fd);
    *out = buf; *len = got;
    return 0;
}

#define RD16(p, o) ((uint32_t)(p)[o] | ((uint32_t)(p)[(o) + 1] << 8))
#define RD32(p, o) (RD16(p, o) | (RD16(p, (o) + 2) << 16))

int nscm_load_image(const char* exe_path, char* err, size_t errlen) {
    uint8_t* f = NULL;
    size_t n = 0;
    int r = read_file(exe_path, &f, &n);
    if (r) { snprintf(err, errlen, "EXE tidak dapat dibaca (%s): %s", exe_path, strerror(-r)); return -1; }

    const nscm_gen_info* gi = &nscm_gen_image;
    if (n != gi->file_size || crc32_buf(f, n) != gi->file_crc32) {
        snprintf(err, errlen, "EXE berbeda dari yang direkompilasi (ukuran %zu vs %llu). Rekompilasi ulang dari EXE ini.",
                 n, (unsigned long long)gi->file_size);
        free(f); return -1;
    }
    uint32_t pe = RD32(f, 0x3C);
    uint32_t nsec = RD16(f, pe + 6), optSize = RD16(f, pe + 20);
    uint32_t opt = pe + 24;
    uint64_t pref; memcpy(&pref, f + opt + 24, 8);
    uint32_t sizeOfImage = RD32(f, opt + 56), sizeOfHeaders = RD32(f, opt + 60);
    uint32_t ndirs = RD32(f, opt + 108);
#define DIR_RVA(i) ((uint32_t)(i) < ndirs ? RD32(f, opt + 112 + (i) * 8) : 0u)
#define DIR_SIZE(i) ((uint32_t)(i) < ndirs ? RD32(f, opt + 116 + (i) * 8) : 0u)

    /* NSCM_FORCE_RELOC=1: uji jalur relokasi (image sengaja tidak di basis pilihan). */
    const char* force = getenv("NSCM_FORCE_RELOC");
    void* base = (force && *force == '1') ? MAP_FAILED
        : mmap((void*)(uintptr_t)pref, sizeOfImage, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (base == MAP_FAILED || (uintptr_t)base != pref) {
        if (base != MAP_FAILED) munmap(base, sizeOfImage);
        base = mmap(NULL, sizeOfImage, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (base == MAP_FAILED) { snprintf(err, errlen, "memori untuk image tidak cukup (%u byte)", sizeOfImage); free(f); return -1; }
        nscm_log("image tidak dapat dipetakan di basis %#llx, memakai %p (relokasi)", (unsigned long long)pref, base);
    }
    uint8_t* img = base;
    nscm_image_base = (uintptr_t)base;
    memcpy(img, f, sizeOfHeaders < n ? sizeOfHeaders : n);
    for (uint32_t i = 0; i < nsec; i++) {
        uint32_t s = opt + optSize + i * 40;
        uint32_t va = RD32(f, s + 12), rawSize = RD32(f, s + 16), raw = RD32(f, s + 20);
        if (raw && rawSize && raw < n) {
            uint32_t len = rawSize;
            if (raw + len > n) len = (uint32_t)(n - raw);
            if (va + len > sizeOfImage) len = va < sizeOfImage ? sizeOfImage - va : 0;
            memcpy(img + va, f + raw, len);
        }
    }

    /* Relokasi DIR64 bila basis berbeda. */
    int64_t delta = (int64_t)((uint64_t)nscm_image_base - pref);
    if (delta) {
        uint32_t rr = DIR_RVA(5), rn = DIR_SIZE(5), o = 0;
        if (!rr) { snprintf(err, errlen, "image butuh relokasi tetapi tidak punya .reloc"); free(f); return -1; }
        while (o + 8 <= rn) {
            uint32_t page = RD32(img, rr + o), bs = RD32(img, rr + o + 4);
            if (bs < 8) break;
            for (uint32_t k = 8; k + 2 <= bs; k += 2) {
                uint32_t e = RD16(img, rr + o + k);
                if ((e >> 12) == 10) { uint64_t v; memcpy(&v, img + page + (e & 0xfff), 8); v += (uint64_t)delta; memcpy(img + page + (e & 0xfff), &v, 8); }
            }
            o += bs;
        }
    }

    /* Import → thunk shim. */
    uint32_t ir = DIR_RVA(1);
    int missing = 0, total = 0;
    for (uint32_t d = ir; ir && d + 20 <= sizeOfImage; d += 20) {
        uint32_t ilt = RD32(img, d), nameRva = RD32(img, d + 12), iat = RD32(img, d + 16);
        if (!nameRva && !iat) break;
        const char* dll = (const char*)img + nameRva;
        uint32_t look = ilt ? ilt : iat;
        for (uint32_t k = 0;; k++) {
            uint64_t e; memcpy(&e, img + look + k * 8, 8);
            if (!e) break;
            char nm[160];
            if (e >> 63) snprintf(nm, sizeof nm, "#%u", (unsigned)(e & 0xffff));
            else snprintf(nm, sizeof nm, "%s", (const char*)img + (uint32_t)e + 2);
            const nscm_shim* sh = nscm_find_shim(dll, nm);
            uint64_t t = nscm_thunk_for(dll, nm, sh ? sh->fn : NULL);
            memcpy(img + iat + k * 8, &t, 8);
            total++;
            if (!sh) missing++;
        }
    }
    nscm_log("image %s dimuat di %p: %d import, %d belum diimplementasikan", exe_path, base, total, missing);
    g_tls_dir = DIR_RVA(9);
    g_tls_size = DIR_SIZE(9);
    free(f);
    return 0;
}

int nscm_setup_tls(uint64_t tls_array, char* err, size_t errlen) {
    if (!g_tls_dir) return 0;
    uint64_t d = NSCM_VA(g_tls_dir);
    uint64_t start = nscm_rd64(d), end = nscm_rd64(d + 8), idx = nscm_rd64(d + 16);
    uint32_t zero = nscm_rd32(d + 32);
    uint64_t len = end > start ? end - start : 0;
    uint8_t* blk = calloc(1, len + zero + 16);
    if (!blk) { snprintf(err, errlen, "alokasi TLS gagal"); return -1; }
    if (len) memcpy(blk, NSCM_P(start), len);
    nscm_wr64(tls_array, (uint64_t)(uintptr_t)blk);
    if (idx) nscm_wr32(idx, 0);
    return 0;
}

uint32_t nscm_tls_callbacks(uint32_t* out, uint32_t max) {
    if (!g_tls_dir) return 0;
    uint64_t cb = nscm_rd64(NSCM_VA(g_tls_dir) + 24);
    uint32_t n = 0;
    while (cb && n < max) {
        uint64_t v = nscm_rd64(cb + n * 8);
        if (!v) break;
        out[n++] = (uint32_t)(v - (uint64_t)nscm_image_base);
    }
    return n;
}
