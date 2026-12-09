/* Wrapper impor untuk eksekusi x86-64 asli (referensi): fungsi ms_abi yang dipasang ke IAT. */
#define _GNU_SOURCE
#include "w32.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <dlfcn.h>
#define MS __attribute__((ms_abi))

static uint64_t MS r_VirtualAlloc(uint64_t a, uint64_t s, uint32_t t, uint32_t p) { return w32_VirtualAlloc(a, s, t, p); }
static uint32_t MS r_VirtualFree(uint64_t a, uint64_t s, uint32_t t) { return w32_VirtualFree(a, s, t); }
static uint64_t MS r_VirtualQuery(uint64_t a, uint64_t m, uint64_t l) { return w32_VirtualQuery(a, m, l); }
static void MS r_GetSystemInfo(uint64_t si) { w32_GetSystemInfo(si); }
static uint32_t MS r_IsProcessorFeaturePresent(uint32_t f) { return w32_IsProcessorFeaturePresent(f); }
static uint64_t MS r_GetCurrentProcess(void) { return w32_GetCurrentProcess(); }
static uint32_t MS r_GetCurrentThreadId(void) { return w32_GetCurrentThreadId(); }
static void MS r_InitializeCriticalSection(uint64_t cs) { w32_InitializeCriticalSection(cs); }
static void MS r_EnterCriticalSection(uint64_t cs) { w32_EnterCriticalSection(cs); }
static void MS r_LeaveCriticalSection(uint64_t cs) { w32_LeaveCriticalSection(cs); }
static void MS r_DeleteCriticalSection(uint64_t cs) { w32_DeleteCriticalSection(cs); }
static uint32_t MS r_SetEvent(uint64_t h) { return w32_SetEvent(h); }
static uint32_t MS r_ResetEvent(uint64_t h) { return w32_ResetEvent(h); }
static uint32_t MS r_WaitForSingleObjectEx(uint64_t h, uint32_t ms, uint32_t al) { return w32_WaitForSingleObjectEx(h, ms, al); }
static void MS r_Sleep(uint32_t ms) { w32_Sleep(ms); }
static void *MS r_memcpy(void *d, const void *s, size_t n) { return memcpy(d, s, n); }
static void *MS r_memset(void *d, int v, size_t n) { return memset(d, v, n); }
static void MS r_purecall(void) { fprintf(stderr, "TRAP: _purecall\n"); _exit(3); }
static uint64_t MS r_malloc(uint64_t n) { return w32_malloc(n); }
static void MS r_free(uint64_t p) { w32_free(p); }
static uint64_t MS r_aligned_malloc(uint64_t n, uint64_t a) { return w32_aligned_malloc(n, a); }
static void MS r_aligned_free(uint64_t p) { w32_aligned_free(p); }
static float MS r_ceilf(float x) { uint32_t u; memcpy(&u, &x, 4); u = w32_ceilf(u); memcpy(&x, &u, 4); return x; }
static int32_t MS r_crt_atexit(uint64_t f) { return w32_crt_atexit(f); }
static int32_t MS r_register_onexit_function(uint64_t t, uint64_t f) { return w32_register_onexit_function(t, f); }
static void MS r_abort(void) { fprintf(stderr, "TRAP: abort() dipanggil game\n"); _exit(3); }
static uint64_t MS r_acrt_iob_func(uint32_t i) { return w32_acrt_iob_func(i); }
static int32_t MS r_vfprintf(uint64_t o, uint64_t f, uint64_t fmt, uint64_t l, uint64_t va) { return w32_stdio_common_vfprintf(o, f, fmt, l, va); }

