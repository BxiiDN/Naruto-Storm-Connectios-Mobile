/*
 * Lapisan impor Win32/CRT bersama untuk hasil rekompilasi (ARM64/host) DAN eksekusi x86-64 asli (referensi).
 * Logika sama di kedua sisi; hanya akses memori yang berbeda (lewat w32_mem_t).
 * Aturan: implementasi nyata dan deterministik. Parameter/kasus yang belum dimodelkan -> w32_fatal()
 * dengan nama impor dan nilainya. Tidak ada nilai "berhasil" karangan.
 */
#ifndef W32_H
#define W32_H
#include <stdint.h>
#include <stddef.h>

typedef struct {
    void (*rd)(uint64_t va, void *p, size_t n);
    void (*wr)(uint64_t va, const void *p, size_t n);
    int (*commit)(uint64_t va, uint64_t n);        /* jadikan halaman [va, va+n) RW (isi nol) */
    void (*fatal)(const char *msg);                 /* tidak boleh kembali */
    /* panggil fungsi guest (ABI Windows x64) dari dalam impor; kembalikan rax */
    uint64_t (*call)(uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3);
    /* titik pemeriksaan dari dalam impor (mis. batas _initterm); tidak boleh kembali */
    void (*stop)(const char *why);
} w32_mem_t;

/* Konfigurasi yang terlihat oleh game; nilai tetap agar referensi & rekompilasi identik. */
typedef struct {
    uint32_t ncpu;              /* GetSystemInfo.dwNumberOfProcessors */
    uint32_t thread_id;         /* GetCurrentThreadId */
    uint32_t process_id;        /* GetCurrentProcessId */
    int64_t initterm_limit;     /* _initterm: jumlah initializer yang dijalankan sebelum titik pemeriksaan; <0 = semua */
} w32_config_t;

#define W32_ARENA_BASE 0x200000000ull      /* VirtualAlloc(0, ...) */
#define W32_ARENA_SIZE 0x200000000ull      /* 8 GiB, lolos uji reservasi di Pad 6 */
#define W32_IOB_BASE   0x3FFF0000ull       /* FILE* palsu untuk stdin/stdout/stderr (tidak dipetakan) */
/* Pointer fungsi impor yang terlihat guest. Identik di referensi & rekompilasi agar state memori sama:
   slot IAT ke-k (urut alamat slot) = W32_IAT_BASE + 16k; hasil GetProcAddress ke-k = W32_DYN_BASE + 16k. */
#define W32_IAT_BASE   0x7FFE00000000ull
#define W32_DYN_BASE   0x7FFF00000000ull
#define W32_STEP       16
enum { W32_DYN_WakeAllConditionVariable, W32_DYN_SleepConditionVariableCS, W32_DYN_InitializeCriticalSectionAndSpinCount, W32_NDYN };
extern const char *const W32_DYN_NAMES[W32_NDYN];
/* Modul yang dikenal GetModuleHandleW (pseudo-handle; tidak ada image yang dipetakan di sana). */
#define W32_HMOD_KERNEL32 0x7FFD00000000ull
#define W32_HMOD_SYNCH    0x7FFD00100000ull

/* Status pemanggilan terakhir yang selesai (untuk laporan titik pemeriksaan). */
typedef struct { uint64_t initterm_done, initterm_last, initterm_next; int in_xc; } w32_progress_t;
extern w32_progress_t w32_progress;

/* Profil CPU virtual: hanya fitur yang benar-benar diimplementasikan lifter (baseline x86-64, SSE2). */
void w32_cpuid(uint32_t leaf, uint32_t sub, uint32_t out[4]);
/* Loader: panggil callback TLS (DLL_PROCESS_ATTACH) seperti ntdll sebelum entry point. */
void w32_loader_tls_attach(uint64_t image_base, const uint64_t *callbacks, int n);
uint64_t w32_guest_call(uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3);

void w32_init(const w32_mem_t *m, const w32_config_t *cfg);
/* Daftar rentang yang di-commit (untuk perbandingan state). Kembalikan jumlah. */
int w32_committed(uint64_t *va, uint64_t *len, int max);

