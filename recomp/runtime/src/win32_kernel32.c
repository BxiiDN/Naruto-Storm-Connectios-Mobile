/*
 * Implementasi Win32 milik runtime NarutoStorm CM (bukan Wine): hanya subset yang dibutuhkan,
 * ditulis langsung di atas POSIX/Android. Setiap fungsi membaca argumen ABI Windows x64 dari
 * nscm_ctx dan menulis hasil ke RAX. Fungsi yang belum ada tetap terdaftar sebagai import
 * "belum diimplementasikan" dan dilaporkan saat dipanggil — tidak pernah dipalsukan.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "rt_internal.h"

/* ---------------------------------------------------------------- error */

static __thread uint32_t last_error;
#define ERROR_SUCCESS 0
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_PATH_NOT_FOUND 3
#define ERROR_ACCESS_DENIED 5
#define ERROR_INVALID_HANDLE 6
#define ERROR_NOT_ENOUGH_MEMORY 8
#define ERROR_HANDLE_EOF 38
#define ERROR_FILE_EXISTS 80
#define ERROR_INVALID_PARAMETER 87
#define ERROR_INSUFFICIENT_BUFFER 122
#define ERROR_ALREADY_EXISTS 183
#define ERROR_ENVVAR_NOT_FOUND 203
#define INVALID_HANDLE ((uint64_t)-1)

static uint32_t err_from_errno(int e) {
    switch (e) {
    case ENOENT: return ERROR_FILE_NOT_FOUND;
    case ENOTDIR: return ERROR_PATH_NOT_FOUND;
    case EACCES: case EPERM: case EROFS: return ERROR_ACCESS_DENIED;
    case EEXIST: return ERROR_FILE_EXISTS;
    case ENOMEM: return ERROR_NOT_ENOUGH_MEMORY;
    default: return ERROR_INVALID_PARAMETER;
    }
}

static void k32_GetLastError(nscm_ctx* c) { NSCM_RET(c, last_error); }
static void k32_SetLastError(nscm_ctx* c) { last_error = (uint32_t)NSCM_ARG1(c); }

/* -------------------------------------------------------------- strings */

/* UTF-16LE guest → UTF-8 host. */
static void w2u(uint64_t ws, char* out, size_t outlen) {
    size_t o = 0;
    for (uint64_t p = ws; p && o + 4 < outlen; p += 2) {
        uint32_t ch = nscm_rd16(p);
        if (!ch) break;
        if (ch >= 0xD800 && ch < 0xDC00) {
            uint32_t lo = nscm_rd16(p + 2);
            if (lo >= 0xDC00 && lo < 0xE000) { ch = 0x10000 + ((ch - 0xD800) << 10) + (lo - 0xDC00); p += 2; }
        }
        if (ch < 0x80) out[o++] = (char)ch;
        else if (ch < 0x800) { out[o++] = (char)(0xC0 | (ch >> 6)); out[o++] = (char)(0x80 | (ch & 0x3F)); }
        else if (ch < 0x10000) { out[o++] = (char)(0xE0 | (ch >> 12)); out[o++] = (char)(0x80 | ((ch >> 6) & 0x3F)); out[o++] = (char)(0x80 | (ch & 0x3F)); }
        else { out[o++] = (char)(0xF0 | (ch >> 18)); out[o++] = (char)(0x80 | ((ch >> 12) & 0x3F)); out[o++] = (char)(0x80 | ((ch >> 6) & 0x3F)); out[o++] = (char)(0x80 | (ch & 0x3F)); }
    }
    out[o] = 0;
}
/* UTF-8 → UTF-16 ke buffer guest; mengembalikan jumlah unit (tanpa NUL). */
static size_t u2w(const char* s, uint64_t out, size_t maxUnits) {
    size_t n = 0;
    const unsigned char* p = (const unsigned char*)s;
    while (*p) {
        uint32_t ch;
        if (*p < 0x80) ch = *p++;
        else if ((*p & 0xE0) == 0xC0 && p[1]) { ch = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F); p += 2; }
        else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) { ch = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); p += 3; }
        else if (p[1] && p[2] && p[3]) { ch = ((p[0] & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F); p += 4; }
        else break;
        if (ch >= 0x10000) {
            ch -= 0x10000;
            if (out && n + 2 <= maxUnits) { nscm_wr16(out + n * 2, 0xD800 + (ch >> 10)); nscm_wr16(out + n * 2 + 2, 0xDC00 + (ch & 0x3FF)); }
            n += 2;
        } else {
            if (out && n + 1 <= maxUnits) nscm_wr16(out + n * 2, ch);
            n++;
        }
    }
    return n;
}