static uint64_t MS r_GetModuleHandleW(uint64_t n) { return w32_GetModuleHandleW(n); }
static uint64_t MS r_GetProcAddress(uint64_t h, uint64_t n) { return w32_GetProcAddress(h, n); }
static uint32_t MS r_InitializeCriticalSectionAndSpinCount(uint64_t cs, uint32_t s) { return w32_InitializeCriticalSectionAndSpinCount(cs, s); }
static void MS r_InitializeSListHead(uint64_t h) { w32_InitializeSListHead(h); }
static void MS r_GetStartupInfoW(uint64_t si) { w32_GetStartupInfoW(si); }
static uint32_t MS r_IsDebuggerPresent(void) { return w32_IsDebuggerPresent(); }
static uint64_t MS r_SetUnhandledExceptionFilter(uint64_t f) { return w32_SetUnhandledExceptionFilter(f); }
static void MS r_GetSystemTimeAsFileTime(uint64_t f) { w32_GetSystemTimeAsFileTime(f); }
static uint32_t MS r_QueryPerformanceCounter(uint64_t p) { return w32_QueryPerformanceCounter(p); }
static uint32_t MS r_QueryPerformanceFrequency(uint64_t p) { return w32_QueryPerformanceFrequency(p); }
static uint32_t MS r_GetCurrentProcessId(void) { return w32_GetCurrentProcessId(); }
static uint64_t MS r_CreateEventW(uint64_t a, uint32_t m, uint32_t i, uint64_t n) { return w32_CreateEventW(a, m, i, n); }
static uint32_t MS r_CloseHandle(uint64_t h) { return w32_CloseHandle(h); }
static void MS r_set_app_type(uint32_t t) { w32_set_app_type(t); }
static int32_t MS r_configthreadlocale(int32_t m) { return w32_configthreadlocale(m); }
static void MS r_setusermatherr(uint64_t f) { w32_setusermatherr(f); }
static int32_t MS r_configure_wide_argv(uint32_t m) { return w32_configure_wide_argv(m); }
static int32_t MS r_initialize_wide_environment(void) { return w32_initialize_wide_environment(); }
static int32_t MS r_initialize_onexit_table(uint64_t t) { return w32_initialize_onexit_table(t); }
static void MS r_initterm(uint64_t a, uint64_t z) { w32_initterm(a, z); }
static int32_t MS r_initterm_e(uint64_t a, uint64_t z) { return w32_initterm_e(a, z); }
static void MS r_register_tls_atexit(uint64_t f) { w32_register_thread_local_exe_atexit_callback(f); }
static uint64_t MS r_get_wide_winmain_command_line(void) { return w32_get_wide_winmain_command_line(); }
static uint64_t MS r_p_commode(void) { return w32_p_commode(); }
static int32_t MS r_set_fmode(int32_t m) { return w32_set_fmode(m); }
static void MS r_cexit(void) { w32_exit("_cexit", 0); }
static void MS r__exit(int32_t c) { w32_exit("_exit", c); }
static void MS r_exit(int32_t c) { w32_exit("exit", c); }
static void MS r_WakeAllConditionVariable(uint64_t cv) { w32_WakeAllConditionVariable(cv); }
static uint32_t MS r_SleepConditionVariableCS(uint64_t cv, uint64_t cs, uint32_t ms) { return w32_SleepConditionVariableCS(cv, cs, ms); }

