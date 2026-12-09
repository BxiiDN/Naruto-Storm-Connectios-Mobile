/*
 * Ground truth di laptop x86-64 Linux: memetakan NSUNSC.exe di ImageBase aslinya dan
 * memanggil byte x86-64 asli game secara langsung (ABI Windows x64). Hanya alat verifikasi
 * di host; bukan bagian target Android.
 */
#define _GNU_SOURCE
#include <stdlib.h>
#include <sys/mman.h>
#include "recomp_rt.h"
#include "vectors.h"

typedef uint64_t (__attribute__((ms_abi)) *hash_fn)(uint64_t, uint64_t, uint64_t);
typedef void (__attribute__((ms_abi)) *srand_fn)(uint32_t);
typedef uint32_t (__attribute__((ms_abi)) *rand_fn)(void);
typedef uint32_t (__attribute__((ms_abi)) *randi_fn)(uint32_t);

static hash_fn H; static srand_fn S; static rand_fn R; static randi_fn RI;
static uint64_t n_hash(uint64_t va, uint64_t len, uint64_t seed) { return H(va, len, seed); }
static void n_srand(uint32_t s) { S(s); }
static uint32_t n_rand(void) { return R(); }
static uint32_t n_randi(uint32_t n) { return RI(n); }

static uint8_t *g_scratch;
static uint64_t n_put(const void *buf, size_t len) { memcpy(g_scratch, buf, len); return (uint64_t)(uintptr_t)g_scratch; }
static uint32_t n_peek32(uint64_t va) { return *(volatile const uint32_t *)(uintptr_t)va; }

int main(int argc, char **argv) {
    char err[128];
    if (argc < 2 || rt_load_image(argv[1], err, sizeof err)) { fprintf(stderr, "load gagal\n"); return 2; }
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
    uint8_t d[32]; char h[65]; sha256(fb, flen, d); hex32(d, h);
    int ok = strcmp(h, "cecf0405b5ac00b9b9c95e8ff594bde5f8543413b6308f74991c701218b20d1e") == 0;
    printf("image sha256=%s %s\n", h, ok ? "(cocok)" : "(BEDA)");
    if (!ok) return 2;
    H = (hash_fn)0x140eba300ull; S = (srand_fn)0x14132d580ull; R = (rand_fn)0x14132d1f0ull; RI = (randi_fn)0x1410ac040ull;
    uint64_t va; uint32_t vs, rs;
    rt_section(".rdata", &va, &vs, &rs);
    g_scratch = malloc(GUEST_SCRATCH_SIZE);
    if (argc > 2 && strcmp(argv[2], "--fault-div0") == 0) {
        uint32_t v = n_randi(0xFFFFFFFFu);
        printf("TIDAK ADA FAULT: %u\n", v);
        return 0;
    }
    api_t api = { n_hash, n_srand, n_rand, n_randi, n_put, n_peek32 };
    return run_vectors(&api, (const uint8_t *)va, va, vs < rs ? vs : rs);
}
