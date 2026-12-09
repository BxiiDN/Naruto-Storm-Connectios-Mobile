/*
 * Runtime minimal untuk kode hasil x64recomp.py.
 * Memori guest: tabel halaman 4 KiB yang diisi saat pertama disentuh dari section PE asli
 * (NSUNSC.exe milik pengguna, diverifikasi SHA-256). Tulis ke section read-only atau
 * alamat yang tidak dipetakan menghentikan program (trap); tidak ada nilai karangan.
 */
#ifndef RECOMP_RT_H
#define RECOMP_RT_H
#include <stdint.h>
#include <stddef.h>

typedef struct {
    uint64_t r[16];
    uint8_t zf, sf, cf, of;
    uint64_t last_ret;
} cpu_t;

#define RECOMP_RET_SENTINEL 0x00000000DEADC0DEull
#define GUEST_STACK_TOP     0x00007FF000100000ull
#define GUEST_STACK_SIZE    0x0000000000100000ull
/* Region data uji (buffer input harness); bukan bagian image game. */
#define GUEST_SCRATCH_BASE  0x00007FE000000000ull
#define GUEST_SCRATCH_SIZE  0x0000000003000000ull

_Noreturn void trap(const char *why);
int rt_load_image(const char *path, char *err, size_t errlen);
uint64_t rt_image_base(void);
const uint8_t *rt_file_bytes(size_t *len);
int rt_section(const char *name, uint64_t *va, uint32_t *vsize, uint32_t *rawsize);
void rt_cpu_init(cpu_t *c);

uint8_t  *rt_page(uint64_t va, int write);

static inline uint8_t rd8(cpu_t *c, uint64_t a) { (void)c; return *rt_page(a, 0); }
static inline uint16_t rd16(cpu_t *c, uint64_t a) { return (uint16_t)(rd8(c, a) | (uint16_t)rd8(c, a + 1) << 8); }
static inline uint32_t rd32(cpu_t *c, uint64_t a) { return rd16(c, a) | (uint32_t)rd16(c, a + 2) << 16; }
static inline uint64_t rd64(cpu_t *c, uint64_t a) { return rd32(c, a) | (uint64_t)rd32(c, a + 4) << 32; }
static inline void wr8(cpu_t *c, uint64_t a, uint8_t v) { (void)c; *rt_page(a, 1) = v; }
static inline void wr16(cpu_t *c, uint64_t a, uint16_t v) { wr8(c, a, (uint8_t)v); wr8(c, a + 1, (uint8_t)(v >> 8)); }
static inline void wr32(cpu_t *c, uint64_t a, uint32_t v) { wr16(c, a, (uint16_t)v); wr16(c, a + 2, (uint16_t)(v >> 16)); }
static inline void wr64(cpu_t *c, uint64_t a, uint64_t v) { wr32(c, a, (uint32_t)v); wr32(c, a + 4, (uint32_t)(v >> 32)); }

void sha256(const uint8_t *data, size_t len, uint8_t out[32]);
typedef struct { uint32_t h[8]; uint64_t n; uint8_t buf[64]; size_t blen; } sha256_ctx;
void sha256_init(sha256_ctx *s);
void sha256_update(sha256_ctx *s, const void *d, size_t n);
void sha256_final(sha256_ctx *s, uint8_t out[32]);
#endif
