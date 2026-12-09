#include "w32.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>

static const w32_mem_t *M;
static w32_config_t CFG;

static _Noreturn void fatalf(const char *fmt, unsigned long long a, unsigned long long b, unsigned long long c) {
    static char buf[256];
    snprintf(buf, sizeof buf, fmt, a, b, c);
    M->fatal(buf);
    abort();
}
static uint64_t rd64(uint64_t va) { uint64_t v; M->rd(va, &v, 8); return v; }
static void wr64(uint64_t va, uint64_t v) { M->wr(va, &v, 8); }
static void wr32(uint64_t va, uint32_t v) { M->wr(va, &v, 4); }
static void wr16(uint64_t va, uint16_t v) { M->wr(va, &v, 2); }

/* ---------------- VirtualAlloc: arena deterministik ---------------- */
#define PG 4096ull
#define GRAN 65536ull
#define MAXREG 256
typedef struct { uint64_t base, size; uint32_t prot; uint8_t *commit; int used; } vreg_t;
static vreg_t R[MAXREG];
static uint64_t g_next;
static uint8_t g_commitbits[1 << 22];          /* 1 bit per halaman: cukup untuk 16 GiB */
static size_t g_cb_used;

void w32_init(const w32_mem_t *m, const w32_config_t *cfg) {
    M = m; CFG = *cfg; g_next = W32_ARENA_BASE;
    memset(R, 0, sizeof R); g_cb_used = 0;
}

static vreg_t *find(uint64_t a) {
    for (int i = 0; i < MAXREG; i++) if (R[i].used && a >= R[i].base && a < R[i].base + R[i].size) return &R[i];
    return NULL;
}
static int is_c(vreg_t *r, uint64_t pg) { return (r->commit[pg >> 3] >> (pg & 7)) & 1; }

static void commit_range(vreg_t *r, uint64_t a, uint64_t e) {
    for (uint64_t p = (a - r->base) / PG; p < (e - r->base) / PG;) {
        if (is_c(r, p)) { p++; continue; }
        uint64_t q = p;
        while (q < (e - r->base) / PG && !is_c(r, q)) { r->commit[q >> 3] |= (uint8_t)(1 << (q & 7)); q++; }
        if (M->commit(r->base + p * PG, (q - p) * PG)) fatalf("commit gagal 0x%llx +0x%llx%.0llu", r->base + p * PG, (q - p) * PG, 0);
        p = q;
    }
}

uint64_t w32_VirtualAlloc(uint64_t addr, uint64_t size, uint32_t type, uint32_t prot) {
    const uint32_t COMMIT = 0x1000, RESERVE = 0x2000, TOPDOWN = 0x100000;
    if (type & ~(COMMIT | RESERVE | TOPDOWN)) fatalf("VirtualAlloc: tipe 0x%llx belum dimodelkan (addr 0x%llx size 0x%llx)", type, addr, size);
    if (prot != 0x04 && prot != 0x01) fatalf("VirtualAlloc: proteksi 0x%llx belum dimodelkan (addr 0x%llx size 0x%llx)", prot, addr, size);
    if (size == 0) return 0;
    if (type & RESERVE) {
        if (addr) fatalf("VirtualAlloc: reservasi di alamat tertentu 0x%llx belum dimodelkan (size 0x%llx)%.0llu", addr, size, 0);
        uint64_t sz = (size + PG - 1) & ~(PG - 1), base = g_next;
        if (base + sz > W32_ARENA_BASE + W32_ARENA_SIZE) return 0;   /* sama dengan Windows: kehabisan ruang -> NULL */
        int k = 0; while (k < MAXREG && R[k].used) k++;
        if (k == MAXREG) fatalf("VirtualAlloc: tabel region penuh%.0llu%.0llu%.0llu", 0, 0, 0);
        size_t nb = (size_t)((sz / PG + 7) / 8);
        if (g_cb_used + nb > sizeof g_commitbits) fatalf("VirtualAlloc: bitmap commit penuh (size 0x%llx)%.0llu%.0llu", size, 0, 0);
        R[k] = (vreg_t){ base, sz, prot, g_commitbits + g_cb_used, 1 };
        g_cb_used += nb;
        g_next = (base + sz + GRAN - 1) & ~(GRAN - 1);
        if ((type & COMMIT) && prot == 0x04) commit_range(&R[k], base, base + sz);
        return base;
    }
    /* COMMIT saja: harus di dalam region yang sudah direservasi */
    vreg_t *r = find(addr);
    if (!r || addr + size > r->base + r->size) fatalf("VirtualAlloc: commit di luar reservasi (addr 0x%llx size 0x%llx)%.0llu", addr, size, 0);
    uint64_t a = addr & ~(PG - 1), e = (addr + size + PG - 1) & ~(PG - 1);
    if (prot == 0x04) commit_range(r, a, e);
    return a;
}