/* --------------------------------------------------------------- handles */

#define H_STDIN 0x10
#define H_STDOUT 0x14
#define H_STDERR 0x18
#define H_BASE 0x1000
#define MAX_HANDLES 1024
typedef struct { int fd; int used; } k32_file;
static k32_file files[MAX_HANDLES];

static uint64_t handle_new(int fd) {
    for (int i = 0; i < MAX_HANDLES; i++) if (!files[i].used) { files[i] = (k32_file){fd, 1}; return H_BASE + (uint64_t)i * 4; }
    return INVALID_HANDLE;
}
static k32_file* handle_get(uint64_t h) {
    if (h < H_BASE) return NULL;
    uint64_t i = (h - H_BASE) / 4;
    if (i >= MAX_HANDLES || !files[i].used) return NULL;
    return &files[i];
}

static void k32_GetStdHandle(nscm_ctx* c) {
    int32_t which = (int32_t)NSCM_ARG1(c);
    NSCM_RET(c, which == -10 ? H_STDIN : which == -11 ? H_STDOUT : which == -12 ? H_STDERR : INVALID_HANDLE);
}

static void k32_WriteFile(nscm_ctx* c) {
    uint64_t h = NSCM_ARG1(c), buf = NSCM_ARG2(c), written = NSCM_ARG4(c);
    uint32_t n = (uint32_t)NSCM_ARG3(c);
    if (h == H_STDOUT || h == H_STDERR) {
        nscm_console(h == H_STDERR ? 2 : 1, NSCM_P(buf), n);
        if (written) nscm_wr32(written, n);
        NSCM_RET(c, 1); return;
    }
    k32_file* f = handle_get(h);
    if (!f) { last_error = ERROR_INVALID_HANDLE; NSCM_RET(c, 0); return; }
    size_t done = 0;
    while (done < n) {
        ssize_t r = write(f->fd, (const char*)NSCM_P(buf) + done, n - done);
        if (r < 0) { if (errno == EINTR) continue; last_error = err_from_errno(errno); NSCM_RET(c, 0); return; }
        done += (size_t)r;
    }
    if (written) nscm_wr32(written, (uint32_t)done);
    NSCM_RET(c, 1);
}

static void k32_WriteConsoleA(nscm_ctx* c) {
    uint32_t n = (uint32_t)NSCM_ARG3(c);
    nscm_console(NSCM_ARG1(c) == H_STDERR ? 2 : 1, NSCM_P(NSCM_ARG2(c)), n);
    if (NSCM_ARG4(c)) nscm_wr32(NSCM_ARG4(c), n);
    NSCM_RET(c, 1);
}

static void k32_ReadFile(nscm_ctx* c) {
    uint64_t h = NSCM_ARG1(c), buf = NSCM_ARG2(c), readOut = NSCM_ARG4(c);
    uint32_t n = (uint32_t)NSCM_ARG3(c);
    k32_file* f = handle_get(h);
    if (!f) { last_error = ERROR_INVALID_HANDLE; NSCM_RET(c, 0); return; }
    size_t done = 0;
    while (done < n) {
        ssize_t r = read(f->fd, (char*)NSCM_P(buf) + done, n - done);
        if (r < 0) { if (errno == EINTR) continue; last_error = err_from_errno(errno); NSCM_RET(c, 0); return; }
        if (r == 0) break;
        done += (size_t)r;
    }
    if (readOut) nscm_wr32(readOut, (uint32_t)done);
    NSCM_RET(c, 1);
}

