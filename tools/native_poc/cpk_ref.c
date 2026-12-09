/* Ground truth pipeline CPK: byte x86-64 asli NSUNSC.exe dijalankan native (hanya host x86-64 Linux). */
#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include <sys/mman.h>
#include "recomp_rt.h"
#include "cpk_pipeline.h"

typedef uint32_t (__attribute__((ms_abi)) *dec_fn)(void *, uint8_t *, uint32_t);
typedef void (__attribute__((ms_abi)) *gs_fn)(const uint8_t *, uint32_t, int32_t *);
typedef int64_t (__attribute__((ms_abi)) *dc_fn)(void *, const uint8_t *, uint64_t, uint8_t *, uint32_t);

static void n_write(uint64_t va, const uint8_t *b, size_t n) { memcpy((void *)(uintptr_t)va, b, n); }
static void n_read(uint64_t va, uint8_t *b, size_t n) { memcpy(b, (void *)(uintptr_t)va, n); }
static uint32_t n_decrypt(uint64_t buf, uint32_t size) { return ((dec_fn)0x14136a140ull)(NULL, (uint8_t *)(uintptr_t)buf, size); }
static int32_t n_getsize(uint64_t src, uint32_t size) { int32_t o = 0; ((gs_fn)0x1414ed3d4ull)((const uint8_t *)(uintptr_t)src, size, &o); return o; }
static int64_t n_decompress(uint64_t obj, uint64_t src, uint64_t n, uint64_t dst, uint32_t dn) {
    return ((dc_fn)0x1414ed338ull)((void *)(uintptr_t)obj, (const uint8_t *)(uintptr_t)src, n, (uint8_t *)(uintptr_t)dst, dn);
}

int main(int argc, char **argv) {
    char err[128];
    if (argc < 4 || rt_load_image(argv[1], err, sizeof err)) { fprintf(stderr, "pakai: %s NSUNSC.exe root entries.tsv\n", argv[0]); return 2; }
    size_t flen; const uint8_t *fb = rt_file_bytes(&flen);
    uint64_t base = rt_image_base();
    uint32_t pe = *(const uint32_t *)(fb + 0x3c);
    uint32_t sizeimg = *(const uint32_t *)(fb + pe + 24 + 56);
    uint16_t nsec = *(const uint16_t *)(fb + pe + 6), opt = *(const uint16_t *)(fb + pe + 20);
    uint8_t *img = mmap((void *)base, sizeimg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (img != (void *)base) { perror("mmap"); return 2; }
    const uint8_t *sh = fb + pe + 24 + opt;
    for (int i = 0; i < nsec; i++, sh += 40) {
        uint32_t vsz = *(const uint32_t *)(sh + 8), rva = *(const uint32_t *)(sh + 12);
        uint32_t rsz = *(const uint32_t *)(sh + 16), rp = *(const uint32_t *)(sh + 20), ch = *(const uint32_t *)(sh + 36);
        memcpy(img + rva, fb + rp, rsz < vsz ? rsz : vsz);
        if (ch & 0x20000000u) mprotect(img + rva, (vsz + 4095) & ~4095u, PROT_READ | PROT_EXEC);
    }
    /* Satu-satunya impor di closure: VCRUNTIME140!memcpy. Isi slot IAT dengan memcpy host (ABI Windows). */
    extern void *ms_memcpy_ptr;
    *(void **)(uintptr_t)0x141735ad0ull = ms_memcpy_ptr;
    uint8_t d[32]; char h[65]; sha256(fb, flen, d); cpk_hex(d, 32, h);
    int ok = strcmp(h, "cecf0405b5ac00b9b9c95e8ff594bde5f8543413b6308f74991c701218b20d1e") == 0;
    printf("image sha256=%s %s\n", h, ok ? "(cocok)" : "(BEDA)");
    if (!ok) return 2;
    uint8_t *src = malloc(MAX_ENTRY), *dst = malloc(MAX_ENTRY + 0x200), *obj = calloc(1, 0x200);
    cpk_api_t api = { (uintptr_t)src, (uintptr_t)dst, (uintptr_t)obj, n_write, n_read, n_decrypt, n_getsize, n_decompress };
    return run_cpk(&api, argv[2], argv[3]);
}

static void *__attribute__((ms_abi)) ms_memcpy(void *d, const void *s, size_t n) { return memcpy(d, s, n); }
void *ms_memcpy_ptr = (void *)ms_memcpy;