uint64_t w32_VirtualAlloc(uint64_t addr, uint64_t size, uint32_t type, uint32_t prot);
uint32_t w32_VirtualFree(uint64_t addr, uint64_t size, uint32_t type);
uint64_t w32_VirtualQuery(uint64_t addr, uint64_t mbi, uint64_t len);
void w32_GetSystemInfo(uint64_t si);
uint32_t w32_IsProcessorFeaturePresent(uint32_t f);
uint64_t w32_GetCurrentProcess(void);
uint32_t w32_GetCurrentThreadId(void);
void w32_InitializeCriticalSection(uint64_t cs);
void w32_EnterCriticalSection(uint64_t cs);
void w32_LeaveCriticalSection(uint64_t cs);
void w32_DeleteCriticalSection(uint64_t cs);
uint32_t w32_SetEvent(uint64_t h);
uint32_t w32_ResetEvent(uint64_t h);
uint32_t w32_WaitForSingleObjectEx(uint64_t h, uint32_t ms, uint32_t alertable);
void w32_Sleep(uint32_t ms);
uint64_t w32_malloc(uint64_t n);
void w32_free(uint64_t p);
uint64_t w32_aligned_malloc(uint64_t n, uint64_t align);
void w32_aligned_free(uint64_t p);
uint64_t w32_acrt_iob_func(uint32_t i);
int32_t w32_stdio_common_vfprintf(uint64_t opts, uint64_t file, uint64_t fmt, uint64_t locale, uint64_t va);
int32_t w32_crt_atexit(uint64_t fn);
int32_t w32_register_onexit_function(uint64_t table, uint64_t fn);
uint32_t w32_ceilf(uint32_t x);
/* startup CRT */
uint64_t w32_GetModuleHandleW(uint64_t name);
uint64_t w32_GetProcAddress(uint64_t h, uint64_t name);
uint32_t w32_InitializeCriticalSectionAndSpinCount(uint64_t cs, uint32_t spin);
void w32_InitializeSListHead(uint64_t h);
void w32_GetStartupInfoW(uint64_t si);
uint32_t w32_IsDebuggerPresent(void);
uint64_t w32_SetUnhandledExceptionFilter(uint64_t f);
void w32_GetSystemTimeAsFileTime(uint64_t ft);
uint32_t w32_QueryPerformanceCounter(uint64_t p);
uint32_t w32_QueryPerformanceFrequency(uint64_t p);
uint32_t w32_GetCurrentProcessId(void);
uint64_t w32_CreateEventW(uint64_t a, uint32_t manual, uint32_t init, uint64_t name);
uint32_t w32_CloseHandle(uint64_t h);
void w32_set_app_type(uint32_t t);
int32_t w32_configthreadlocale(int32_t m);
void w32_setusermatherr(uint64_t f);
int32_t w32_configure_wide_argv(uint32_t mode);
int32_t w32_initialize_wide_environment(void);
int32_t w32_initialize_onexit_table(uint64_t t);
void w32_initterm(uint64_t a, uint64_t z);
int32_t w32_initterm_e(uint64_t a, uint64_t z);
void w32_register_thread_local_exe_atexit_callback(uint64_t f);
uint64_t w32_get_wide_winmain_command_line(void);
uint64_t w32_p_commode(void);
int32_t w32_set_fmode(int32_t m);
_Noreturn void w32_exit(const char *which, int32_t code);
int32_t w32_stdio_common_vsprintf(uint64_t opts, uint64_t buf, uint64_t cnt, uint64_t fmt, uint64_t locale, uint64_t va);
uint64_t w32_memmove(uint64_t d, uint64_t s, uint64_t n);
uint64_t w32_memchr(uint64_t p, uint32_t c, uint64_t n);
int32_t w32_memcmp(uint64_t a, uint64_t b, uint64_t n);
uint64_t w32_strchr(uint64_t p, uint32_t c);
uint64_t w32_strrchr(uint64_t p, uint32_t c);
uint64_t w32_strstr(uint64_t h, uint64_t n);
int32_t w32_strncmp(uint64_t a, uint64_t b, uint64_t n);
uint64_t w32_strncpy(uint64_t d, uint64_t s, uint64_t n);
int32_t w32_set_new_mode(int32_t m);
uint32_t w32_fmodf(uint32_t x, uint32_t y);
int32_t w32_lrintf(uint32_t x);
uint32_t w32_timeGetTime(void);
uint32_t w32_GetTickCount(void);
uint64_t w32_LoadLibraryA(uint64_t name);
/* fungsi dinamis (hasil GetProcAddress) */
void w32_WakeAllConditionVariable(uint64_t cv);
uint32_t w32_SleepConditionVariableCS(uint64_t cv, uint64_t cs, uint32_t ms);
#endif