static int copy_file(const char* from, const char* to) {
    int in = open(from, O_RDONLY | O_CLOEXEC);
    if (in < 0) return -errno;
    nscm_vfs_mkdirs_for(to);
    int out = open(to, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (out < 0) { int e = -errno; close(in); return e; }
    char buf[65536];
    ssize_t r;
    while ((r = read(in, buf, sizeof buf)) > 0) if (write(out, buf, (size_t)r) != r) { close(in); close(out); return -EIO; }
    close(in); close(out);
    return 0;
}

#define GENERIC_READ 0x80000000u
#define GENERIC_WRITE 0x40000000u

static uint64_t create_file(const char* path, uint32_t access, uint32_t disp) {
    int wantWrite = (access & (GENERIC_WRITE | 0x2 /*FILE_WRITE_DATA*/ | 0x4 /*FILE_APPEND_DATA*/ | 0x10000000 /*GENERIC_ALL*/)) ||
                    disp == 1 || disp == 2 || disp == 5;
    char host[4096];
    int r;
    if (!wantWrite) {
        r = nscm_vfs_resolve(path, 0, host, sizeof host);
        if (r) { last_error = err_from_errno(-r); return INVALID_HANDLE; }
        struct stat st;
        if (stat(host, &st) == 0 && S_ISDIR(st.st_mode)) { last_error = ERROR_ACCESS_DENIED; return INVALID_HANDLE; }
        int fd = open(host, O_RDONLY | O_CLOEXEC);
        if (fd < 0) { last_error = err_from_errno(errno); return INVALID_HANDLE; }
        last_error = ERROR_SUCCESS;
        return handle_new(fd);
    }
    r = nscm_vfs_resolve(path, 1, host, sizeof host);
    if (r) { last_error = err_from_errno(-r); return INVALID_HANDLE; }
    struct stat st;
    int exists = stat(host, &st) == 0;
    /* Copy-on-write: file game yang dibuka untuk ditulis disalin dulu ke area save. */
    if (!exists && (disp == 3 || disp == 4 || disp == 5)) {
        char src[4096];
        if (nscm_vfs_resolve(path, 0, src, sizeof src) == 0 && copy_file(src, host) == 0) exists = 1;
    }
    int flags = O_CLOEXEC | ((access & GENERIC_READ) ? O_RDWR : O_WRONLY);
    switch (disp) {
    case 1: if (exists) { last_error = ERROR_FILE_EXISTS; return INVALID_HANDLE; } flags |= O_CREAT | O_EXCL; break;
    case 2: flags |= O_CREAT | O_TRUNC; break;
    case 3: if (!exists) { last_error = ERROR_FILE_NOT_FOUND; return INVALID_HANDLE; } break;
    case 4: flags |= O_CREAT; break;
    case 5: if (!exists) { last_error = ERROR_FILE_NOT_FOUND; return INVALID_HANDLE; } flags |= O_TRUNC; break;
    default: last_error = ERROR_INVALID_PARAMETER; return INVALID_HANDLE;
    }
    nscm_vfs_mkdirs_for(host);
    int fd = open(host, flags, 0600);
    if (fd < 0) { last_error = err_from_errno(errno); return INVALID_HANDLE; }
    last_error = ((disp == 2 || disp == 4) && exists) ? ERROR_ALREADY_EXISTS : ERROR_SUCCESS;
    return handle_new(fd);
}

static void k32_CreateFileW(nscm_ctx* c) {
    char p[4096]; w2u(NSCM_ARG1(c), p, sizeof p);
    NSCM_RET(c, create_file(p, (uint32_t)NSCM_ARG2(c), (uint32_t)NSCM_ARGN(c, 5)));
}
static void k32_CreateFileA(nscm_ctx* c) {
    NSCM_RET(c, create_file((const char*)NSCM_P(NSCM_ARG1(c)), (uint32_t)NSCM_ARG2(c), (uint32_t)NSCM_ARGN(c, 5)));
}

static void k32_CloseHandle(nscm_ctx* c) {
    uint64_t h = NSCM_ARG1(c);
    k32_file* f = handle_get(h);
    if (f) { close(f->fd); f->used = 0; NSCM_RET(c, 1); return; }
    NSCM_RET(c, h == H_STDOUT || h == H_STDERR || h == H_STDIN);
}

static void k32_SetFilePointerEx(nscm_ctx* c) {
    k32_file* f = handle_get(NSCM_ARG1(c));
    if (!f) { last_error = ERROR_INVALID_HANDLE; NSCM_RET(c, 0); return; }
    off_t pos = lseek(f->fd, (off_t)(int64_t)NSCM_ARG2(c), (int)NSCM_ARG4(c));
    if (pos < 0) { last_error = ERROR_INVALID_PARAMETER; NSCM_RET(c, 0); return; }
    if (NSCM_ARG3(c)) nscm_wr64(NSCM_ARG3(c), (uint64_t)pos);
    NSCM_RET(c, 1);
}
static void k32_SetFilePointer(nscm_ctx* c) {
    k32_file* f = handle_get(NSCM_ARG1(c));
    if (!f) { last_error = ERROR_INVALID_HANDLE; NSCM_RET(c, 0xFFFFFFFFu); return; }
    int64_t dist = (int32_t)NSCM_ARG2(c);
    if (NSCM_ARG3(c)) dist = (int64_t)(((uint64_t)nscm_rd32(NSCM_ARG3(c)) << 32) | (uint32_t)NSCM_ARG2(c));
    off_t pos = lseek(f->fd, (off_t)dist, (int)NSCM_ARG4(c));
    if (pos < 0) { last_error = ERROR_INVALID_PARAMETER; NSCM_RET(c, 0xFFFFFFFFu); return; }
    if (NSCM_ARG3(c)) nscm_wr32(NSCM_ARG3(c), (uint32_t)((uint64_t)pos >> 32));
    last_error = ERROR_SUCCESS;
    NSCM_RET(c, (uint32_t)pos);
}
static void k32_GetFileSizeEx(nscm_ctx* c) {
    k32_file* f = handle_get(NSCM_ARG1(c));
    struct stat st;
    if (!f || fstat(f->fd, &st)) { last_error = ERROR_INVALID_HANDLE; NSCM_RET(c, 0); return; }
    nscm_wr64(NSCM_ARG2(c), (uint64_t)st.st_size);
    NSCM_RET(c, 1);
}
static void k32_GetFileSize(nscm_ctx* c) {
    k32_file* f = handle_get(NSCM_ARG1(c));
    struct stat st;
    if (!f || fstat(f->fd, &st)) { last_error = ERROR_INVALID_HANDLE; NSCM_RET(c, 0xFFFFFFFFu); return; }
    if (NSCM_ARG2(c)) nscm_wr32(NSCM_ARG2(c), (uint32_t)((uint64_t)st.st_size >> 32));
    NSCM_RET(c, (uint32_t)st.st_size);
}

static uint32_t attrs_of(const char* path) {
    char host[4096];
    if (nscm_vfs_resolve(path, 0, host, sizeof host)) { last_error = ERROR_FILE_NOT_FOUND; return 0xFFFFFFFFu; }
    struct stat st;
    if (stat(host, &st)) { last_error = err_from_errno(errno); return 0xFFFFFFFFu; }
    return S_ISDIR(st.st_mode) ? 0x10 : 0x80;
}
static void k32_GetFileAttributesW(nscm_ctx* c) { char p[4096]; w2u(NSCM_ARG1(c), p, sizeof p); NSCM_RET(c, attrs_of(p)); }
static void k32_GetFileAttributesA(nscm_ctx* c) { NSCM_RET(c, attrs_of((const char*)NSCM_P(NSCM_ARG1(c)))); }

static uint64_t mkdir_guest(const char* path) {
    char host[4096];
    int r = nscm_vfs_resolve(path, 1, host, sizeof host);
    if (r) { last_error = err_from_errno(-r); return 0; }
    nscm_vfs_mkdirs_for(host);
    if (mkdir(host, 0700) != 0) { last_error = errno == EEXIST ? ERROR_ALREADY_EXISTS : err_from_errno(errno); return 0; }
    return 1;
}
static void k32_CreateDirectoryW(nscm_ctx* c) { char p[4096]; w2u(NSCM_ARG1(c), p, sizeof p); NSCM_RET(c, mkdir_guest(p)); }
static void k32_CreateDirectoryA(nscm_ctx* c) { NSCM_RET(c, mkdir_guest((const char*)NSCM_P(NSCM_ARG1(c)))); }

static uint64_t delete_guest(const char* path) {
    char host[4096];
    /* Hanya area tulis (save) yang bisa dihapus; file game asli tidak pernah dihapus. */
    int r = nscm_vfs_resolve(path, 1, host, sizeof host);
    if (r || unlink(host) != 0) { last_error = r ? err_from_errno(-r) : err_from_errno(errno); return 0; }
    return 1;
}
static void k32_DeleteFileW(nscm_ctx* c) { char p[4096]; w2u(NSCM_ARG1(c), p, sizeof p); NSCM_RET(c, delete_guest(p)); }
static void k32_DeleteFileA(nscm_ctx* c) { NSCM_RET(c, delete_guest((const char*)NSCM_P(NSCM_ARG1(c)))); }

/* ------------------------------------------------------------------ heap */

#define HEAP_HANDLE 0x5000
#define HEAP_ZERO_MEMORY 0x8

static uint64_t heap_alloc(uint64_t size, int zero) {
    uint8_t* p = zero ? calloc(1, size + 16) : malloc(size + 16);
    if (!p) return 0;
    memcpy(p, &size, 8);
    return (uint64_t)(uintptr_t)(p + 16);
}
static uint64_t heap_size(uint64_t p) { uint64_t s; memcpy(&s, (uint8_t*)NSCM_P(p) - 16, 8); return s; }
static void heap_free(uint64_t p) { if (p) free((uint8_t*)NSCM_P(p) - 16); }

static void k32_GetProcessHeap(nscm_ctx* c) { NSCM_RET(c, HEAP_HANDLE); }
static void k32_HeapAlloc(nscm_ctx* c) {
    uint64_t r = heap_alloc(NSCM_ARG3(c), (NSCM_ARG2(c) & HEAP_ZERO_MEMORY) != 0);
    if (!r) last_error = ERROR_NOT_ENOUGH_MEMORY;
    NSCM_RET(c, r);
}
static void k32_HeapFree(nscm_ctx* c) { heap_free(NSCM_ARG3(c)); NSCM_RET(c, 1); }
static void k32_HeapSize(nscm_ctx* c) { NSCM_RET(c, NSCM_ARG3(c) ? heap_size(NSCM_ARG3(c)) : (uint64_t)-1); }
static void k32_HeapReAlloc(nscm_ctx* c) {
    uint64_t old = NSCM_ARG3(c), size = NSCM_ARG4(c);
    uint64_t oldSize = old ? heap_size(old) : 0;
    uint64_t n = heap_alloc(size, (NSCM_ARG2(c) & HEAP_ZERO_MEMORY) != 0);
    if (!n) { last_error = ERROR_NOT_ENOUGH_MEMORY; NSCM_RET(c, 0); return; }
    if (old) { memcpy(NSCM_P(n), NSCM_P(old), oldSize < size ? oldSize : size); heap_free(old); }
    NSCM_RET(c, n);
}

typedef struct vregion { uint64_t base, size; struct vregion* next; } vregion;
static vregion* vregions;
static void k32_VirtualAlloc(nscm_ctx* c) {
    uint64_t addr = NSCM_ARG1(c), size = NSCM_ARG2(c);
    if (addr) {  /* commit di region yang sudah ada */
        for (vregion* v = vregions; v; v = v->next) if (addr >= v->base && addr < v->base + v->size) { NSCM_RET(c, addr); return; }
    }
    size = (size + 0xFFFF) & ~0xFFFFull;
    void* p = mmap(addr ? NSCM_P(addr) : NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) { last_error = ERROR_NOT_ENOUGH_MEMORY; NSCM_RET(c, 0); return; }
    vregion* v = malloc(sizeof *v);
    *v = (vregion){(uint64_t)(uintptr_t)p, size, vregions};
    vregions = v;
    NSCM_RET(c, (uint64_t)(uintptr_t)p);
}
static void k32_VirtualFree(nscm_ctx* c) {
    uint64_t addr = NSCM_ARG1(c);
    uint32_t type = (uint32_t)NSCM_ARG3(c);
    if (type & 0x8000) {  /* MEM_RELEASE */
        for (vregion** pp = &vregions; *pp; pp = &(*pp)->next) {
            if ((*pp)->base == addr) { vregion* v = *pp; munmap(NSCM_P(v->base), v->size); *pp = v->next; free(v); NSCM_RET(c, 1); return; }
        }
        last_error = ERROR_INVALID_PARAMETER; NSCM_RET(c, 0); return;
    }
    NSCM_RET(c, 1);  /* MEM_DECOMMIT: memori tetap dipetakan */
}

/* ---------------------------------------------------------- process/time */

static void k32_ExitProcess(nscm_ctx* c) { nscm_exit((int)(uint32_t)NSCM_ARG1(c)); }
static void k32_GetCurrentProcess(nscm_ctx* c) { NSCM_RET(c, (uint64_t)-1); }
static void k32_GetCurrentThread(nscm_ctx* c) { NSCM_RET(c, (uint64_t)-2); }
static void k32_GetCurrentProcessId(nscm_ctx* c) { NSCM_RET(c, (uint32_t)getpid()); }
static void k32_GetCurrentThreadId(nscm_ctx* c) { NSCM_RET(c, 1); }
static void k32_IsDebuggerPresent(nscm_ctx* c) { NSCM_RET(c, 0); }

static uint64_t mono_ns(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec; }
static void k32_GetTickCount(nscm_ctx* c) { NSCM_RET(c, (uint32_t)(mono_ns() / 1000000)); }
static void k32_GetTickCount64(nscm_ctx* c) { NSCM_RET(c, mono_ns() / 1000000); }
static void k32_QueryPerformanceFrequency(nscm_ctx* c) { nscm_wr64(NSCM_ARG1(c), 10000000ull); NSCM_RET(c, 1); }
static void k32_QueryPerformanceCounter(nscm_ctx* c) { nscm_wr64(NSCM_ARG1(c), mono_ns() / 100); NSCM_RET(c, 1); }
static void k32_Sleep(nscm_ctx* c) {
    uint32_t ms = (uint32_t)NSCM_ARG1(c);
    struct timespec ts = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&ts, NULL);
}
static void k32_GetSystemTimeAsFileTime(nscm_ctx* c) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    uint64_t ft = ((uint64_t)ts.tv_sec + 11644473600ull) * 10000000ull + (uint64_t)ts.tv_nsec / 100;
    nscm_wr64(NSCM_ARG1(c), ft);
}

