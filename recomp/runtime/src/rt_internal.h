/* Bagian internal runtime (tidak dipakai kode hasil rekompilasi). */
#ifndef NSCM_RT_INTERNAL_H
#define NSCM_RT_INTERNAL_H
#include <setjmp.h>
#include <stdarg.h>
#include "nscm_gen_api.h"
#include "nscm_runtime.h"

#define NSCM_GUEST_GAME_DIR "C:\\Game"
#define NSCM_GUEST_PROFILE_DIR "C:\\Users\\Player"

/* ---- shim Win32 (implementasi sendiri, bukan Wine) */
typedef struct nscm_shim { const char* dll; const char* name; nscm_fn fn; } nscm_shim;
const nscm_shim* nscm_find_shim(const char* dll, const char* name);
int nscm_dll_known(const char* dll);

/* ---- thunk import: alamat palsu yang mewakili fungsi Win32 */
typedef struct nscm_thunk { nscm_fn fn; const char* dll; const char* name; } nscm_thunk;
uint64_t nscm_thunk_for(const char* dll, const char* name, nscm_fn fn);
#define NSCM_THUNK_EXIT_THREAD 0  /* indeks thunk khusus: alamat return palsu dasar stack */

/* ---- runtime state */
typedef struct nscm_runtime {
    const nscm_runtime_config* cfg;
    nscm_runtime_result* result;
    jmp_buf exit_jmp;
    char exe_name[256];
    uint64_t teb, peb;
    uint64_t tls_array;
} nscm_runtime;
extern nscm_runtime nscm_rt;

void nscm_log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void nscm_fatal(const char* fmt, ...) __attribute__((noreturn, format(printf, 1, 2)));
void nscm_exit(int code) __attribute__((noreturn));
void nscm_console(int stream, const char* data, size_t len);

/* ---- loader */
int nscm_load_image(const char* exe_path, char* err, size_t errlen);
int nscm_setup_tls(uint64_t tls_array, char* err, size_t errlen);
uint32_t nscm_tls_callbacks(uint32_t* out, uint32_t max);

/* ---- VFS */
int nscm_vfs_init(const nscm_runtime_config* cfg);
/* Mengubah path guest (UTF-8) menjadi path host. write=1 untuk membuat/menulis. 0 = OK, <0 = errno negatif. */
int nscm_vfs_resolve(const char* guest, int write, char* host, size_t hostlen);
void nscm_vfs_mkdirs_for(const char* host_file);

/* ---- argumen ABI Windows x64 di dalam shim (rsp menunjuk alamat return) */
#define NSCM_ARG1(c) ((c)->r[NSCM_RCX])
#define NSCM_ARG2(c) ((c)->r[NSCM_RDX])
#define NSCM_ARG3(c) ((c)->r[NSCM_R8])
#define NSCM_ARG4(c) ((c)->r[NSCM_R9])
#define NSCM_ARGN(c, n) nscm_rd64((c)->r[NSCM_RSP] + 8 * (n))
#define NSCM_RET(c, v) ((c)->r[NSCM_RAX] = (uint64_t)(v))

#endif