static int32_t MS r_vsprintf(uint64_t o, uint64_t b, uint64_t n, uint64_t f, uint64_t l, uint64_t va) { return w32_stdio_common_vsprintf(o, b, n, f, l, va); }
static uint64_t MS r_memmove(uint64_t d, uint64_t s, uint64_t n) { return w32_memmove(d, s, n); }
static uint64_t MS r_memchr(uint64_t p, uint32_t c, uint64_t n) { return w32_memchr(p, c, n); }
static int32_t MS r_memcmp(uint64_t a, uint64_t b, uint64_t n) { return w32_memcmp(a, b, n); }
static uint64_t MS r_strchr(uint64_t p, uint32_t c) { return w32_strchr(p, c); }
static uint64_t MS r_strrchr(uint64_t p, uint32_t c) { return w32_strrchr(p, c); }
static uint64_t MS r_strstr(uint64_t h, uint64_t n) { return w32_strstr(h, n); }
static int32_t MS r_strncmp(uint64_t a, uint64_t b, uint64_t n) { return w32_strncmp(a, b, n); }
static uint64_t MS r_strncpy(uint64_t d, uint64_t s, uint64_t n) { return w32_strncpy(d, s, n); }
static int32_t MS r_set_new_mode(int32_t m) { return w32_set_new_mode(m); }
static float MS r_fmodf(float x, float y) { uint32_t a, b; memcpy(&a, &x, 4); memcpy(&b, &y, 4); a = w32_fmodf(a, b); memcpy(&x, &a, 4); return x; }
static int32_t MS r_lrintf(float x) { uint32_t a; memcpy(&a, &x, 4); return w32_lrintf(a); }
static void MS r_terminate(void) { fprintf(stderr, "TRAP: std::terminate() dipanggil game\n"); _exit(3); }
static void MS r_TerminateProcess(uint64_t h, uint32_t c) { fprintf(stderr, "TRAP: TerminateProcess(0x%llx, %u) dipanggil game\n", (unsigned long long)h, c); _exit(3); }
static void MS r_Xlength_error(void) { fprintf(stderr, "TRAP: std::_Xlength_error: pengecualian C++ (penanganan exception belum dimodelkan)\n"); _exit(3); }
static void MS r_Xout_of_range(void) { fprintf(stderr, "TRAP: std::_Xout_of_range: pengecualian C++ (penanganan exception belum dimodelkan)\n"); _exit(3); }
static uint64_t MS r_LoadLibraryA(uint64_t n) { return w32_LoadLibraryA(n); }
static uint32_t MS r_timeGetTime(void) { return w32_timeGetTime(); }

