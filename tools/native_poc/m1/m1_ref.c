/* Ground truth M1: byte x86-64 asli m1_test.exe dijalankan native (host x86-64 Linux). */
#define _GNU_SOURCE
#include <sys/mman.h>
#include <asm/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <stdlib.h>
#include "m1_vectors.h"

static u64 __attribute__((ms_abi)) ext_mix_ms(u64 a, u64 b) { return ext_mix_impl(a, b); }
static void n_w64(u64 va, u64 v) { *(u64 *)(uintptr_t)va = v; }
static u64 call_native(u64 va, u64 a, u64 b) { return ((u64 (__attribute__((ms_abi)) *)(u64, u64))(uintptr_t)va)(a, b); }

int main(int argc, char **argv) {
    char err[128];
    if (argc < 2 || rt_load_image(argv[1], err, sizeof err)) { fprintf(stderr, "pakai: %s m1_test.exe [--bad]\n", argv[0]); return 2; }
    size_t flen; const uint8_t *fb = rt_file_bytes(&flen);
    uint32_t pe = m1_le32(fb + 0x3c); const uint8_t *oh = fb + pe + 24;
    u64 base = rt_image_base(); uint32_t sizeimg = m1_le32(oh + 56);
    uint16_t nsec = fb[pe + 6] | fb[pe + 7] << 8, opt = fb[pe + 20] | fb[pe + 21] << 8;
    uint8_t *img = mmap((void *)base, sizeimg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (img != (void *)base) { perror("mmap"); return 2; }
    const uint8_t *sh = oh + opt;
    for (int i = 0; i < nsec; i++, sh += 40) {
        uint32_t vsz = m1_le32(sh + 8), rva = m1_le32(sh + 12), rsz = m1_le32(sh + 16), rp = m1_le32(sh + 20);
        memcpy(img + rva, fb + rp, rsz < vsz ? rsz : vsz);
    }
    *(void **)(uintptr_t)m1_iat_slot("ext_mix") = (void *)ext_mix_ms;
    sh = oh + opt;
    for (int i = 0; i < nsec; i++, sh += 40)
        if (m1_le32(sh + 36) & 0x20000000u) mprotect(img + m1_le32(sh + 12), (m1_le32(sh + 8) + 4095) & ~4095u, PROT_READ | PROT_EXEC);
    if (mmap((void *)M1_TEB, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != (void *)M1_TEB) { perror("teb"); return 2; }
    m1_teb_init(n_w64);
    if (syscall(SYS_arch_prctl, ARCH_SET_GS, M1_TEB) != 0) { perror("arch_prctl"); return 2; }
    if (argc > 5 && strcmp(argv[2], "--one") == 0) {
        printf("%016llx\n", (unsigned long long)call_native(m1_export(argv[3]), strtoull(argv[4], 0, 0), strtoull(argv[5], 0, 0))); return 0; }
    if (argc > 2 && strcmp(argv[2], "--misaligned") == 0) { printf("%llu\n", (unsigned long long)call_native(m1_export("m2_misaligned"), 1, 2)); return 0; }
    if (argc > 2 && strcmp(argv[2], "--bad") == 0) { printf("%llu\n", (unsigned long long)call_native(m1_export("t_bad_target"), 1, 2)); return 0; }
    return m1_run(call_native);
}