uint32_t w32_VirtualFree(uint64_t addr, uint64_t size, uint32_t type) {
    const uint32_t DECOMMIT = 0x4000, RELEASE = 0x8000;
    vreg_t *r = find(addr);
    if (!r) fatalf("VirtualFree: alamat 0x%llx bukan milik arena (size 0x%llx type 0x%llx)", addr, size, type);
    static const uint8_t zero[4096];
    if (type == RELEASE) {
        if (addr != r->base || size != 0) return 0;                  /* Windows: ERROR_INVALID_PARAMETER */
        for (uint64_t p = 0; p < r->size / PG; p++) if (is_c(r, p)) M->wr(r->base + p * PG, zero, PG);
        r->used = 0;   /* halaman tetap terpetakan di proses ini; isinya dinolkan (tidak boleh dipakai lagi) */
        return 1;
    }
    if (type == DECOMMIT) {
        uint64_t a = addr & ~(PG - 1), e = size ? (addr + size + PG - 1) & ~(PG - 1) : r->base + r->size;
        for (uint64_t p = (a - r->base) / PG; p < (e - r->base) / PG; p++)
            if (is_c(r, p)) M->wr(r->base + p * PG, zero, PG);   /* recommit Windows = halaman nol */
        return 1;
    }
    fatalf("VirtualFree: tipe 0x%llx belum dimodelkan (addr 0x%llx size 0x%llx)", type, addr, size);
}

uint64_t w32_VirtualQuery(uint64_t addr, uint64_t mbi, uint64_t len) {
    if (len < 48) return 0;
    vreg_t *r = find(addr);
    if (!r) fatalf("VirtualQuery: alamat 0x%llx di luar arena belum dimodelkan%.0llu%.0llu", addr, 0, 0);
    uint64_t p = (addr - r->base) / PG, q = p;
    int c = is_c(r, p);
    while (q < r->size / PG && is_c(r, q) == c) q++;
    wr64(mbi + 0, r->base + p * PG);
    wr64(mbi + 8, r->base);
    wr32(mbi + 16, r->prot);
    wr32(mbi + 20, 0);
    wr64(mbi + 24, (q - p) * PG);
    wr32(mbi + 32, c ? 0x1000 : 0x2000);
    wr32(mbi + 36, c ? r->prot : 0);
    wr32(mbi + 40, 0x20000);
    wr32(mbi + 44, 0);
    return 48;
}

int w32_committed(uint64_t *va, uint64_t *len, int max) {
    int n = 0;
    for (int i = 0; i < MAXREG; i++) {
        if (!R[i].used) continue;
        for (uint64_t p = 0; p < R[i].size / PG;) {
            if (!is_c(&R[i], p)) { p++; continue; }
            uint64_t q = p; while (q < R[i].size / PG && is_c(&R[i], q)) q++;
            if (n < max) { va[n] = R[i].base + p * PG; len[n] = (q - p) * PG; }
            n++; p = q;
        }
    }
    return n;
}

/* ---------------- sistem ---------------- */
void w32_GetSystemInfo(uint64_t si) {
    wr16(si + 0, 9);                 /* PROCESSOR_ARCHITECTURE_AMD64 (CPU yang dimodelkan oleh kode ini) */
    wr16(si + 2, 0);
    wr32(si + 4, 4096);              /* dwPageSize */
    wr64(si + 8, 0x10000);           /* lpMinimumApplicationAddress */
    wr64(si + 16, 0x7FFFFFFEFFFFull);
    wr64(si + 24, CFG.ncpu >= 64 ? ~0ull : ((1ull << CFG.ncpu) - 1));
    wr32(si + 32, CFG.ncpu);
    wr32(si + 36, 8664);             /* PROCESSOR_AMD_X8664 */
    wr32(si + 40, 65536);            /* dwAllocationGranularity */
    wr16(si + 44, 6); wr16(si + 46, 0);
}
/* Fitur CPU yang BENAR-BENAR diimplementasikan lifter: SSE/SSE2 dan __fastfail (int 0x29). */
uint32_t w32_IsProcessorFeaturePresent(uint32_t f) {
    switch (f) { case 6: case 10: case 23: return 1; default: return 0; }
}
uint64_t w32_GetCurrentProcess(void) { return ~0ull; }        /* pseudo-handle Windows (-1) */
uint32_t w32_GetCurrentThreadId(void) { return CFG.thread_id; }

