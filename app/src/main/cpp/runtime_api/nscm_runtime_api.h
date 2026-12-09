/*
 * NarutoStorm CM — kontrak runtime native (ABI v1).
 *
 * Tahap launcher TIDAK berisi runtime game. Header ini mendokumentasikan sisi native
 * yang diharapkan launcher dari runtime pada tahap berikutnya. Sisi Kotlin-nya adalah
 * com.narutostorm.cm.runtime.GameRuntime; implementasi Kotlin
 * (com.narutostorm.cm.runtime.impl.NativeGameRuntime) membungkus fungsi-fungsi di bawah via JNI.
 *
 * Aturan:
 *  - Semua string UTF-8, diakhiri NUL. Pemanggil memiliki memori input; runtime tidak menyimpannya.
 *  - launch_config_json = isi files/runtime/launch_config.json (LaunchConfig schemaVersion 1).
 *  - Kemampuan yang tidak dilaporkan di nscm_runtime_capabilities() akan dinonaktifkan di UI launcher.
 *  - Runtime TIDAK boleh menulis ke folder game milik pengguna; save ditulis ke LaunchConfig.saveDirectory.
 */
#ifndef NSCM_RUNTIME_API_H
#define NSCM_RUNTIME_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NSCM_RUNTIME_ABI_VERSION 1

/* Bit kemampuan; urutan sama dengan enum Kotlin RuntimeCapability. */
enum nscm_capability {
    NSCM_CAP_INTERNAL_RESOLUTION = 1u << 0,
    NSCM_CAP_RENDER_SCALE        = 1u << 1,
    NSCM_CAP_ASPECT_RATIO        = 1u << 2,
    NSCM_CAP_FPS_LIMIT           = 1u << 3,
    NSCM_CAP_VSYNC               = 1u << 4,
    NSCM_CAP_FRAME_PACING        = 1u << 5,
    NSCM_CAP_TEXTURE_QUALITY     = 1u << 6,
    NSCM_CAP_ANTI_ALIASING       = 1u << 7,
    NSCM_CAP_ANISOTROPIC         = 1u << 8,
    NSCM_CAP_SHADOWS             = 1u << 9,
    NSCM_CAP_BLOOM               = 1u << 10,
    NSCM_CAP_MOTION_BLUR         = 1u << 11,
    NSCM_CAP_EFFECTS             = 1u << 12,
    NSCM_CAP_TOUCH_CONTROLS      = 1u << 13,
    NSCM_CAP_GAMEPAD             = 1u << 14,
    NSCM_CAP_CUSTOM_DRIVER       = 1u << 15,
    NSCM_CAP_MODS                = 1u << 16,
    NSCM_CAP_SAVE_DIRECTORY      = 1u << 17,
};

/* Input virtual (urutan sama dengan enum Kotlin VirtualInput). */
typedef struct nscm_input_state {
    uint32_t buttons;      /* bit = ordinal VirtualInput (A=0 … R3=11, DPAD_UP=12 … DPAD_RIGHT=15) */
    float left_x, left_y;  /* -1..1, y ke bawah positif, deadzone sudah diterapkan launcher */
    float right_x, right_y;
    float lt, rt;          /* 0..1 */
} nscm_input_state;

/* Wajib mengembalikan NSCM_RUNTIME_ABI_VERSION yang dipakai saat kompilasi. */
int32_t     nscm_runtime_abi_version(void);
const char* nscm_runtime_name(void);
const char* nscm_runtime_version(void);
uint32_t    nscm_runtime_capabilities(void);

/* Pemeriksaan kompatibilitas NYATA terhadap file game (bukan nama EXE).
 * Mengembalikan NULL bila siap, atau pesan alasan (milik runtime, valid sampai panggilan berikut). */
const char* nscm_runtime_check_game(const char* launch_config_json);

/* 0 = berhasil dimulai; selain itu kode error, pesan via nscm_runtime_last_error(). */
int32_t     nscm_runtime_launch(const char* launch_config_json, void* a_native_window);
void        nscm_runtime_submit_input(const nscm_input_state* state);
void        nscm_runtime_pause(void);
void        nscm_runtime_resume(void);
void        nscm_runtime_shutdown(void);
const char* nscm_runtime_last_error(void);

#ifdef __cplusplus
}
#endif
#endif /* NSCM_RUNTIME_API_H */