static uint32_t MS r_KERNEL32_GetTickCount(void) { return w32_GetTickCount(); }
typedef struct { const char *dll, *name; void *fn; } bind_t;
#define K "KERNEL32"
#define RT "api-ms-win-crt-runtime-l1-1-0"
static const bind_t BIND[] = {
    { K, "VirtualAlloc", r_VirtualAlloc }, { K, "VirtualFree", r_VirtualFree }, { K, "VirtualQuery", r_VirtualQuery },
    { K, "GetSystemInfo", r_GetSystemInfo }, { K, "IsProcessorFeaturePresent", r_IsProcessorFeaturePresent },
    { K, "GetCurrentProcess", r_GetCurrentProcess }, { K, "GetCurrentThreadId", r_GetCurrentThreadId },
    { K, "InitializeCriticalSection", r_InitializeCriticalSection }, { K, "EnterCriticalSection", r_EnterCriticalSection },
    { K, "LeaveCriticalSection", r_LeaveCriticalSection }, { K, "DeleteCriticalSection", r_DeleteCriticalSection },
    { K, "SetEvent", r_SetEvent }, { K, "ResetEvent", r_ResetEvent }, { K, "WaitForSingleObjectEx", r_WaitForSingleObjectEx },
    { K, "Sleep", r_Sleep }, { K, "GetModuleHandleW", r_GetModuleHandleW }, { K, "GetProcAddress", r_GetProcAddress },
    { K, "InitializeCriticalSectionAndSpinCount", r_InitializeCriticalSectionAndSpinCount },
    { K, "InitializeSListHead", r_InitializeSListHead }, { K, "GetStartupInfoW", r_GetStartupInfoW },
    { K, "IsDebuggerPresent", r_IsDebuggerPresent }, { K, "SetUnhandledExceptionFilter", r_SetUnhandledExceptionFilter },
    { K, "GetSystemTimeAsFileTime", r_GetSystemTimeAsFileTime }, { K, "QueryPerformanceCounter", r_QueryPerformanceCounter },
    { K, "QueryPerformanceFrequency", r_QueryPerformanceFrequency }, { K, "GetCurrentProcessId", r_GetCurrentProcessId },
    { K, "CreateEventW", r_CreateEventW }, { K, "CloseHandle", r_CloseHandle },
    { "VCRUNTIME140", "memcpy", r_memcpy }, { "VCRUNTIME140", "memset", r_memset }, { "VCRUNTIME140", "_purecall", r_purecall },
    { "api-ms-win-crt-heap-l1-1-0", "malloc", r_malloc }, { "api-ms-win-crt-heap-l1-1-0", "free", r_free },
    { "api-ms-win-crt-heap-l1-1-0", "_aligned_malloc", r_aligned_malloc }, { "api-ms-win-crt-heap-l1-1-0", "_aligned_free", r_aligned_free },
    { "api-ms-win-crt-math-l1-1-0", "ceilf", r_ceilf }, { "api-ms-win-crt-math-l1-1-0", "__setusermatherr", r_setusermatherr },
    { RT, "_crt_atexit", r_crt_atexit }, { RT, "_register_onexit_function", r_register_onexit_function }, { RT, "abort", r_abort },
    { RT, "_set_app_type", r_set_app_type }, { RT, "_configure_wide_argv", r_configure_wide_argv },
    { RT, "_initialize_wide_environment", r_initialize_wide_environment }, { RT, "_initialize_onexit_table", r_initialize_onexit_table },
    { RT, "_initterm", r_initterm }, { RT, "_initterm_e", r_initterm_e },
    { RT, "_register_thread_local_exe_atexit_callback", r_register_tls_atexit },
    { RT, "_get_wide_winmain_command_line", r_get_wide_winmain_command_line },
    { RT, "_cexit", r_cexit }, { RT, "_exit", r__exit }, { RT, "exit", r_exit },
    { "api-ms-win-crt-locale-l1-1-0", "_configthreadlocale", r_configthreadlocale },
    { "api-ms-win-crt-stdio-l1-1-0", "__acrt_iob_func", r_acrt_iob_func }, { "api-ms-win-crt-stdio-l1-1-0", "__stdio_common_vfprintf", r_vfprintf },
    { "api-ms-win-crt-stdio-l1-1-0", "__stdio_common_vsprintf", r_vsprintf },
    { "VCRUNTIME140", "memmove", r_memmove }, { "VCRUNTIME140", "memchr", r_memchr }, { "VCRUNTIME140", "memcmp", r_memcmp },
    { "VCRUNTIME140", "strchr", r_strchr }, { "VCRUNTIME140", "strrchr", r_strrchr }, { "VCRUNTIME140", "strstr", r_strstr },
    { "api-ms-win-crt-string-l1-1-0", "strncmp", r_strncmp }, { "api-ms-win-crt-string-l1-1-0", "strncpy", r_strncpy },
    { "api-ms-win-crt-heap-l1-1-0", "_set_new_mode", r_set_new_mode }, { "api-ms-win-crt-math-l1-1-0", "fmodf", r_fmodf },
    { "api-ms-win-crt-math-l1-1-0", "lrintf", r_lrintf }, { RT, "terminate", r_terminate }, { K, "TerminateProcess", r_TerminateProcess },
    { "MSVCP140", "?_Xlength_error@std@@YAXPEBD@Z", r_Xlength_error }, { "MSVCP140", "?_Xout_of_range@std@@YAXPEBD@Z", r_Xout_of_range },
    { "WINMM", "timeGetTime", r_timeGetTime }, { K, "LoadLibraryA", r_LoadLibraryA },
    { "KERNEL32", "GetTickCount", r_KERNEL32_GetTickCount },
    { "api-ms-win-crt-stdio-l1-1-0", "__p__commode", r_p_commode }, { "api-ms-win-crt-stdio-l1-1-0", "_set_fmode", r_set_fmode },
};
static void *const DYN_FN[W32_NDYN] = { r_WakeAllConditionVariable, r_SleepConditionVariableCS, r_InitializeCriticalSectionAndSpinCount };

/*
 * Trampolin di alamat yang sama dengan sentinel rekompilasi (W32_IAT_BASE/W32_DYN_BASE + 16k), sehingga
 * pointer impor yang disimpan game identik di kedua sisi. Slot k: "mov eax,k ; jmp [stub]" atau "ud2" jika
 * belum diimplementasikan. Stub host mencatat rsp guest, pindah ke stack host (impor tidak boleh menimpa
 * stack guest di bawah rsp-nya sendiri ketika impor memanggil balik guest), menyalin 8 argumen stack, lalu
 * memanggil fungsi host ms_abi dan kembali ke guest.
 */