/* Critical section: satu thread guest. Field yang ditulis mengikuti tata letak RTL_CRITICAL_SECTION. */
void w32_InitializeCriticalSection(uint64_t cs) {
    wr64(cs + 0, ~0ull); wr32(cs + 8, (uint32_t)-1); wr32(cs + 12, 0); wr64(cs + 16, 0); wr64(cs + 24, 0); wr64(cs + 32, 0);
}
void w32_EnterCriticalSection(uint64_t cs) {
    uint64_t owner = rd64(cs + 16); uint32_t rec; M->rd(cs + 12, &rec, 4);
    if (owner && owner != CFG.thread_id) fatalf("EnterCriticalSection 0x%llx dimiliki thread lain %llu (deadlock satu thread)%.0llu", cs, owner, 0);
    wr64(cs + 16, CFG.thread_id); wr32(cs + 12, rec + 1);
}
void w32_LeaveCriticalSection(uint64_t cs) {
    uint64_t owner = rd64(cs + 16); uint32_t rec; M->rd(cs + 12, &rec, 4);
    if (owner != CFG.thread_id || rec == 0) fatalf("LeaveCriticalSection 0x%llx tanpa Enter (owner %llu rec %llu)", cs, owner, rec);
    wr32(cs + 12, rec - 1);
    if (rec == 1) wr64(cs + 16, 0);
}
void w32_DeleteCriticalSection(uint64_t cs) { (void)cs; }

uint32_t w32_SetEvent(uint64_t h) { fatalf("SetEvent(0x%llx): event belum dimodelkan%.0llu%.0llu", h, 0, 0); }
uint32_t w32_ResetEvent(uint64_t h) { fatalf("ResetEvent(0x%llx): event belum dimodelkan%.0llu%.0llu", h, 0, 0); }
uint32_t w32_WaitForSingleObjectEx(uint64_t h, uint32_t ms, uint32_t al) {
    fatalf("WaitForSingleObjectEx(0x%llx, %llu, %llu): objek sinkronisasi belum dimodelkan", h, ms, al);
}
void w32_Sleep(uint32_t ms) { (void)ms; }   /* satu thread: tidak ada yang bisa berjalan selama tidur */

/* ---------------- heap CRT: dari arena, deterministik ---------------- */
#define HEAP_RES (1ull << 30)
static uint64_t g_hbase, g_htop, g_hcommit;
typedef struct { uint64_t p, n; } blk_t;
static blk_t g_live[1 << 16]; static int g_nlive;
static blk_t g_freel[1 << 16]; static int g_nfree;

