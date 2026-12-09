/*
 * Uji Win32 + VFS: baca file game, mod menimpa file game (urutan muat), save diarahkan ke profil,
 * tulisan ke folder game dialihkan (copy-on-write), path di luar area ditolak, heap, info modul.
 */
#include "guest.h"

typedef uint16_t WCHAR;
__declspec(dllimport) HANDLE __stdcall CreateFileA(const char*, uint32_t, uint32_t, void*, uint32_t, uint32_t, HANDLE);
__declspec(dllimport) HANDLE __stdcall CreateFileW(const WCHAR*, uint32_t, uint32_t, void*, uint32_t, uint32_t, HANDLE);
__declspec(dllimport) int __stdcall ReadFile(HANDLE, void*, uint32_t, uint32_t*, void*);
__declspec(dllimport) int __stdcall CloseHandle(HANDLE);
__declspec(dllimport) uint32_t __stdcall GetLastError(void);
__declspec(dllimport) int __stdcall CreateDirectoryW(const WCHAR*, void*);
__declspec(dllimport) uint32_t __stdcall GetFileAttributesA(const char*);
__declspec(dllimport) int __stdcall SetFilePointerEx(HANDLE, int64_t, int64_t*, uint32_t);
__declspec(dllimport) int __stdcall GetFileSizeEx(HANDLE, int64_t*);
__declspec(dllimport) HANDLE __stdcall GetProcessHeap(void);
__declspec(dllimport) void* __stdcall HeapAlloc(HANDLE, uint32_t, size_t);
__declspec(dllimport) void* __stdcall HeapReAlloc(HANDLE, uint32_t, void*, size_t);
__declspec(dllimport) size_t __stdcall HeapSize(HANDLE, uint32_t, const void*);
__declspec(dllimport) int __stdcall HeapFree(HANDLE, uint32_t, void*);
__declspec(dllimport) uint32_t __stdcall GetModuleFileNameA(void*, char*, uint32_t);
__declspec(dllimport) const char* __stdcall GetCommandLineA(void);
__declspec(dllimport) void* __stdcall GetProcAddress(void*, const char*);
__declspec(dllimport) void* __stdcall GetModuleHandleA(const char*);

#define GENERIC_READ 0x80000000u
#define GENERIC_WRITE 0x40000000u
#define INVALID ((HANDLE)(intptr_t)-1)

static void show(const char* label, const char* path) {
    out(label); out(": ");
    HANDLE h = CreateFileA(path, GENERIC_READ, 1, 0, 3, 0x80, 0);
    if (h == INVALID) { out("ERR "); out_u64(GetLastError()); out("\n"); return; }
    char buf[256]; uint32_t n = 0;
    ReadFile(h, buf, sizeof buf - 1, &n, 0);
    buf[n] = 0;
    out(buf); out("\n");
    CloseHandle(h);
}

static void write_file_w(const WCHAR* path, const char* text) {
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, 0, 2, 0x80, 0);
    if (h == INVALID) { out("write ERR "); out_u64(GetLastError()); out("\n"); return; }
    uint32_t w; WriteFile(h, text, (uint32_t)g_strlen(text), &w, 0);
    CloseHandle(h);
}

GUEST_MAIN {
    show("config", "data\\config.txt");             /* ditimpa mod B (urutan terakhir) */
    show("character", "C:\\Game\\data\\chara\\naruto.txt"); /* ditimpa mod A saja */
    show("only_game", "C:\\GAME\\DATA\\ONLY_GAME.TXT");     /* tidak peka huruf */
    show("missing", "data\\missing.txt");
    show("outside", "D:\\other\\x.txt");
    show("traversal", "data\\..\\..\\etc\\passwd");

    CreateDirectoryW(u"C:\\Users\\Player\\Documents\\NSCM", 0);
    write_file_w(u"C:\\Users\\Player\\Documents\\NSCM\\save01.dat", "SAVE-DATA-1");
    show("save", "C:\\Users\\Player\\Documents\\NSCM\\save01.dat");

    write_file_w(u"settings.ini", "fps=60");
    show("settings", "settings.ini");

    /* Buka file game untuk ditulis: disalin ke area save; file asli tetap utuh. */
    HANDLE h = CreateFileA("data\\only_game.txt", GENERIC_READ | GENERIC_WRITE, 0, 0, 3, 0x80, 0);
    if (h == INVALID) { out("cow ERR "); out_u64(GetLastError()); out("\n"); }
    else {
        int64_t size = 0, pos = 0;
        GetFileSizeEx(h, &size);
        SetFilePointerEx(h, 0, &pos, 2);
        uint32_t w; WriteFile(h, "+patched", 8, &w, 0);
        CloseHandle(h);
        kv("cow_size_before", size);
        kv("cow_pos", pos);
    }
    show("only_game_after", "data\\only_game.txt");

    kvx("attr_dir", GetFileAttributesA("data"));
    kvx("attr_file", GetFileAttributesA("data\\config.txt"));
    kvx("attr_missing", GetFileAttributesA("nope.bin"));

    HANDLE heap = GetProcessHeap();
    char* p = HeapAlloc(heap, 8, 100);
    int zero = 1; for (int i = 0; i < 100; i++) zero &= p[i] == 0;
    for (int i = 0; i < 100; i++) p[i] = (char)i;
    p = HeapReAlloc(heap, 0, p, 5000);
    kv("heap_zeroed", zero); kv("heap_size", (int64_t)HeapSize(heap, 0, p)); kv("heap_keep", p[99]);
    HeapFree(heap, 0, p);

    char name[260];
    uint32_t n = GetModuleFileNameA(0, name, sizeof name);
    out("module="); out(name); out(" len="); out_u64(n); out("\n");
    out("cmdline="); out(GetCommandLineA()); out("\n");
    kv("proc_known", GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetTickCount64") != 0);
    kv("proc_unknown", GetProcAddress(GetModuleHandleA("kernel32.dll"), "CreateThreadpoolWork") != 0);
    out("done\n");
    ExitProcess(7);
}