static char cmdA[512];
static uint16_t cmdW[512];
static void init_cmdline(void) {
    if (cmdA[0]) return;
    snprintf(cmdA, sizeof cmdA, "\"%s\\%s\"", NSCM_GUEST_GAME_DIR, nscm_rt.exe_name);
    u2w(cmdA, (uint64_t)(uintptr_t)cmdW, 511);
}
static void k32_GetCommandLineA(nscm_ctx* c) { init_cmdline(); NSCM_RET(c, (uint64_t)(uintptr_t)cmdA); }
static void k32_GetCommandLineW(nscm_ctx* c) { init_cmdline(); NSCM_RET(c, (uint64_t)(uintptr_t)cmdW); }

#define FAKE_MODULE_BASE 0x7FFE0000ull
static void module_handle(nscm_ctx* c, const char* name) {
    if (!name) { NSCM_RET(c, (uint64_t)nscm_image_base); return; }
    if (nscm_dll_known(name)) { NSCM_RET(c, FAKE_MODULE_BASE); return; }
    last_error = 126; /* ERROR_MOD_NOT_FOUND */
    NSCM_RET(c, 0);
}
static void k32_GetModuleHandleW(nscm_ctx* c) {
    if (!NSCM_ARG1(c)) { module_handle(c, NULL); return; }
    char n[512]; w2u(NSCM_ARG1(c), n, sizeof n); module_handle(c, n);
}
static void k32_GetModuleHandleA(nscm_ctx* c) { module_handle(c, NSCM_ARG1(c) ? (const char*)NSCM_P(NSCM_ARG1(c)) : NULL); }
static void k32_LoadLibraryA(nscm_ctx* c) { module_handle(c, (const char*)NSCM_P(NSCM_ARG1(c))); }
static void k32_LoadLibraryW(nscm_ctx* c) { char n[512]; w2u(NSCM_ARG1(c), n, sizeof n); module_handle(c, n); }
static void k32_FreeLibrary(nscm_ctx* c) { NSCM_RET(c, 1); }