uint64_t g_guest_rsp, g_host_sp;
/* Register non-volatil guest saat masuk impor (rbx rbp rsi rdi r12-r15, xmm6-15): dipulihkan saat impor
   memanggil balik guest, sehingga guest melihat nilai yang sama dengan hasil rekompilasi (bukan nilai host). */
uint64_t g_gregs[8]; uint8_t g_gxmm[160] __attribute__((aligned(16)));
uint64_t g_frames[1024], g_depth;
static char g_iat_names[8192][96];
static int g_niat;
void *g_iat_fn[8192], *g_dyn_fn[W32_NDYN];
void tramp_iat(void), tramp_dyn(void);
#define TRAMP(name, table) \
    ".text\n.globl " name "\n" name ":\n" \
    "  mov [rip+g_gregs], rbx\n  mov [rip+g_gregs+8], rbp\n  mov [rip+g_gregs+16], rsi\n  mov [rip+g_gregs+24], rdi\n" \
    "  mov [rip+g_gregs+32], r12\n  mov [rip+g_gregs+40], r13\n  mov [rip+g_gregs+48], r14\n  mov [rip+g_gregs+56], r15\n" \
    "  movdqu [rip+g_gxmm], xmm6\n  movdqu [rip+g_gxmm+16], xmm7\n  movdqu [rip+g_gxmm+32], xmm8\n  movdqu [rip+g_gxmm+48], xmm9\n" \
    "  movdqu [rip+g_gxmm+64], xmm10\n  movdqu [rip+g_gxmm+80], xmm11\n  movdqu [rip+g_gxmm+96], xmm12\n" \
    "  movdqu [rip+g_gxmm+112], xmm13\n  movdqu [rip+g_gxmm+128], xmm14\n  movdqu [rip+g_gxmm+144], xmm15\n" \
    "  mov r11, rsp\n  mov [rip+g_guest_rsp], rsp\n  mov rsp, [rip+g_host_sp]\n  sub rsp, 0x70\n  mov [rsp+0x60], r11\n" \
    "  mov r10, [r11+0x28]\n mov [rsp+0x20], r10\n  mov r10, [r11+0x30]\n mov [rsp+0x28], r10\n" \
    "  mov r10, [r11+0x38]\n mov [rsp+0x30], r10\n  mov r10, [r11+0x40]\n mov [rsp+0x38], r10\n" \
    "  mov r10, [r11+0x48]\n mov [rsp+0x40], r10\n  mov r10, [r11+0x50]\n mov [rsp+0x48], r10\n" \
    "  mov r10, [r11+0x58]\n mov [rsp+0x50], r10\n  mov r10, [r11+0x60]\n mov [rsp+0x58], r10\n" \
    "  lea r10, [rip+" table "]\n  call [r10+rax*8]\n  mov rsp, [rsp+0x60]\n" \
    "  movabs rcx, 0xBADC0FFEE0DDF00D\n  mov rdx, rcx\n  mov r8, rcx\n  mov r9, rcx\n  mov r10, rcx\n  mov r11, rcx\n" \
    "  pxor xmm1, xmm1\n  pxor xmm2, xmm2\n  pxor xmm3, xmm3\n  pxor xmm4, xmm4\n  pxor xmm5, xmm5\n  ret\n"
__asm__(TRAMP("tramp_iat", "g_iat_fn") TRAMP("tramp_dyn", "g_dyn_fn"));

