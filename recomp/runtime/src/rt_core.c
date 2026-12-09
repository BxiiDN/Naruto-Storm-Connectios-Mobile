/* Inti runtime: dispatch alamat guest, thunk import, trap, instruksi khusus, thread utama. */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "rt_internal.h"

uintptr_t nscm_image_base;
nscm_runtime nscm_rt;

/* ------------------------------------------------------------ logging */

void nscm_log(const char* fmt, ...) {
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (nscm_rt.cfg && nscm_rt.cfg->log) nscm_rt.cfg->log(line, nscm_rt.cfg->log_user);
    else fprintf(stderr, "[nscm] %s\n", line);
}

void nscm_fatal(const char* fmt, ...) {
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    nscm_log("FATAL: %s", msg);
    if (nscm_rt.result) {
        snprintf(nscm_rt.result->error, sizeof nscm_rt.result->error, "%s", msg);
        nscm_rt.result->exited = 0;
    }
    longjmp(nscm_rt.exit_jmp, 2);
}

void nscm_exit(int code) {
    if (nscm_rt.result) { nscm_rt.result->exited = 1; nscm_rt.result->exit_code = code; }
    longjmp(nscm_rt.exit_jmp, 1);
}

void nscm_console(int stream, const char* data, size_t len) {
    if (nscm_rt.cfg && nscm_rt.cfg->console) { nscm_rt.cfg->console(stream, data, len, nscm_rt.cfg->console_user); return; }
    fwrite(data, 1, len, stream == 2 ? stderr : stdout);
    fflush(stream == 2 ? stderr : stdout);
}

/* ------------------------------------------------------------- thunks */

#define NSCM_MAX_THUNKS 8192
static nscm_thunk thunks[NSCM_MAX_THUNKS];
static uint32_t thunk_count = 1;   /* 0 = NSCM_THUNK_EXIT_THREAD */
static uint64_t thunk_base;        /* wilayah alamat yang hanya dipakai sebagai identitas (tanpa izin akses) */

static void ensure_thunk_region(void) {
    if (thunk_base) return;
    void* p = mmap(NULL, NSCM_MAX_THUNKS * 16, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) nscm_fatal("mmap wilayah thunk gagal");
    thunk_base = (uint64_t)(uintptr_t)p;
}

uint64_t nscm_thunk_for(const char* dll, const char* name, nscm_fn fn) {
    ensure_thunk_region();
    for (uint32_t i = 1; i < thunk_count; i++)
        if (thunks[i].fn == fn && strcmp(thunks[i].name, name) == 0 && strcasecmp(thunks[i].dll, dll) == 0) return thunk_base + i * 16;
    if (thunk_count >= NSCM_MAX_THUNKS) nscm_fatal("terlalu banyak import");
    thunks[thunk_count] = (nscm_thunk){fn, strdup(dll), strdup(name)};
    return thunk_base + (thunk_count++) * 16;
}

size_t nscm_runtime_import_report(nscm_import_status* out, size_t max) {
    size_t n = 0;
    for (uint32_t i = 1; i < thunk_count && n < max; i++, n++) out[n] = (nscm_import_status){thunks[i].dll, thunks[i].name, thunks[i].fn != NULL};
    return n;
}

/* ----------------------------------------------------------- dispatch */

static nscm_fn find_fn(uint32_t rva) {
    uint32_t lo = 0, hi = nscm_gen_function_count;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        uint32_t v = nscm_gen_functions[mid].rva;
        if (v == rva) return nscm_gen_functions[mid].fn;
        if (v < rva) lo = mid + 1; else hi = mid;
    }
    return NULL;
}

void nscm_dispatch(nscm_ctx* c, uint64_t target) {
    if (thunk_base && target >= thunk_base && target < thunk_base + NSCM_MAX_THUNKS * 16) {
        uint32_t idx = (uint32_t)((target - thunk_base) / 16);
        if (idx == NSCM_THUNK_EXIT_THREAD) nscm_exit((int)(uint32_t)c->r[NSCM_RAX]);
        if (idx >= thunk_count) nscm_fatal("thunk tidak valid %#llx", (unsigned long long)target);
        nscm_thunk* t = &thunks[idx];
        if (!t->fn) nscm_fatal("fungsi Win32 belum diimplementasikan: %s!%s", t->dll, t->name);
        t->fn(c);
        c->r[NSCM_RSP] += 8;   /* shim berperilaku seperti `ret` */
        return;
    }
    uint64_t rva = target - (uint64_t)nscm_image_base;
    if (target >= (uint64_t)nscm_image_base && rva < nscm_gen_image.size_of_image) {
        nscm_fn fn = find_fn((uint32_t)rva);
        if (fn) { fn(c); return; }
        nscm_fatal("lompatan ke RVA %#llx yang tidak dikenal sebagai fungsi (tambahkan --entry %#llx saat rekompilasi)",
                   (unsigned long long)rva, (unsigned long long)rva);
    }
    nscm_fatal("lompatan ke alamat di luar image: %#llx", (unsigned long long)target);
}

