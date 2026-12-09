/* M1 dengan kode hasil rekompilasi (portabel: host atau ARM64 Android). */
#include <stdlib.h>
#include "m1_vectors.h"

void recomp_init(cpu_t *c);
void recomp_dispatch(cpu_t *c, uint64_t t, uint64_t from);
static cpu_t C;

void imp_ext_ext_mix(cpu_t *c) { c->r[0] = ext_mix_impl(c->r[1], c->r[2]); }

static void g_w64(u64 va, u64 v) { wr64(&C, va, v); }
static u64 call_rec(u64 va, u64 a, u64 b) {
    u64 sp = C.r[4];
    C.r[1] = a; C.r[2] = b;
    C.r[4] -= 8; wr64(&C, C.r[4], RECOMP_RET_SENTINEL);
    recomp_dispatch(&C, va, 0);
    if (C.last_ret != RECOMP_RET_SENTINEL) trap("alamat kembali salah");
    if (C.r[4] != sp) trap("rsp tidak seimbang");
    return C.r[0];
}

int main(int argc, char **argv) {
    char err[128];
    if (argc < 2 || rt_load_image(argv[1], err, sizeof err)) { fprintf(stderr, "pakai: %s m1_test.exe [--bad]\n", argv[0]); return 2; }
    rt_cpu_init(&C);
    recomp_init(&C);
    if (rt_map(M1_TEB, 0x10000, 1)) { fprintf(stderr, "rt_map TEB gagal\n"); return 2; }
    m1_teb_init(g_w64);
    C.gs_base = M1_TEB;
    if (argc > 5 && strcmp(argv[2], "--one") == 0) {
        printf("%016llx\n", (unsigned long long)call_rec(m1_export(argv[3]), strtoull(argv[4], 0, 0), strtoull(argv[5], 0, 0))); return 0; }
    if (argc > 2 && strcmp(argv[2], "--misaligned") == 0) { printf("%llu\n", (unsigned long long)call_rec(m1_export("m2_misaligned"), 1, 2)); return 0; }
    if (argc > 2 && strcmp(argv[2], "--bad") == 0) { printf("%llu\n", (unsigned long long)call_rec(m1_export("t_bad_target"), 1, 2)); return 0; }
    int rc = m1_run(call_rec);
    fprintf(stderr, "mekanisme dieksekusi: dispatch->fungsi %llu, dispatch->impor %llu, jump table %llu\n",
            rt_stat.ind_func, rt_stat.ind_import, rt_stat.jt);
    return rc;
}
