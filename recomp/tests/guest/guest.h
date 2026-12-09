/*
 * Lapisan kecil untuk program uji guest. Di Windows (target x86_64-pc-windows-msvc) memakai kernel32;
 * di Linux dipakai untuk membangun output referensi native dari sumber yang sama.
 */
#pragma once
#include <stdint.h>
#include <stddef.h>

#ifdef _WIN32
typedef void* HANDLE;
__declspec(dllimport) HANDLE __stdcall GetStdHandle(uint32_t);
__declspec(dllimport) int __stdcall WriteFile(HANDLE, const void*, uint32_t, uint32_t*, void*);
__declspec(dllimport) void __stdcall ExitProcess(uint32_t);
static void out_raw(const char* s, size_t n) { uint32_t w; WriteFile(GetStdHandle((uint32_t)-11), s, (uint32_t)n, &w, 0); }
#define GUEST_MAIN void __stdcall start(void)
#define GUEST_EXIT(code) ExitProcess(code)
#else
#include <unistd.h>
#include <stdlib.h>
static void out_raw(const char* s, size_t n) { if (write(1, s, n) < 0) abort(); }
#define GUEST_MAIN int main(void)
#define GUEST_EXIT(code) return (code)
#endif

static size_t g_strlen(const char* s) { size_t n = 0; while (s[n]) n++; return n; }
static void out(const char* s) { out_raw(s, g_strlen(s)); }
static void out_u64(uint64_t v) {
    char b[24]; int i = 23; b[i] = 0;
    do { b[--i] = (char)('0' + v % 10); v /= 10; } while (v);
    out(b + i);
}
static void out_i64(int64_t v) { if (v < 0) { out("-"); out_u64((uint64_t)0 - (uint64_t)v); } else out_u64((uint64_t)v); }
static void out_hex(uint64_t v) {
    char b[19]; b[0] = '0'; b[1] = 'x';
    for (int i = 0; i < 16; i++) b[2 + i] = "0123456789abcdef"[(v >> (60 - 4 * i)) & 15];
    b[18] = 0; out(b);
}
/* Format double deterministik: tanda, bagian bulat, 6 desimal (dibulatkan), atau nan/inf. */
static void out_f(double d) {
    if (d != d) { out("nan"); return; }
    if (d < 0) { out("-"); d = -d; }
    if (d > 1e18) { out("inf"); return; }
    uint64_t ip = (uint64_t)d;
    uint64_t frac = (uint64_t)((d - (double)ip) * 1000000.0 + 0.5);
    if (frac >= 1000000) { ip++; frac -= 1000000; }
    out_u64(ip); out(".");
    char b[7]; for (int i = 5; i >= 0; i--) { b[i] = (char)('0' + frac % 10); frac /= 10; } b[6] = 0;
    out(b);
}
static void kv(const char* k, int64_t v) { out(k); out("="); out_i64(v); out("\n"); }
static void kvx(const char* k, uint64_t v) { out(k); out("="); out_hex(v); out("\n"); }
static void kvf(const char* k, double v) { out(k); out("="); out_f(v); out("\n"); }