void nscm_unimpl(nscm_ctx* c, uint64_t rva, const char* what) {
    nscm_fatal("instruksi belum didukung di RVA %#llx: %s", (unsigned long long)rva, what);
}
void nscm_trap(nscm_ctx* c, uint64_t rva, const char* what) {
    nscm_fatal("trap di RVA %#llx: %s", (unsigned long long)rva, what);
}

/* ------------------------------------------------ instruksi khusus */

static void put4(char* d, const char* s) { memcpy(d, s, 4); }

void nscm_cpuid(nscm_ctx* c) {
    uint32_t leaf = (uint32_t)c->r[NSCM_RAX], sub = (uint32_t)c->r[NSCM_RCX];
    uint32_t a = 0, b = 0, cc = 0, d = 0;
    (void)sub;
    switch (leaf) {
    case 0: {
        char v[12]; memcpy(v, "GenuineIntel", 12);
        a = 7; memcpy(&b, v, 4); memcpy(&d, v + 4, 4); memcpy(&cc, v + 8, 4);
        break;
    }
    case 1:
        a = 0x000906EA;
        b = 0x00010800;
        /* SSE3, SSSE3, CX16, SSE4.1, POPCNT — tanpa SSE4.2/AVX/OSXSAVE (belum didukung runtime). */
        cc = (1u << 0) | (1u << 9) | (1u << 13) | (1u << 19) | (1u << 23);
        d = (1u << 0) | (1u << 4) | (1u << 8) | (1u << 15) | (1u << 19) | (1u << 23) | (1u << 24) | (1u << 25) | (1u << 26);
        break;
    case 0x80000000: a = 0x80000004; break;
    case 0x80000001: cc = 1u << 0; d = (1u << 11) | (1u << 20) | (1u << 29); break;
    case 0x80000002: case 0x80000003: case 0x80000004: {
        static const char brand[48] = "NarutoStorm CM static runtime (ARM64 native)";
        const char* p = brand + (leaf - 0x80000002) * 16;
        char tmp[4];
        put4(tmp, p); memcpy(&a, tmp, 4); put4(tmp, p + 4); memcpy(&b, tmp, 4);
        put4(tmp, p + 8); memcpy(&cc, tmp, 4); put4(tmp, p + 12); memcpy(&d, tmp, 4);
        break;
    }
    default: break;
    }
    c->r[NSCM_RAX] = a; c->r[NSCM_RBX] = b; c->r[NSCM_RCX] = cc; c->r[NSCM_RDX] = d;
}

void nscm_rdtsc(nscm_ctx* c) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t v = (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
    c->r[NSCM_RAX] = (uint32_t)v; c->r[NSCM_RDX] = (uint32_t)(v >> 32);
}

void nscm_xgetbv(nscm_ctx* c) { c->r[NSCM_RAX] = 3; c->r[NSCM_RDX] = 0; }

/* -------------------------------------------------- string ops (rep) */

static uint64_t rdn(uint64_t a, int n) { return n == 1 ? nscm_rd8(a) : n == 2 ? nscm_rd16(a) : n == 4 ? nscm_rd32(a) : nscm_rd64(a); }
static void wrn(uint64_t a, int n, uint64_t v) { if (n == 1) nscm_wr8(a, v); else if (n == 2) nscm_wr16(a, v); else if (n == 4) nscm_wr32(a, v); else nscm_wr64(a, v); }