static uint64_t heap_bump(uint64_t n, uint64_t align) {
    if (!g_hbase) { g_hbase = w32_VirtualAlloc(0, HEAP_RES, 0x2000, 4); g_htop = g_hcommit = g_hbase; }
    uint64_t p = (g_htop + align - 1) & ~(align - 1);
    if (p + n > g_hbase + HEAP_RES) return 0;
    if (p + n > g_hcommit) {
        uint64_t e = (p + n + GRAN - 1) & ~(GRAN - 1);
        w32_VirtualAlloc(g_hcommit, e - g_hcommit, 0x1000, 4);
        g_hcommit = e;
    }
    g_htop = p + n;
    return p;
}
uint64_t w32_aligned_malloc(uint64_t n, uint64_t align) {
    if (align == 0 || (align & (align - 1))) return 0;
    if (align < 16) align = 16;
    uint64_t sz = (n + 15) & ~15ull; if (!sz) sz = 16;
    for (int i = 0; i < g_nfree; i++)                       /* first-fit dengan ukuran & perataan pas */
        if (g_freel[i].n == sz && (g_freel[i].p & (align - 1)) == 0) {
            uint64_t p = g_freel[i].p; g_freel[i] = g_freel[--g_nfree];
            if (g_nlive == (1 << 16)) fatalf("heap: terlalu banyak blok hidup%.0llu%.0llu%.0llu", 0, 0, 0);
            g_live[g_nlive++] = (blk_t){ p, sz }; return p;
        }
    uint64_t p = heap_bump(sz, align);
    if (!p) return 0;
    if (g_nlive == (1 << 16)) fatalf("heap: terlalu banyak blok hidup%.0llu%.0llu%.0llu", 0, 0, 0);
    g_live[g_nlive++] = (blk_t){ p, sz };
    return p;
}
uint64_t w32_malloc(uint64_t n) { return w32_aligned_malloc(n, 16); }
void w32_aligned_free(uint64_t p) {
    if (!p) return;
    for (int i = g_nlive - 1; i >= 0; i--)
        if (g_live[i].p == p) {
            if (g_nfree == (1 << 16)) fatalf("heap: daftar bebas penuh%.0llu%.0llu%.0llu", 0, 0, 0);
            g_freel[g_nfree++] = g_live[i]; g_live[i] = g_live[--g_nlive]; return;
        }
    fatalf("free(0x%llx): bukan blok heap yang hidup (double free / pointer asing)%.0llu%.0llu", p, 0, 0);
}
void w32_free(uint64_t p) { w32_aligned_free(p); }

/* ---------------- stdio (debug output) ---------------- */
uint64_t w32_acrt_iob_func(uint32_t i) {
    if (i > 2) fatalf("__acrt_iob_func(%llu)%.0llu%.0llu", i, 0, 0);
    return W32_IOB_BASE + 0x58ull * i;
}
static void rdstr(uint64_t va, char *o, size_t n) {
    size_t k = 0; char ch;
    for (; k + 1 < n; k++) { M->rd(va + k, &ch, 1); if (!ch) break; o[k] = ch; }
    o[k] = 0;
}
/* Pemformat printf milik lapisan ini (subset). Konversi yang belum dimodelkan -> fatal, bukan keluaran karangan. */
static size_t fmt_core(uint64_t fmt, uint64_t va, char *out, size_t cap) {
    char f[2048]; rdstr(fmt, f, sizeof f);
    size_t o = 0;
    for (const char *p = f; *p; p++) {
        if (o + 600 > cap) fatalf("printf: keluaran > %llu byte belum dimodelkan%.0llu%.0llu", (unsigned long long)cap, 0, 0);
        if (*p != '%') { out[o++] = *p; continue; }
        char spec[40]; size_t s = 0; spec[s++] = *p++;
        while (*p && strchr("-+ #0", *p) && s < 20) spec[s++] = *p++;
        if (*p == '*' || (p[0] == '.' && p[1] == '*')) fatalf("printf: lebar '*' belum dimodelkan%.0llu%.0llu%.0llu", 0, 0, 0);
        while (*p && ((*p >= '0' && *p <= '9') || *p == '.') && s < 30) spec[s++] = *p++;
        int ll = 0;
        if (*p == 'l' && p[1] == 'l') { ll = 1; p += 2; } else if (*p == 'z' || *p == 'I') { ll = 1; p += (p[0] == 'I' && p[1] == '6' && p[2] == '4') ? 3 : 1; }
        else if (*p == 'l' || *p == 'h') p++;
        char cv = *p; uint64_t a;
        if (cv == '%') { out[o++] = '%'; continue; }
        if (!cv || !strchr("diuxXcsp", cv)) fatalf("printf: konversi '%%%c' belum dimodelkan%.0llu%.0llu", (unsigned long long)(unsigned char)cv, 0, 0);
        M->rd(va, &a, 8); va += 8;
        if (cv == 's') { char str[512]; spec[s++] = 's'; spec[s] = 0; if (a) rdstr(a, str, sizeof str); else strcpy(str, "(null)"); o += (size_t)snprintf(out + o, cap - o, spec, str); continue; }
        if (cv == 'p') { o += (size_t)snprintf(out + o, cap - o, "%016llX", (unsigned long long)a); continue; }
        if (cv == 'c') { out[o++] = (char)a; continue; }
        spec[s++] = 'l'; spec[s++] = 'l'; spec[s++] = cv; spec[s] = 0;
        long long v = ll ? (long long)a : (cv == 'd' || cv == 'i') ? (long long)(int32_t)a : (long long)(uint32_t)a;
        o += (size_t)snprintf(out + o, cap - o, spec, v);
    }
    out[o] = 0;
    return o;
}
int32_t w32_stdio_common_vfprintf(uint64_t opts, uint64_t file, uint64_t fmt, uint64_t locale, uint64_t va) {
    (void)opts; (void)locale;
    if (file < W32_IOB_BASE || file > W32_IOB_BASE + 2 * 0x58) fatalf("vfprintf ke FILE* 0x%llx yang tidak dikenal%.0llu%.0llu", file, 0, 0);
    static char out[16384]; size_t o = fmt_core(fmt, va, out, sizeof out);
    fprintf(stderr, "[game stdio] %s", out);
    return (int32_t)o;
}
/* __stdio_common_vsprintf(options, buffer, count, format, locale, arglist) */
int32_t w32_stdio_common_vsprintf(uint64_t opts, uint64_t buf, uint64_t cnt, uint64_t fmt, uint64_t locale, uint64_t va) {
    (void)locale;
    static char out[16384]; size_t o = fmt_core(fmt, va, out, sizeof out);
    const uint64_t STD = 0x2, NULLTERM = 0x1;   /* _CRT_INTERNAL_PRINTF_STANDARD_SNPRINTF_BEHAVIOR, LEGACY_VSPRINTF_NULL_TERMINATION */
    if (!buf) { if (cnt) fatalf("vsprintf: buffer NULL dengan count %llu%.0llu%.0llu", cnt, 0, 0); return (int32_t)o; }
    if (o < cnt) { M->wr(buf, out, o + 1); return (int32_t)o; }
    if (opts & STD) { if (cnt) { M->wr(buf, out, cnt - 1); char z = 0; M->wr(buf + cnt - 1, &z, 1); } return (int32_t)o; }
    if (o == cnt && !(opts & NULLTERM)) { M->wr(buf, out, o); return (int32_t)o; }
    fatalf("vsprintf: keluaran %llu byte melebihi buffer %llu (opsi 0x%llx) belum dimodelkan", (unsigned long long)o, cnt, opts);
}

