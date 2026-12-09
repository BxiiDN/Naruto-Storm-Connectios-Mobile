/* Kontrak antara kode hasil nscm-recomp dan runtime. */
#ifndef NSCM_GEN_API_H
#define NSCM_GEN_API_H
#include "nscm_rt.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Identitas EXE sumber: runtime menolak berjalan bila EXE pengguna berbeda dari yang direkompilasi. */
typedef struct nscm_gen_info {
    uint64_t image_base;
    uint32_t size_of_image;
    uint32_t entry_rva;
    uint32_t timestamp;
    uint32_t checksum;
    uint64_t file_size;
    uint32_t file_crc32;
} nscm_gen_info;

typedef struct nscm_fn_entry {
    uint32_t rva;
    nscm_fn fn;
} nscm_fn_entry;

extern const nscm_gen_info nscm_gen_image;
extern const nscm_fn_entry nscm_gen_functions[];   /* terurut menurut rva */
extern const uint32_t nscm_gen_function_count;

#ifdef __cplusplus
}
#endif
#endif