static void k32_GetProcAddress(nscm_ctx* c) {
    uint64_t name = NSCM_ARG2(c);
    if (name < 0x10000) { last_error = 127; NSCM_RET(c, 0); return; }
    const char* nm = (const char*)NSCM_P(name);
    const nscm_shim* s = nscm_find_shim(NULL, nm);
    if (!s) {
        nscm_log("GetProcAddress(%s): belum diimplementasikan", nm);
        last_error = 127;   /* ERROR_PROC_NOT_FOUND: game dapat memakai jalur alternatif */
        NSCM_RET(c, 0);
        return;
    }
    NSCM_RET(c, nscm_thunk_for(s->dll, s->name, s->fn));
}

static void k32_GetModuleFileNameW(nscm_ctx* c) {
    char p[512]; snprintf(p, sizeof p, "%s\\%s", NSCM_GUEST_GAME_DIR, nscm_rt.exe_name);
    uint32_t max = (uint32_t)NSCM_ARG3(c);
    size_t n = u2w(p, 0, 0);
    if (!max) { NSCM_RET(c, 0); return; }
    size_t w = u2w(p, NSCM_ARG2(c), max - 1);
    if (w > max - 1) w = max - 1;
    nscm_wr16(NSCM_ARG2(c) + w * 2, 0);
    if (n >= max) last_error = ERROR_INSUFFICIENT_BUFFER;
    NSCM_RET(c, w);
}
static void k32_GetModuleFileNameA(nscm_ctx* c) {
    char p[512]; snprintf(p, sizeof p, "%s\\%s", NSCM_GUEST_GAME_DIR, nscm_rt.exe_name);
    uint32_t max = (uint32_t)NSCM_ARG3(c);
    if (!max) { NSCM_RET(c, 0); return; }
    size_t n = strlen(p);
    if (n >= max) { n = max - 1; last_error = ERROR_INSUFFICIENT_BUFFER; }
    memcpy(NSCM_P(NSCM_ARG2(c)), p, n);
    nscm_wr8(NSCM_ARG2(c) + n, 0);
    NSCM_RET(c, n);
}
static void k32_GetCurrentDirectoryW(nscm_ctx* c) {
    uint32_t max = (uint32_t)NSCM_ARG1(c);
    size_t n = u2w(NSCM_GUEST_GAME_DIR, 0, 0);
    if (max <= n) { NSCM_RET(c, n + 1); return; }
    u2w(NSCM_GUEST_GAME_DIR, NSCM_ARG2(c), max - 1);
    nscm_wr16(NSCM_ARG2(c) + n * 2, 0);
    NSCM_RET(c, n);
}