/* atexit: dicatat (dijalankan saat exit; belum ada exit pada titik pemeriksaan ini). */
static uint64_t g_atexit[4096]; static int g_natexit;
int32_t w32_crt_atexit(uint64_t fn) { if (g_natexit == 4096) return -1; g_atexit[g_natexit++] = fn; return 0; }
int32_t w32_register_onexit_function(uint64_t table, uint64_t fn) { (void)table; return w32_crt_atexit(fn); }
uint32_t w32_ceilf(uint32_t x) { float f; memcpy(&f, &x, 4); f = ceilf(f); memcpy(&x, &f, 4); return x; }

/* ======================= startup CRT / loader ======================= */
const char *const W32_DYN_NAMES[W32_NDYN] = { "WakeAllConditionVariable", "SleepConditionVariableCS", "InitializeCriticalSectionAndSpinCount" };
w32_progress_t w32_progress;

void w32_cpuid(uint32_t leaf, uint32_t sub, uint32_t out[4]) {
    (void)sub;
    memset(out, 0, 16);
    switch (leaf) {
    case 0:  /* max leaf 1; vendor "NSCMvirtCPU0" (bukan Intel/AMD: tidak ada jalur khusus vendor) */
        out[0] = 1; memcpy(&out[1], "NSCM", 4); memcpy(&out[3], "virt", 4); memcpy(&out[2], "CPU0", 4); break;
    case 1:  /* EDX: FPU CX8 CMOV MMX FXSR SSE SSE2 (baseline arsitektural x86-64); ECX: kosong (tanpa SSE3+/AVX/OSXSAVE) */
        out[0] = 0x00000F00u; out[1] = 0; out[2] = 0;
        out[3] = (1u << 0) | (1u << 8) | (1u << 15) | (1u << 23) | (1u << 24) | (1u << 25) | (1u << 26); break;
    case 0x80000000u: out[0] = 0x80000001u; break;
    case 0x80000001u: out[3] = (1u << 11) | (1u << 20) | (1u << 29); break;   /* SYSCALL NX LM */
    default: break;   /* leaf di atas maksimum: Intel mengembalikan leaf tertinggi; dibuat 0 dan dicatat di dokumen */
    }
}

