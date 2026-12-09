/* Pipeline aset CPK memakai kode game hasil rekompilasi (portabel: x86-64 host atau ARM64 Android). */
#define _FILE_OFFSET_BITS 64
#include "recomp_rt.h"
#include "cpk_pipeline.h"

#define EXPECTED_SHA "cecf0405b5ac00b9b9c95e8ff594bde5f8543413b6308f74991c701218b20d1e"

void recomp_14136a140(cpu_t *c);
void recomp_1414ed3d4(cpu_t *c);
void recomp_1414ed338(cpu_t *c);

static cpu_t C;

void imp_VCRUNTIME140_memcpy(cpu_t *c) {
    uint64_t d = c->r[1], s = c->r[2], n = c->r[8];
    for (uint64_t i = 0; i < n; i++) wr8(c, d + i, rd8(c, s + i));
    c->r[0] = d;
}

static void g_write(uint64_t va, const uint8_t *b, size_t n) { for (size_t i = 0; i < n; i++) wr8(&C, va + i, b[i]); }
static void g_read(uint64_t va, uint8_t *b, size_t n) { for (size_t i = 0; i < n; i++) b[i] = rd8(&C, va + i); }

static void call(void (*fn)(cpu_t *)) {
    uint64_t sp = C.r[4];
    fn(&C);
    if (C.r[4] != sp) trap("rsp tidak seimbang");
}
static uint32_t g_decrypt(uint64_t buf, uint32_t size) {
    C.r[1] = 0; C.r[2] = buf; C.r[8] = size; call(recomp_14136a140); return (uint32_t)C.r[0];
}
static int32_t g_getsize(uint64_t src, uint32_t size) {
    uint64_t out = C.r[4] - 0x800;
    C.r[1] = src; C.r[2] = size; C.r[8] = out; call(recomp_1414ed3d4); return (int32_t)rd32(&C, out);
}
static int64_t g_decompress(uint64_t obj, uint64_t src, uint64_t n, uint64_t dst, uint32_t dn) {
    C.r[1] = obj; C.r[2] = src; C.r[8] = n; C.r[9] = dst;
    wr64(&C, C.r[4] + 0x20, dn);
    call(recomp_1414ed338);
    return (int64_t)C.r[0];
}

int main(int argc, char **argv) {
    char err[128];
    if (argc < 4) { fprintf(stderr, "pakai: %s NSUNSC.exe root_game entries.tsv\n", argv[0]); return 2; }
    if (rt_load_image(argv[1], err, sizeof err)) { fprintf(stderr, "%s\n", err); return 2; }
    size_t flen; const uint8_t *fb = rt_file_bytes(&flen);
    uint8_t d[32]; char h[65]; sha256(fb, flen, d); cpk_hex(d, 32, h);
    printf("image sha256=%s %s\n", h, strcmp(h, EXPECTED_SHA) == 0 ? "(cocok)" : "(BEDA)");
    if (strcmp(h, EXPECTED_SHA) != 0) return 2;
    rt_cpu_init(&C);
    cpk_api_t api = { GUEST_SCRATCH_BASE, GUEST_SCRATCH_BASE + 0x1000000, GUEST_SCRATCH_BASE + 0x2800000,
                      g_write, g_read, g_decrypt, g_getsize, g_decompress };
    return run_cpk(&api, argv[2], argv[3]);
}