static void build_tramp(uint64_t base, int n, void *const *fns, void (*stub)(void)) {
    size_t q = ((size_t)n * W32_STEP + 15) & ~(size_t)15, sz = (q + 8 + 4095) & ~(size_t)4095;
    uint8_t *p = mmap((void *)(uintptr_t)base, sz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p != (void *)(uintptr_t)base) { perror("mmap trampolin"); _exit(2); }
    uint64_t a = (uint64_t)(uintptr_t)stub; memcpy(p + q, &a, 8);
    for (int k = 0; k < n; k++) {
        uint8_t *t = p + (size_t)k * W32_STEP;
        if (!fns[k]) { t[0] = 0x0F; t[1] = 0x0B; continue; }
        t[0] = 0xB8; memcpy(t + 1, &k, 4);
        int32_t rel = (int32_t)((int64_t)q - (int64_t)((size_t)k * W32_STEP + 11)); t[5] = 0xFF; t[6] = 0x25; memcpy(t + 7, &rel, 4);
    }
    mprotect(p, sz, PROT_READ | PROT_EXEC);
}

/* cpuid/xgetbv/rdtsc di .text diganti int3 agar profil CPU virtual yang sama dipakai (bukan CPU host). */
typedef struct { uint64_t va; int kind, len; } site_t;
static site_t g_sites[256]; static int g_nsites;
static void on_sig(int sig, siginfo_t *si, void *uc_) {
    ucontext_t *uc = uc_; greg_t *g = uc->uc_mcontext.gregs;
    uint64_t rip = (uint64_t)g[REG_RIP];
    if (sig == SIGTRAP)
        for (int i = 0; i < g_nsites; i++)
            if (g_sites[i].va + 1 == rip) {
                if (g_sites[i].kind == 0) {
                    uint32_t o[4]; w32_cpuid((uint32_t)g[REG_RAX], (uint32_t)g[REG_RCX], o);
                    g[REG_RAX] = o[0]; g[REG_RBX] = o[1]; g[REG_RCX] = o[2]; g[REG_RDX] = o[3];
                    g[REG_RIP] = (greg_t)(g_sites[i].va + 2); return;
                }
                fprintf(stderr, "TRAP: %s di 0x%llx\n", g_sites[i].kind == 1 ? "xgetbv: #UD (profil CPU virtual tidak mengiklankan OSXSAVE)" :
                        "rdtsc: pencacah waktu CPU belum dimodelkan", (unsigned long long)g_sites[i].va);
                _exit(3);
            }
    if (sig == SIGILL && rip >= W32_IAT_BASE && rip < W32_IAT_BASE + W32_STEP * (uint64_t)g_niat && (rip - W32_IAT_BASE) % W32_STEP == 0) {
        uint64_t ret = *(uint64_t *)(uintptr_t)g[REG_RSP];
        fprintf(stderr, "TRAP: impor %s belum diimplementasikan (alamat kembali 0x%llx)\n", g_iat_names[(rip - W32_IAT_BASE) / W32_STEP], (unsigned long long)ret);
        _exit(3);
    }
    Dl_info di; const char *fn = "?";
    if (dladdr((void *)(uintptr_t)rip, &di) && di.dli_sname) fn = di.dli_sname;
    fprintf(stderr, "TRAP: sinyal %d di rip=0x%llx (%s) alamat=0x%llx rsp=0x%llx\n", sig, (unsigned long long)rip, fn,
            (unsigned long long)(uintptr_t)si->si_addr, (unsigned long long)g[REG_RSP]);
    _exit(3);
}
static int slot_cmp(const void *a, const void *b) { uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b; return x < y ? -1 : x > y; }