void w32_loader_tls_attach(uint64_t image_base, const uint64_t *cb, int n) {
    for (int i = 0; i < n; i++) M->call(cb[i], image_base, 1 /* DLL_PROCESS_ATTACH */, 0, 0);
}

static void rdwstr(uint64_t va, char *o, size_t n) {
    size_t k = 0; uint16_t ch;
    for (; k + 1 < n; k++) { M->rd(va + 2 * k, &ch, 2); if (!ch) break; o[k] = ch < 128 ? (char)ch : '?'; }
    o[k] = 0;
}
static int ieq(const char *a, const char *b) { for (; *a && *b; a++, b++) { char x = *a, y = *b; if (x >= 'A' && x <= 'Z') x += 32; if (y >= 'A' && y <= 'Z') y += 32; if (x != y) return 0; } return *a == *b; }

uint64_t w32_GetModuleHandleW(uint64_t name) {
    if (!name) return 0x140000000ull;
    char n[260]; rdwstr(name, n, sizeof n);
    if (ieq(n, "kernel32.dll") || ieq(n, "kernel32")) return W32_HMOD_KERNEL32;
    if (ieq(n, "api-ms-win-core-synch-l1-2-0.dll") || ieq(n, "api-ms-win-core-synch-l1-2-0")) return W32_HMOD_SYNCH;
    static char msg[300]; snprintf(msg, sizeof msg, "GetModuleHandleW(\"%s\"): modul belum dimodelkan", n);
    M->fatal(msg); abort();
}
/* LoadLibraryA: hanya modul sistem yang dimodelkan (tidak memuat DLL apa pun). Lainnya -> trap. */
uint64_t w32_LoadLibraryA(uint64_t name) {
    char n[260]; rdstr(name, n, sizeof n);
    if (ieq(n, "kernel32.dll") || ieq(n, "kernel32")) return W32_HMOD_KERNEL32;
    static char msg[300]; snprintf(msg, sizeof msg, "LoadLibraryA(\"%s\"): modul belum dimodelkan", n);
    M->fatal(msg); abort();
}
uint64_t w32_GetProcAddress(uint64_t h, uint64_t name) {
    char n[256];
    if (name < 0x10000) fatalf("GetProcAddress(0x%llx, ordinal %llu) belum dimodelkan%.0llu", h, name, 0);
    rdstr(name, n, sizeof n);
    if (h == W32_HMOD_KERNEL32 || h == W32_HMOD_SYNCH)
        for (int k = 0; k < W32_NDYN; k++) if (strcmp(n, W32_DYN_NAMES[k]) == 0) return W32_DYN_BASE + W32_STEP * (uint64_t)k;
    static char msg[300]; snprintf(msg, sizeof msg, "GetProcAddress(0x%llx, \"%s\"): fungsi belum diimplementasikan", (unsigned long long)h, n);
    M->fatal(msg); abort();
}
uint32_t w32_InitializeCriticalSectionAndSpinCount(uint64_t cs, uint32_t spin) { (void)spin; w32_InitializeCriticalSection(cs); return 1; }
void w32_InitializeSListHead(uint64_t h) { wr64(h, 0); wr64(h + 8, 0); }
void w32_GetStartupInfoW(uint64_t si) {
    static const uint8_t z[104]; M->wr(si, z, 104); wr32(si, 104);          /* cb; dwFlags=0: tanpa STARTF_* */
}
uint32_t w32_IsDebuggerPresent(void) { return 0; }
static uint64_t g_uef;
uint64_t w32_SetUnhandledExceptionFilter(uint64_t f) { uint64_t o = g_uef; g_uef = f; return o; }
/* Jam virtual deterministik (bukan jam dinding): 2026-01-01T00:00:00Z, maju 1 ms tiap pembacaan. */
static uint64_t g_ft = 134117856000000000ull, g_qpc = 1000000ull;
void w32_GetSystemTimeAsFileTime(uint64_t ft) { wr64(ft, g_ft); g_ft += 10000; }
uint32_t w32_QueryPerformanceCounter(uint64_t p) { wr64(p, g_qpc); g_qpc += 10000; return 1; }
uint32_t w32_QueryPerformanceFrequency(uint64_t p) { wr64(p, 10000000ull); return 1; }
uint32_t w32_GetCurrentProcessId(void) { return CFG.process_id; }
uint64_t w32_CreateEventW(uint64_t a, uint32_t manual, uint32_t init, uint64_t name) {
    (void)a; fatalf("CreateEventW(manual=%llu, init=%llu, name=0x%llx): event belum dimodelkan", manual, init, name);
}
uint32_t w32_CloseHandle(uint64_t h) { fatalf("CloseHandle(0x%llx): handle tidak dikenal%.0llu%.0llu", h, 0, 0); }