static void k32_OutputDebugStringA(nscm_ctx* c) { nscm_log("guest: %s", (const char*)NSCM_P(NSCM_ARG1(c))); }
static void k32_OutputDebugStringW(nscm_ctx* c) { char s[1024]; w2u(NSCM_ARG1(c), s, sizeof s); nscm_log("guest: %s", s); }

static void k32_GetEnvironmentVariableW(nscm_ctx* c) { last_error = ERROR_ENVVAR_NOT_FOUND; NSCM_RET(c, 0); }
static void k32_GetEnvironmentVariableA(nscm_ctx* c) { last_error = ERROR_ENVVAR_NOT_FOUND; NSCM_RET(c, 0); }
static void k32_GetStartupInfoW(nscm_ctx* c) { memset(NSCM_P(NSCM_ARG1(c)), 0, 104); nscm_wr32(NSCM_ARG1(c), 104); }

/* Satu thread guest saat ini: critical section cukup no-op yang tercatat. Diganti mutex saat CreateThread ada. */
static void k32_InitializeCriticalSection(nscm_ctx* c) { memset(NSCM_P(NSCM_ARG1(c)), 0, 40); }
static void k32_InitializeCriticalSectionAndSpinCount(nscm_ctx* c) { memset(NSCM_P(NSCM_ARG1(c)), 0, 40); NSCM_RET(c, 1); }
static void k32_InitializeCriticalSectionEx(nscm_ctx* c) { memset(NSCM_P(NSCM_ARG1(c)), 0, 40); NSCM_RET(c, 1); }
static void k32_EnterCriticalSection(nscm_ctx* c) { }
static void k32_LeaveCriticalSection(nscm_ctx* c) { }
static void k32_TryEnterCriticalSection(nscm_ctx* c) { NSCM_RET(c, 1); }
static void k32_DeleteCriticalSection(nscm_ctx* c) { }

