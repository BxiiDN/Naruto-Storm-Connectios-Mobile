/*
 * Uji reservasi rentang alamat game di proses Android ARM64 (tanpa menimpa mapping yang ada).
 * MAP_FIXED_NOREPLACE: gagal (EEXIST) bila rentang terpakai; kernel < 4.17 mengabaikan flag ini,
 * jadi alamat hasil selalu dibandingkan dengan alamat yang diminta.
 * Dipakai sebagai executable (proses native terpisah) dan sebagai library JNI (proses ART).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

typedef struct { const char *name; uint64_t va, len; } range_t;
static const range_t R[] = {
    { "image NSUNSC.exe (ImageBase..SizeOfImage)", 0x140000000ull, 0x9e86000ull },
    { "arena heap guest (VirtualAlloc) 8 GiB",     0x200000000ull, 0x200000000ull },
    { "stack/TEB guest 64 MiB",                     0x400000000ull, 0x4000000ull },
};

static int overlaps(uint64_t a, uint64_t b, char *out, size_t n) {
    FILE *f = fopen("/proc/self/maps", "r");
    char line[512]; int k = 0; size_t used = 0;
    if (!f) return -1;
    while (fgets(line, sizeof line, f)) {
        unsigned long long s, e;
        if (sscanf(line, "%llx-%llx", &s, &e) != 2) continue;
        if (s < b && a < e) { k++; if (used + strlen(line) < n) { memcpy(out + used, line, strlen(line)); used += strlen(line); } }
    }
    out[used] = 0;
    fclose(f);
    return k;
}

static void highest(char *o, size_t n) {
    FILE *f = fopen("/proc/self/maps", "r"); char line[512]; unsigned long long top = 0, s, e;
    while (f && fgets(line, sizeof line, f)) if (sscanf(line, "%llx-%llx", &s, &e) == 2 && e > top) top = e;
    if (f) fclose(f);
    snprintf(o, n, "mapping tertinggi berakhir di 0x%llx (ruang VA ~%d bit)\n", top, 64 - __builtin_clzll(top));
}

int nscm_reserve_run(char *out, size_t n) {
    size_t u = 0; char buf[4096]; int fails = 0;
    highest(buf, sizeof buf); u += snprintf(out + u, n - u, "%s", buf);
    for (size_t i = 0; i < sizeof R / sizeof *R; i++) {
        const range_t *r = &R[i];
        int ov = overlaps(r->va, r->va + r->len, buf, sizeof buf);
        u += snprintf(out + u, n - u, "[%s] 0x%llx-0x%llx: mapping yang tumpang tindih sebelum reservasi = %d\n%s",
                      r->name, (unsigned long long)r->va, (unsigned long long)(r->va + r->len), ov, buf);
        void *p = mmap((void *)(uintptr_t)r->va, r->len, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
        if (p == MAP_FAILED) { u += snprintf(out + u, n - u, "  reservasi GAGAL: %s\n", strerror(errno)); fails++; continue; }
        if ((uint64_t)(uintptr_t)p != r->va) {
            u += snprintf(out + u, n - u, "  kernel memberi alamat lain %p (flag NOREPLACE tidak didukung) -> dilepas\n", p);
            munmap(p, r->len); fails++; continue;
        }
        /* commit dua halaman (awal & akhir), tulis/baca, lalu kembalikan */
        int ok = 1;
        uint8_t *a = p, *z = (uint8_t *)p + r->len - 4096;
        if (mprotect(a, 4096, PROT_READ | PROT_WRITE) || mprotect(z, 4096, PROT_READ | PROT_WRITE)) ok = 0;
        else { a[0] = 0x5a; z[4095] = 0xa5; ok = a[0] == 0x5a && z[4095] == 0xa5; }
        u += snprintf(out + u, n - u, "  reservasi OK di alamat asli; commit+tulis halaman awal/akhir: %s\n", ok ? "OK" : "GAGAL");
        if (!ok) fails++;
        munmap(p, r->len);
    }
    u += snprintf(out + u, n - u, "RESULT %s (%d gagal)\n", fails ? "FAIL" : "OK", fails);
    return fails;
}

#ifdef NSCM_JNI
#include <jni.h>
JNIEXPORT jstring JNICALL Java_NscmReserve_run(JNIEnv *env, jclass cls) {
    (void)cls; static char out[65536];
    nscm_reserve_run(out, sizeof out);
    return (*env)->NewStringUTF(env, out);
}
#else
int main(void) {
    static char out[65536];
    int f = nscm_reserve_run(out, sizeof out);
    fputs(out, stdout);
    return f ? 1 : 0;
}
#endif