/* --- status CRT (milik CRT, bukan memori game) --- */
static uint32_t g_apptype, g_fmode, g_thrloc = 2 /* _DISABLE_PER_THREAD_LOCALE */;
static uint64_t g_matherr, g_tls_atexit, g_cmdline, g_commode;
void w32_set_app_type(uint32_t t) { g_apptype = t; }
int32_t w32_configthreadlocale(int32_t m) {
    int32_t old = (int32_t)g_thrloc;
    if (m == 1 || m == 2) g_thrloc = (uint32_t)m; else if (m == -1) g_thrloc = 2; else if (m != 0) return -1;
    return old == 1 ? 1 : 2;
}
void w32_setusermatherr(uint64_t f) { g_matherr = f; }
int32_t w32_configure_wide_argv(uint32_t mode) { return mode <= 2 ? 0 : 22 /* EINVAL */; }
int32_t w32_initialize_wide_environment(void) { return 0; }
/* Tabel onexit: representasi milik CRT ini = pointer polos (UCRT asli menyandikannya dengan cookie-nya). */
int32_t w32_initialize_onexit_table(uint64_t t) {
    if (!t) return -1;
    if (rd64(t) != 0) return 0;
    wr64(t, 0); wr64(t + 8, 0); wr64(t + 16, 0);
    return 0;
}
static void run_init(uint64_t p, int xc, int32_t *ret) {
    uint64_t fn = rd64(p);
    if (!fn) return;
    if (xc && CFG.initterm_limit >= 0 && (int64_t)w32_progress.initterm_done >= CFG.initterm_limit) {
        w32_progress.initterm_next = fn; M->stop("batas _initterm tercapai");
    }
    w32_progress.initterm_next = fn; w32_progress.in_xc = xc;
    uint64_t r = M->call(fn, 0, 0, 0, 0);
    if (ret) *ret = (int32_t)r;
    if (xc) { w32_progress.initterm_done++; w32_progress.initterm_last = fn; }
}
void w32_initterm(uint64_t a, uint64_t z) {
    for (uint64_t p = a; p < z; p += 8) run_init(p, 1, NULL);
}
int32_t w32_initterm_e(uint64_t a, uint64_t z) {
    for (uint64_t p = a; p < z; p += 8) { int32_t r = 0; run_init(p, 0, &r); if (r) return r; }
    return 0;
}
void w32_register_thread_local_exe_atexit_callback(uint64_t f) {
    if (g_tls_atexit) fatalf("_register_thread_local_exe_atexit_callback dua kali (0x%llx)%.0llu%.0llu", f, 0, 0);   /* UCRT: abort */
    g_tls_atexit = f;
}
/* Baris perintah WinMain: kosong (game dijalankan tanpa argumen). */
uint64_t w32_get_wide_winmain_command_line(void) {
    if (!g_cmdline) { g_cmdline = w32_malloc(16); wr64(g_cmdline, 0); }
    return g_cmdline;
}
uint64_t w32_p_commode(void) {
    if (!g_commode) { g_commode = w32_malloc(16); wr64(g_commode, 0); }
    return g_commode;
}
int32_t w32_set_fmode(int32_t m) {
    if (m != 0x4000 && m != 0x8000 && m != 0x10000 && m != 0x20000 && m != 0x40000) return 22;
    g_fmode = (uint32_t)m; return 0;
}
_Noreturn void w32_exit(const char *which, int32_t code) {
    static char msg[128]; snprintf(msg, sizeof msg, "game memanggil %s(%d)", which, code); M->fatal(msg); abort();
}
void w32_WakeAllConditionVariable(uint64_t cv) { (void)cv; }   /* satu thread: tidak ada penunggu */
uint32_t w32_SleepConditionVariableCS(uint64_t cv, uint64_t cs, uint32_t ms) {
    fatalf("SleepConditionVariableCS(0x%llx, 0x%llx, %llu): menunggu thread lain (deadlock satu thread)", cv, cs, ms);
}
uint64_t w32_guest_call(uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) { return M->call(fn, a0, a1, a2, a3); }