void nscm_rep_movs(nscm_ctx* c, int n, int rep) {
    int64_t step = c->df ? -n : n;
    if (!rep) { wrn(c->r[NSCM_RDI], n, rdn(c->r[NSCM_RSI], n)); c->r[NSCM_RSI] += step; c->r[NSCM_RDI] += step; return; }
    uint64_t cnt = c->r[NSCM_RCX];
    if (!c->df && cnt) {
        uint64_t s = c->r[NSCM_RSI], d = c->r[NSCM_RDI], bytes = cnt * (uint64_t)n;
        if (d >= s + bytes || d + bytes <= s || d < s) memmove(NSCM_P(d), NSCM_P(s), bytes);
        else for (uint64_t i = 0; i < cnt; i++) wrn(d + i * n, n, rdn(s + i * n, n));  /* semantik tumpang-tindih byte demi byte */
        c->r[NSCM_RSI] += bytes; c->r[NSCM_RDI] += bytes; c->r[NSCM_RCX] = 0;
        return;
    }
    while (c->r[NSCM_RCX]) { wrn(c->r[NSCM_RDI], n, rdn(c->r[NSCM_RSI], n)); c->r[NSCM_RSI] += step; c->r[NSCM_RDI] += step; c->r[NSCM_RCX]--; }
}

void nscm_rep_stos(nscm_ctx* c, int n, int rep) {
    int64_t step = c->df ? -n : n;
    uint64_t v = c->r[NSCM_RAX];
    if (!rep) { wrn(c->r[NSCM_RDI], n, v); c->r[NSCM_RDI] += step; return; }
    if (!c->df && n == 1) { memset(NSCM_P(c->r[NSCM_RDI]), (int)(v & 0xff), c->r[NSCM_RCX]); c->r[NSCM_RDI] += c->r[NSCM_RCX]; c->r[NSCM_RCX] = 0; return; }
    while (c->r[NSCM_RCX]) { wrn(c->r[NSCM_RDI], n, v); c->r[NSCM_RDI] += step; c->r[NSCM_RCX]--; }
}

void nscm_rep_lods(nscm_ctx* c, int n, int rep) {
    int64_t step = c->df ? -n : n;
    do {
        if (rep && !c->r[NSCM_RCX]) break;
        uint64_t v = rdn(c->r[NSCM_RSI], n);
        if (n == 4) c->r[NSCM_RAX] = v;
        else if (n == 8) c->r[NSCM_RAX] = v;
        else c->r[NSCM_RAX] = (c->r[NSCM_RAX] & ~NSCM_MASK(n * 8)) | v;
        c->r[NSCM_RSI] += step;
        if (rep) c->r[NSCM_RCX]--;
    } while (rep);
}

void nscm_rep_cmps(nscm_ctx* c, int n, int rep) {
    int64_t step = c->df ? -n : n;
    int bits = n * 8;
    do {
        if (rep && !c->r[NSCM_RCX]) break;
        uint64_t a = rdn(c->r[NSCM_RSI], n), b = rdn(c->r[NSCM_RDI], n);
        nscm_fl_sub(c, a, b, (a - b) & NSCM_MASK(bits), bits, 0);
        c->r[NSCM_RSI] += step; c->r[NSCM_RDI] += step;
        if (rep) {
            c->r[NSCM_RCX]--;
            if (rep == 1 && !c->zf) break;
            if (rep == 2 && c->zf) break;
        }
    } while (rep);
}

void nscm_rep_scas(nscm_ctx* c, int n, int rep) {
    int64_t step = c->df ? -n : n;
    int bits = n * 8;
    uint64_t a = c->r[NSCM_RAX] & NSCM_MASK(bits);
    do {
        if (rep && !c->r[NSCM_RCX]) break;
        uint64_t b = rdn(c->r[NSCM_RDI], n);
        nscm_fl_sub(c, a, b, (a - b) & NSCM_MASK(bits), bits, 0);
        c->r[NSCM_RDI] += step;
        if (rep) {
            c->r[NSCM_RCX]--;
            if (rep == 1 && !c->zf) break;
            if (rep == 2 && c->zf) break;
        }
    } while (rep);
}

/* -------------------------------------------------------- thread utama */

#define STACK_SIZE (16u << 20)

static int call_guest(nscm_ctx* c, uint32_t rva) {
    nscm_fn fn = NULL;
    for (uint32_t lo = 0, hi = nscm_gen_function_count; lo < hi;) {
        uint32_t mid = (lo + hi) / 2;
        if (nscm_gen_functions[mid].rva == rva) { fn = nscm_gen_functions[mid].fn; break; }
        if (nscm_gen_functions[mid].rva < rva) lo = mid + 1; else hi = mid;
    }
    if (!fn) return -1;
    nscm_push(c, thunk_base + NSCM_THUNK_EXIT_THREAD * 16);
    fn(c);
    return 0;
}