static uint64_t tls_slots[128];
static uint8_t tls_used[128];
static void k32_TlsAlloc(nscm_ctx* c) {
    for (int i = 0; i < 128; i++) if (!tls_used[i]) { tls_used[i] = 1; tls_slots[i] = 0; NSCM_RET(c, i); return; }
    NSCM_RET(c, 0xFFFFFFFFu);
}
static void k32_TlsFree(nscm_ctx* c) { uint32_t i = (uint32_t)NSCM_ARG1(c); if (i < 128) tls_used[i] = 0; NSCM_RET(c, i < 128); }
static void k32_TlsGetValue(nscm_ctx* c) { uint32_t i = (uint32_t)NSCM_ARG1(c); last_error = 0; NSCM_RET(c, i < 128 ? tls_slots[i] : 0); }
static void k32_TlsSetValue(nscm_ctx* c) { uint32_t i = (uint32_t)NSCM_ARG1(c); if (i < 128) tls_slots[i] = NSCM_ARG2(c); NSCM_RET(c, i < 128); }

/* Konversi teks: semua code page diperlakukan sebagai UTF-8 (CP_ACP/CP_UTF8). */
static void k32_MultiByteToWideChar(nscm_ctx* c) {
    uint64_t src = NSCM_ARG3(c), dst = NSCM_ARGN(c, 5);
    int32_t srcLen = (int32_t)NSCM_ARG4(c);
    uint32_t dstLen = (uint32_t)NSCM_ARGN(c, 6);
    char buf[8192];
    size_t n = srcLen < 0 ? strlen((const char*)NSCM_P(src)) + 1 : (size_t)srcLen;
    if (n >= sizeof buf) n = sizeof buf - 1;
    memcpy(buf, NSCM_P(src), n);
    buf[n] = 0;
    /* hitung termasuk NUL bila srcLen = -1 */
    size_t units = u2w(buf, 0, 0) + (srcLen < 0 ? 1 : 0);
    if (!dstLen) { NSCM_RET(c, units); return; }
    if (dstLen < units) { last_error = ERROR_INSUFFICIENT_BUFFER; NSCM_RET(c, 0); return; }
    u2w(buf, dst, dstLen);
    if (srcLen < 0) nscm_wr16(dst + (units - 1) * 2, 0);
    NSCM_RET(c, units);
}
static void k32_WideCharToMultiByte(nscm_ctx* c) {
    uint64_t src = NSCM_ARG3(c), dst = NSCM_ARGN(c, 5);
    int32_t srcLen = (int32_t)NSCM_ARG4(c);
    uint32_t dstLen = (uint32_t)NSCM_ARGN(c, 6);
    char buf[8192];
    if (srcLen < 0) w2u(src, buf, sizeof buf);
    else {
        uint16_t tmp[4096]; int k = srcLen < 4095 ? srcLen : 4095;
        memcpy(tmp, NSCM_P(src), (size_t)k * 2); tmp[k] = 0;
        w2u((uint64_t)(uintptr_t)tmp, buf, sizeof buf);
    }
    size_t n = strlen(buf) + (srcLen < 0 ? 1 : 0);
    if (!dstLen) { NSCM_RET(c, n); return; }
    if (dstLen < n) { last_error = ERROR_INSUFFICIENT_BUFFER; NSCM_RET(c, 0); return; }
    memcpy(NSCM_P(dst), buf, n);
    NSCM_RET(c, n);
}