/* --- string/memori: semantik C standar, langsung di memori guest --- */
static uint8_t rb(uint64_t a) { uint8_t v; M->rd(a, &v, 1); return v; }
static void wb(uint64_t a, uint8_t v) { M->wr(a, &v, 1); }
uint64_t w32_memmove(uint64_t d, uint64_t s, uint64_t n) {
    static uint8_t t[65536];
    for (uint64_t off = 0; off < n;) {
        uint64_t k = n - off < sizeof t ? n - off : sizeof t;
        uint64_t src = d > s ? s + n - off - k : s + off, dst = d > s ? d + n - off - k : d + off;
        M->rd(src, t, (size_t)k); M->wr(dst, t, (size_t)k); off += k;
    }
    return d;
}
uint64_t w32_memchr(uint64_t p, uint32_t c, uint64_t n) { for (uint64_t i = 0; i < n; i++) if (rb(p + i) == (uint8_t)c) return p + i; return 0; }
int32_t w32_memcmp(uint64_t a, uint64_t b, uint64_t n) {
    for (uint64_t i = 0; i < n; i++) { int x = rb(a + i), y = rb(b + i); if (x != y) return x < y ? -1 : 1; }
    return 0;
}
uint64_t w32_strchr(uint64_t p, uint32_t c) { for (;; p++) { uint8_t v = rb(p); if (v == (uint8_t)c) return p; if (!v) return 0; } }
uint64_t w32_strrchr(uint64_t p, uint32_t c) { uint64_t r = 0; for (;; p++) { uint8_t v = rb(p); if (v == (uint8_t)c) r = p; if (!v) return r; } }
uint64_t w32_strstr(uint64_t h, uint64_t n) {
    if (!rb(n)) return h;
    for (; rb(h); h++) { uint64_t i = 0; while (rb(n + i) && rb(h + i) == rb(n + i)) i++; if (!rb(n + i)) return h; }
    return 0;
}
int32_t w32_strncmp(uint64_t a, uint64_t b, uint64_t n) {
    for (uint64_t i = 0; i < n; i++) { int x = rb(a + i), y = rb(b + i); if (x != y) return x < y ? -1 : 1; if (!x) return 0; }
    return 0;
}
uint64_t w32_strncpy(uint64_t d, uint64_t s, uint64_t n) {
    uint64_t i = 0; for (; i < n; i++) { uint8_t v = rb(s + i); wb(d + i, v); if (!v) break; }
    for (; i < n; i++) wb(d + i, 0);
    return d;
}
static uint32_t g_newmode;
int32_t w32_set_new_mode(int32_t m) { if (m != 0 && m != 1) return -1; int32_t o = (int32_t)g_newmode; g_newmode = (uint32_t)m; return o; }
/* fmodf/lrintf dengan NaN/invalid dimodelkan seperti SSE (bukan libm host) */
uint32_t w32_fmodf(uint32_t x, uint32_t y) {
    float fx, fy; memcpy(&fx, &x, 4); memcpy(&fy, &y, 4);
    if ((x & 0x7FFFFFFF) > 0x7F800000) return x | 0x400000;
    if ((y & 0x7FFFFFFF) > 0x7F800000) return y | 0x400000;
    if ((y & 0x7FFFFFFF) == 0 || (x & 0x7FFFFFFF) == 0x7F800000) return 0xFFC00000u;
    float r = fmodf(fx, fy); uint32_t u; memcpy(&u, &r, 4); return u;   /* fmod eksak (IEEE), sama di semua platform */
}
int32_t w32_lrintf(uint32_t x) {        /* long Windows = 32-bit; mode pembulatan: ke genap terdekat */
    float f; memcpy(&f, &x, 4);
    if ((x & 0x7FFFFFFF) >= 0x4F000000) return (int32_t)0x80000000;   /* NaN, inf, |x| >= 2^31 -> indefinite */
    return (int32_t)nearbyintf(f);
}

/* timeGetTime: jam milidetik virtual (deterministik, satu sumber dengan model QPC: maju 1 ms tiap baca). */
static uint32_t g_ms = 1000;
uint32_t w32_timeGetTime(void) { return g_ms++; }
uint32_t w32_GetTickCount(void) { return g_ms++; }