/* Isi IAT image di base: slot ke-k (urut alamat) = W32_IAT_BASE + 16k. Kembalikan jumlah slot. */
int w32_ref_bind(uint64_t base, const uint8_t *(*rva2p)(uint32_t), uint32_t imp_rva) {
    struct sigaction sa; memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_sig; sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    static uint8_t altstack[65536]; stack_t ss = { altstack, 0, sizeof altstack }; sigaltstack(&ss, NULL);
    sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL); sigaction(SIGFPE, &sa, NULL); sigaction(SIGILL, &sa, NULL); sigaction(SIGTRAP, &sa, NULL);
    static uint64_t ent[8192][2]; static char nm_[8192][96]; int n = 0;
    for (const uint8_t *d = rva2p(imp_rva); *(const uint32_t *)(d + 12); d += 20) {
        char dl[64]; snprintf(dl, sizeof dl, "%s", (const char *)rva2p(*(const uint32_t *)(d + 12))); char *dot = strrchr(dl, '.'); if (dot) *dot = 0;
        const uint8_t *ilt = rva2p(*(const uint32_t *)d); uint32_t iat = *(const uint32_t *)(d + 16);
        for (int k = 0; *(const uint64_t *)(ilt + 8 * k); k++) {
            uint64_t e = *(const uint64_t *)(ilt + 8 * k);
            const char *nm = (e >> 63) ? "#ordinal" : (const char *)rva2p((uint32_t)e + 2);
            void *fn = NULL;
            for (size_t b = 0; b < sizeof BIND / sizeof *BIND; b++)
                if (strcasecmp(BIND[b].dll, dl) == 0 && strcmp(BIND[b].name, nm) == 0) fn = BIND[b].fn;
            ent[n][0] = base + iat + 8ull * (uint64_t)k; ent[n][1] = (uint64_t)(uintptr_t)fn;
            snprintf(nm_[n], sizeof nm_[0], "%s!%s", dl, nm); ent[n][1] |= 0; n++;
        }
    }
    /* urutkan berdasar alamat slot, bawa nama */
    static uint64_t idx[8192][3];
    for (int i = 0; i < n; i++) { idx[i][0] = ent[i][0]; idx[i][1] = ent[i][1]; idx[i][2] = (uint64_t)i; }
    qsort(idx, (size_t)n, sizeof idx[0], slot_cmp);
    for (int i = 0; i < n; i++) {
        g_iat_fn[i] = (void *)(uintptr_t)idx[i][1];
        snprintf(g_iat_names[i], sizeof g_iat_names[0], "%s", nm_[idx[i][2]]);
        *(uint64_t *)(uintptr_t)idx[i][0] = W32_IAT_BASE + W32_STEP * (uint64_t)i;
    }
    g_niat = n;
    memcpy(g_dyn_fn, DYN_FN, sizeof g_dyn_fn);
    {   /* alamat kembali panggilan guest dari impor = RECOMP_RET_SENTINEL (0xDEADC0DE), sama dengan rekompilasi */
        extern void guest_ret(void);
        uint8_t *rp = mmap((void *)0xDEADC000ul, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
        if (rp != (void *)0xDEADC000ul) { perror("mmap sentinel kembali"); _exit(2); }
        uint8_t *t = rp + 0xDE; t[0] = 0xFF; t[1] = 0x25; memset(t + 2, 0, 4); uint64_t a = (uint64_t)(uintptr_t)guest_ret; memcpy(t + 6, &a, 8);
        mprotect(rp, 4096, PROT_READ | PROT_EXEC);
    }
    build_tramp(W32_IAT_BASE, n, g_iat_fn, tramp_iat);
    build_tramp(W32_DYN_BASE, W32_NDYN, g_dyn_fn, tramp_dyn);
    return n;
}

/* Ganti cpuid (0F A2), xgetbv (0F 01 D0), rdtsc (0F 31) di lokasi yang diberikan dengan int3. .text harus writable. */
int w32_ref_patch_cpu(const uint64_t *va, int n) {
    for (int i = 0; i < n && g_nsites < 256; i++) {
        uint8_t *p = (uint8_t *)(uintptr_t)va[i]; int kind, len;
        if (p[0] == 0x0F && p[1] == 0xA2) { kind = 0; len = 2; }
        else if (p[0] == 0x0F && p[1] == 0x01 && p[2] == 0xD0) { kind = 1; len = 3; }
        else if (p[0] == 0x0F && p[1] == 0x31) { kind = 2; len = 2; }
        else return -1;
        g_sites[g_nsites++] = (site_t){ va[i], kind, len };
        p[0] = 0xCC; memset(p + 1, 0x90, (size_t)len - 1);
    }
    return 0;
}

