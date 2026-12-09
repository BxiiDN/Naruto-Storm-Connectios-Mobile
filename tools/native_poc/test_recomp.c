/* Harness untuk kode hasil rekompilasi (portabel: x86-64 host atau ARM64 Android). */
#include <stdlib.h>
#include "recomp_rt.h"
#include "vectors.h"

#define EXPECTED_SHA "cecf0405b5ac00b9b9c95e8ff594bde5f8543413b6308f74991c701218b20d1e"

void recomp_140eba300(cpu_t *c);
void recomp_14132d580(cpu_t *c);
void recomp_14132d1f0(cpu_t *c);
void recomp_1410ac040(cpu_t *c);

static cpu_t C;

static uint64_t w_hash(uint64_t va, uint64_t len, uint64_t seed) {
    C.r[1] = va; C.r[2] = len; C.r[8] = seed;
    uint64_t sp = C.r[4]; recomp_140eba300(&C); if (C.r[4] != sp) trap("rsp");
    return C.r[0];
}
static void w_srand(uint32_t s) { C.r[1] = (C.r[1] & ~0xFFFFFFFFull) | s; uint64_t sp = C.r[4]; recomp_14132d580(&C); if (C.r[4] != sp) trap("rsp"); }
static uint32_t w_rand(void) { uint64_t sp = C.r[4]; recomp_14132d1f0(&C); if (C.r[4] != sp) trap("rsp"); return (uint32_t)C.r[0]; }
static uint32_t w_randi(uint32_t n) { C.r[1] = n; uint64_t sp = C.r[4]; recomp_1410ac040(&C); if (C.r[4] != sp) trap("rsp"); return (uint32_t)C.r[0]; }

static uint64_t w_put(const void *buf, size_t len) {
    if (len > GUEST_SCRATCH_SIZE) trap("buffer uji terlalu besar");
    const uint8_t *b = buf;
    for (size_t i = 0; i < len; i++) wr8(&C, GUEST_SCRATCH_BASE + i, b[i]);
    return GUEST_SCRATCH_BASE;
}
static uint32_t w_peek32(uint64_t va) { return rd32(&C, va); }

int main(int argc, char **argv) {
    char err[128];
    if (argc < 2) { fprintf(stderr, "pakai: %s NSUNSC.exe\n", argv[0]); return 2; }
    if (rt_load_image(argv[1], err, sizeof err)) { fprintf(stderr, "%s\n", err); return 2; }
    size_t flen; const uint8_t *fb = rt_file_bytes(&flen);
    uint8_t d[32]; char h[65]; sha256(fb, flen, d); hex32(d, h);
    printf("image sha256=%s %s\n", h, strcmp(h, EXPECTED_SHA) == 0 ? "(cocok)" : "(BEDA)");
    if (strcmp(h, EXPECTED_SHA) != 0) return 2;
    rt_cpu_init(&C);
    uint64_t va; uint32_t vs, rs;
    if (rt_section(".rdata", &va, &vs, &rs)) return 2;
    uint8_t *rd = malloc(rs);
    for (uint32_t i = 0; i < rs; i++) rd[i] = rd8(&C, va + i);
    if (argc > 2 && strcmp(argv[2], "--fault-div0") == 0) {
        /* ccRandICore(0xFFFFFFFF): n + 1 == 0 -> instruksi div asli memicu #DE. */
        uint32_t v = w_randi(0xFFFFFFFFu);
        printf("TIDAK ADA FAULT: %u\n", v);
        return 0;
    }
    api_t api = { w_hash, w_srand, w_rand, w_randi, w_put, w_peek32 };
    return run_vectors(&api, rd, va, vs < rs ? vs : rs);
}
