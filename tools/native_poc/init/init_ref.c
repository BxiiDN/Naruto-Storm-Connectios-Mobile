/* Titik pemeriksaan inisialisasi dengan byte x86-64 asli NSUNSC.exe (host x86-64 Linux). Argumen = init_rec,
   ditambah file daftar lokasi cpuid/xgetbv/rdtsc (argv terakhir, dari llvm-objdump). */
#define _GNU_SOURCE
#include <stdlib.h>
#include <sys/mman.h>
#include <asm/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>
#include "init_common.h"
int w32_ref_bind(uint64_t base, const uint8_t *(*rva2p)(uint32_t), uint32_t imp_rva);
int w32_ref_init(const w32_config_t *cfg, uint64_t guest_sp);
int w32_ref_patch_cpu(const uint64_t *va, int n);

static const uint8_t *FB; static uint32_t PEOFF;
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static const uint8_t *rva2p(uint32_t rva) {
    const uint8_t *oh = FB + PEOFF + 24; uint16_t ns = FB[PEOFF + 6] | FB[PEOFF + 7] << 8, opt = FB[PEOFF + 20] | FB[PEOFF + 21] << 8;
    const uint8_t *sh = oh + opt;
    for (int i = 0; i < ns; i++, sh += 40) { uint32_t va = le32(sh + 12), sz = le32(sh + 16), rp = le32(sh + 20); if (rva >= va && rva < va + sz) return FB + rp + (rva - va); }
    return NULL;
}
static void s_rd(uint64_t va, void *p, size_t n) { memcpy(p, (void *)(uintptr_t)va, n); }
static void s_wr(uint64_t va, const void *p, size_t n) { memcpy((void *)(uintptr_t)va, p, n); }
static int s_page(uint64_t va, uint8_t out[4096]) { memcpy(out, (void *)(uintptr_t)va, 4096); return 1; }
static const side_t S = { s_rd, s_wr, s_page };

static void finish(const char *why, const uint64_t *regs) {
    fprintf(stderr, "TITIK PEMERIKSAAN: %s\n", why);
    fprintf(stdout, "STOP %s\n", why);
    report(&S, regs, stdout);
    fflush(stdout);
    _exit(0);
}
void w32_ref_stop(const char *why) { finish(why, NULL); }

/* Titik henti: prolog fungsi diganti "movabs rax, stop_stub ; jmp rax"; stub menyimpan register. */
uint64_t g_stop_regs[16], g_stop_va;
void stop_c(void) {
    char b[64]; snprintf(b, sizeof b, "masuk 0x%llx", (unsigned long long)g_stop_va);
    g_stop_regs[4] += 0;    /* rsp di stub = rsp saat masuk fungsi (alamat kembali di atas) */
    finish(b, g_stop_regs);
}
void stop_stub(void);
__asm__(".text\n.globl stop_stub\nstop_stub:\n"
        "  push r10\n  lea r10, [rip+g_stop_regs]\n"
        "  mov [r10+8], rcx\n  mov [r10+16], rdx\n  mov [r10+24], rbx\n  mov [r10+40], rbp\n  mov [r10+48], rsi\n  mov [r10+56], rdi\n"
        "  mov [r10+64], r8\n  mov [r10+72], r9\n  mov [r10+96], r12\n  mov [r10+104], r13\n  mov [r10+112], r14\n  mov [r10+120], r15\n"
        "  lea rax, [rsp+8]\n  mov [r10+32], rax\n  and rsp, -16\n  call stop_c\n  ud2\n");

int main(int argc, char **argv) {
    char err[128];
    if (argc < 4 || rt_load_image(argv[1], err, sizeof err)) { fprintf(stderr, "pakai: %s NSUNSC.exe start|fn 0xVA cpu_sites.txt\n", argv[0]); return 2; }
    size_t fl; FB = rt_file_bytes(&fl); PEOFF = le32(FB + 0x3c);
    uint8_t d[32]; char h[65]; sha256(FB, fl, d); hex32(d, h);
    if (strcmp(h, NSUNSC_SHA)) { fprintf(stderr, "SHA-256 bukan build yang dianalisis\n"); return 2; }
    int start = strcmp(argv[2], "start") == 0;
    const char *sites = argv[argc - 1];
    const uint8_t *oh = FB + PEOFF + 24;
    uint64_t base = rt_image_base(); uint32_t sizeimg = le32(oh + 56);
    uint16_t ns = FB[PEOFF + 6] | FB[PEOFF + 7] << 8, opt = FB[PEOFF + 20] | FB[PEOFF + 21] << 8;
    uint8_t *img = mmap((void *)base, sizeimg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE | MAP_NORESERVE, -1, 0);
    if (img != (void *)base) { perror("mmap image"); return 2; }
    const uint8_t *sh = oh + opt;
    for (int i = 0; i < ns; i++, sh += 40) { uint32_t vsz = le32(sh + 8), rva = le32(sh + 12), rsz = le32(sh + 16), rp = le32(sh + 20); memcpy(img + rva, FB + rp, rsz < vsz ? rsz : vsz); }
    if (mmap((void *)G_TEB, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != (void *)G_TEB ||
        mmap((void *)G_STACK_LO, G_STACK_HI - G_STACK_LO, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != (void *)G_STACK_LO) { perror("mmap teb/stack"); return 2; }
    const char *lim = getenv("NSCM_XC_LIMIT");
    w32_config_t cfg = { 8, 0x1000, 0xF00, lim ? strtoll(lim, 0, 0) : -1 };
    if (w32_ref_init(&cfg, G_SP_TOP)) { perror("arena"); return 2; }
    int nimp = w32_ref_bind(base, rva2p, le32(oh + 112 + 8));
    fprintf(stderr, "slot IAT: %d\n", nimp);
    FILE *f = fopen(sites, "r"); uint64_t sv[256]; int nsv = 0;
    if (!f) { perror(sites); return 2; }
    while (nsv < 256 && fscanf(f, "%llx%*[^\n]", (unsigned long long *)&sv[nsv]) == 1) nsv++;
    fclose(f);
    if (w32_ref_patch_cpu(sv, nsv)) { fprintf(stderr, "daftar cpuid tidak cocok dengan byte image\n"); return 2; }
    if (start) {   /* titik henti di WinMain */
        uint8_t *p = img + (WINMAIN_VA - base); uint64_t a = (uint64_t)(uintptr_t)stop_stub;
        p[0] = 0x48; p[1] = 0xB8; memcpy(p + 2, &a, 8); p[10] = 0xFF; p[11] = 0xE0; g_stop_va = WINMAIN_VA;
    }
    sh = oh + opt;
    for (int i = 0; i < ns; i++, sh += 40) if (le32(sh + 36) & 0x20000000u) mprotect(img + le32(sh + 12), (le32(sh + 8) + 4095) & ~4095u, PROT_READ | PROT_EXEC);
    teb_setup(&S);
    if (syscall(SYS_arch_prctl, ARCH_SET_GS, G_TEB)) { perror("arch_prctl"); return 2; }
    if (start) {
        uint64_t cb[16]; int n = tls_callbacks(&S, cb, 16);
        w32_loader_tls_attach(base, cb, n);
        uint64_t r = w32_guest_call(ENTRY_VA, 0, 0, 0, 0);
        char b[64]; snprintf(b, sizeof b, "entry kembali (eax=%u)", (unsigned)r);
        finish(b, NULL);
    }
    w32_guest_call(strtoull(argv[3], 0, 16), 0, 0, 0, 0);
    finish("fungsi kembali", NULL);
}