/* Panggil guest dari impor: rsp = rsp guest saat masuk impor - 0x28, call fn. (asm: SysV -> ABI Windows) */
uint64_t guest_call_asm(uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t sp);
__asm__(".text\n.globl guest_call_asm\nguest_call_asm:\n"
        "  push rbp\n  push rbx\n  push r12\n  push r13\n  push r14\n  push r15\n"
        "  mov rbx, [rip+g_host_sp]\n  push rbx\n  lea r12, [rsp-256]\n  and r12, -16\n  mov [rip+g_host_sp], r12\n"
        "  mov r10, [rip+g_depth]\n  lea r11, [rip+g_frames]\n  mov [r11+r10*8], rsp\n  inc r10\n  mov [rip+g_depth], r10\n"
        "  mov rax, rdi\n  mov r10, r9\n  mov r9, r8\n  mov r8, rcx\n  mov rcx, rsi\n"
        "  lea r11, [rip+g_gregs]\n  mov rbx, [r11]\n  mov rbp, [r11+8]\n  mov rsi, [r11+16]\n  mov rdi, [r11+24]\n"
        "  mov r12, [r11+32]\n  mov r13, [r11+40]\n  mov r14, [r11+48]\n  mov r15, [r11+56]\n"
        "  lea r11, [rip+g_gxmm]\n  movdqu xmm6, [r11]\n  movdqu xmm7, [r11+16]\n  movdqu xmm8, [r11+32]\n  movdqu xmm9, [r11+48]\n"
        "  movdqu xmm10, [r11+64]\n  movdqu xmm11, [r11+80]\n  movdqu xmm12, [r11+96]\n  movdqu xmm13, [r11+112]\n"
        "  movdqu xmm14, [r11+128]\n  movdqu xmm15, [r11+144]\n"
        "  mov rsp, r10\n  sub rsp, 0x28\n  mov r11, 0xDEADC0DE\n  push r11\n  jmp rax\n"
        ".globl guest_ret\nguest_ret:\n"
        "  mov r10, [rip+g_depth]\n  dec r10\n  mov [rip+g_depth], r10\n  lea r11, [rip+g_frames]\n  mov rsp, [r11+r10*8]\n"
        "  pop rbx\n  mov [rip+g_host_sp], rbx\n"
        "  pop r15\n  pop r14\n  pop r13\n  pop r12\n  pop rbx\n  pop rbp\n  ret\n");
static uint64_t m_call(uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    uint64_t saved = g_guest_rsp, gr[8]; uint8_t gx[160];
    memcpy(gr, g_gregs, sizeof gr); memcpy(gx, g_gxmm, sizeof gx);
    if (g_depth >= 1024) { fprintf(stderr, "TRAP: panggilan guest bersarang > 1024\n"); _exit(3); }
    uint64_t r = guest_call_asm(fn, a0, a1, a2, a3, g_guest_rsp);
    g_guest_rsp = saved; memcpy(g_gregs, gr, sizeof gr); memcpy(g_gxmm, gx, sizeof gx);
    return r;
}
void w32_ref_stop(const char *why);
static void m_stop(const char *why) { w32_ref_stop(why); _exit(0); }

static void m_rd(uint64_t va, void *p, size_t n) { memcpy(p, (void *)(uintptr_t)va, n); }
static void m_wr(uint64_t va, const void *p, size_t n) { memcpy((void *)(uintptr_t)va, p, n); }
static int m_commit(uint64_t va, uint64_t n) { return mprotect((void *)(uintptr_t)va, n, PROT_READ | PROT_WRITE); }
static void m_fatal(const char *msg) { fprintf(stderr, "TRAP: impor: %s\n", msg); _exit(3); }
int w32_ref_init(const w32_config_t *cfg, uint64_t guest_sp) {
    static w32_mem_t m = { m_rd, m_wr, m_commit, m_fatal, m_call, m_stop };
    void *p = mmap((void *)(uintptr_t)W32_ARENA_BASE, W32_ARENA_SIZE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
    if (p != (void *)(uintptr_t)W32_ARENA_BASE) return -1;
    g_guest_rsp = guest_sp;
    w32_init(&m, cfg);
    return 0;
}