/* ------------------------------------------------------------- registry */

#define K(name) { "kernel32.dll", #name, k32_##name }
static const nscm_shim shims[] = {
    K(GetLastError), K(SetLastError), K(GetStdHandle), K(WriteFile), K(WriteConsoleA), K(ReadFile),
    K(CreateFileW), K(CreateFileA), K(CloseHandle), K(SetFilePointerEx), K(SetFilePointer), K(GetFileSizeEx), K(GetFileSize),
    K(GetFileAttributesW), K(GetFileAttributesA), K(CreateDirectoryW), K(CreateDirectoryA), K(DeleteFileW), K(DeleteFileA),
    K(GetProcessHeap), K(HeapAlloc), K(HeapFree), K(HeapSize), K(HeapReAlloc), K(VirtualAlloc), K(VirtualFree),
    K(ExitProcess), K(GetCurrentProcess), K(GetCurrentThread), K(GetCurrentProcessId), K(GetCurrentThreadId), K(IsDebuggerPresent),
    K(GetTickCount), K(GetTickCount64), K(QueryPerformanceFrequency), K(QueryPerformanceCounter), K(Sleep), K(GetSystemTimeAsFileTime),
    K(GetCommandLineA), K(GetCommandLineW), K(GetModuleHandleW), K(GetModuleHandleA), K(LoadLibraryA), K(LoadLibraryW), K(FreeLibrary),
    K(GetProcAddress), K(GetModuleFileNameW), K(GetModuleFileNameA), K(GetCurrentDirectoryW),
    K(OutputDebugStringA), K(OutputDebugStringW), K(GetEnvironmentVariableW), K(GetEnvironmentVariableA), K(GetStartupInfoW),
    K(InitializeCriticalSection), K(InitializeCriticalSectionAndSpinCount), K(InitializeCriticalSectionEx),
    K(EnterCriticalSection), K(LeaveCriticalSection), K(TryEnterCriticalSection), K(DeleteCriticalSection),
    K(TlsAlloc), K(TlsFree), K(TlsGetValue), K(TlsSetValue), K(MultiByteToWideChar), K(WideCharToMultiByte),
};

static int dll_eq(const char* a, const char* b) {
    /* "KERNEL32.dll" == "kernel32" == "api-ms-win-core-*" (diarahkan ke kernel32 bila nama fungsi cocok) */
    size_t la = strcspn(a, "."), lb = strcspn(b, ".");
    return la == lb && strncasecmp(a, b, la) == 0;
}

const nscm_shim* nscm_find_shim(const char* dll, const char* name) {
    for (size_t i = 0; i < sizeof shims / sizeof shims[0]; i++) {
        if (strcmp(shims[i].name, name)) continue;
        if (!dll || dll_eq(shims[i].dll, dll) || strncasecmp(dll, "api-ms-win-core-", 16) == 0 || strncasecmp(dll, "kernelbase", 10) == 0)
            return &shims[i];
    }
    return NULL;
}

int nscm_dll_known(const char* dll) {
    return dll_eq(dll, "kernel32.dll") || strncasecmp(dll, "kernelbase", 10) == 0 || strncasecmp(dll, "ntdll", 5) == 0;
}