int nscm_runtime_run(const nscm_runtime_config* cfg, nscm_runtime_result* out) {
    memset(out, 0, sizeof *out);
    memset(&nscm_rt, 0, sizeof nscm_rt);
    nscm_rt.cfg = cfg;
    nscm_rt.result = out;
    const char* slash = strrchr(cfg->exe_path, '/');
    snprintf(nscm_rt.exe_name, sizeof nscm_rt.exe_name, "%s", slash ? slash + 1 : cfg->exe_path);

    static nscm_ctx ctx;
    memset(&ctx, 0, sizeof ctx);
    void* volatile stack = NULL;

    int jr = setjmp(nscm_rt.exit_jmp);
    if (jr) {
        if (stack) munmap(stack, STACK_SIZE);
        return out->exited ? 0 : -1;
    }

    ensure_thunk_region();
    if (nscm_vfs_init(cfg) != 0) nscm_fatal("konfigurasi VFS tidak valid (folder game/save)");
    char err[256];
    if (nscm_load_image(cfg->exe_path, err, sizeof err) != 0) nscm_fatal("%s", err);

    stack = mmap(NULL, STACK_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (stack == MAP_FAILED) { stack = NULL; nscm_fatal("alokasi stack guest gagal"); }
    uint64_t top = ((uint64_t)(uintptr_t)stack + STACK_SIZE) & ~15ull;

    /* TEB/PEB minimal (gs:[0x30] self, gs:[0x58] array TLS, gs:[0x60] PEB). */
    uint8_t* teb = calloc(1, 0x2000);
    uint8_t* peb = calloc(1, 0x1000);
    uint64_t* tls_array = calloc(64, 8);
    if (!teb || !peb || !tls_array) nscm_fatal("alokasi TEB gagal");
    nscm_rt.teb = (uint64_t)(uintptr_t)teb;
    nscm_rt.peb = (uint64_t)(uintptr_t)peb;
    nscm_rt.tls_array = (uint64_t)(uintptr_t)tls_array;
    nscm_wr64(nscm_rt.teb + 0x08, top);
    nscm_wr64(nscm_rt.teb + 0x10, (uint64_t)(uintptr_t)stack);
    nscm_wr64(nscm_rt.teb + 0x30, nscm_rt.teb);
    nscm_wr64(nscm_rt.teb + 0x40, (uint64_t)getpid());
    nscm_wr64(nscm_rt.teb + 0x48, 1);
    nscm_wr64(nscm_rt.teb + 0x58, nscm_rt.tls_array);
    nscm_wr64(nscm_rt.teb + 0x60, nscm_rt.peb);
    nscm_wr64(nscm_rt.peb + 0x10, (uint64_t)nscm_image_base);
    if (nscm_setup_tls(nscm_rt.tls_array, err, sizeof err) != 0) nscm_fatal("%s", err);

    ctx.gs_base = nscm_rt.teb;
    ctx.mxcsr = 0x1f80;
    ctx.r[NSCM_RSP] = top;

    uint32_t cbs[64];
    uint32_t ncb = nscm_tls_callbacks(cbs, 64);
    for (uint32_t i = 0; i < ncb; i++) {
        ctx.r[NSCM_RCX] = (uint64_t)nscm_image_base; ctx.r[NSCM_RDX] = 1; ctx.r[NSCM_R8] = 0;
        ctx.r[NSCM_RSP] = top;
        /* Callback kembali ke thunk EXIT_THREAD hanya bila ia memanggil ExitThread; ret biasa kembali ke sini. */
        if (call_guest(&ctx, cbs[i]) != 0) nscm_fatal("TLS callback %#x tidak direkompilasi", cbs[i]);
    }
    ctx.r[NSCM_RSP] = top - 8 * 6;  /* ruang aman + alignment: rsp ≡ 8 (mod 16) setelah push alamat return */
    ctx.r[NSCM_RSP] &= ~15ull;
    ctx.r[NSCM_RCX] = nscm_rt.peb;
    nscm_log("menjalankan entry %#x (%u fungsi hasil rekompilasi)", nscm_gen_image.entry_rva, nscm_gen_function_count);
    if (call_guest(&ctx, nscm_gen_image.entry_rva) != 0) nscm_fatal("entry point tidak direkompilasi");
    out->exited = 1;
    out->exit_code = (int)(uint32_t)ctx.r[NSCM_RAX];
    munmap(stack, STACK_SIZE);
    return 0;
}
