/*
 * API publik runtime native NarutoStorm CM (dipakai host test dan, nanti, JNI Android).
 * Runtime menjalankan kode game hasil static recompilation; tidak ada emulator/JIT/VM/Wine.
 */
#ifndef NSCM_RUNTIME_H
#define NSCM_RUNTIME_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct nscm_runtime_config {
    /* Salinan EXE milik pengguna (hanya dibaca: data & identitas). */
    const char* exe_path;
    /* Folder file game di host (hanya dibaca; tidak pernah ditulisi). */
    const char* game_root;
    /* Folder mod aktif sesuai urutan muat; indeks terakhir menang saat konflik path. */
    const char* const* mod_dirs;
    int mod_count;
    /* Folder save profil aktif (dapat ditulis). Tulisan ke folder game dialihkan ke sini. */
    const char* save_dir;
    /* Opsional: penerima output konsol guest (stdout/stderr). NULL = stdout host. */
    void (*console)(int stream, const char* data, size_t len, void* user);
    void* console_user;
    /* Opsional: penerima log runtime. NULL = stderr host. */
    void (*log)(const char* line, void* user);
    void* log_user;
} nscm_runtime_config;

typedef struct nscm_runtime_result {
    int exited;              /* 1 = guest memanggil ExitProcess / entry selesai */
    int exit_code;
    char error[512];         /* alasan bila gagal (EXE tidak cocok, instruksi belum didukung, import hilang, ...) */
} nscm_runtime_result;

/* Memuat image, menyiapkan thread utama, menjalankan TLS callback dan entry point sampai selesai. */
int nscm_runtime_run(const nscm_runtime_config* cfg, nscm_runtime_result* out);

/* Jumlah import yang belum punya implementasi (dipakai laporan kesiapan). */
typedef struct nscm_import_status { const char* dll; const char* name; int implemented; } nscm_import_status;
size_t nscm_runtime_import_report(nscm_import_status* out, size_t max);

#ifdef __cplusplus
}
#endif
#endif
