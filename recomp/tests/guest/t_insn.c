/*
 * Uji diferensial per instruksi: setiap blok inline-asm x86 dijalankan native di CPU x86-64
 * (referensi) dan sebagai kode hasil rekompilasi (x86-64 & ARM64). Hasil register dan flag
 * yang TERDEFINISI menurut manual Intel di-hash per instruksi/lebar operand.
 * Build referensi Linux wajib -mno-red-zone (pushfq di inline asm).
 */
#include "guest.h"

#define CF 0x001u
#define PF 0x004u
#define AF 0x010u
#define ZF 0x040u
#define SF 0x080u
#define OF 0x800u
#define ARITH (CF | PF | AF | ZF | SF | OF)
#define LOGIC (CF | PF | ZF | SF | OF)

static const uint64_t V[] = {
    0, 1, 2, 3, 0x7f, 0x80, 0xff, 0x100, 0x7fff, 0x8000, 0xffff, 0x10000, 31, 32, 33, 63, 64, 65,
    0x7fffffff, 0x80000000, 0xffffffff, 0x100000000ull, 0x7fffffffffffffffull, 0x8000000000000000ull,
    0xffffffffffffffffull, 0x123456789abcdef0ull, 0xfedcba9876543210ull, 0x00ff00ff00ff00ffull, 0x5555aaaa3333ccccull,
};
#define NV ((int)(sizeof V / sizeof V[0]))

static uint32_t mix(uint32_t h, uint64_t v) { for (int i = 0; i < 8; i++) { h ^= (uint8_t)(v >> (8 * i)); h *= 16777619u; } return h; }
static void report(const char* n, uint32_t h) { out(n); out("="); out_hex(h); out("\n"); }

/* op r, r  (CF awal = PRE) */
#define BIN(NAME, OP, M, PRE, FM)                                                                                   \
    static void NAME(void) {                                                                                        \
        uint32_t h = 2166136261u;                                                                                   \
        for (int i = 0; i < NV; i++) for (int j = 0; j < NV; j++) {                                                 \
            uint64_t r = V[i], b = V[j], f;                                                                         \
            __asm__ volatile(PRE "\n\t" OP " %" M "2, %" M "0\n\tpushfq\n\tpopq %1" : "+r"(r), "=r"(f) : "r"(b) : "cc"); \
            h = mix(h, r); h = mix(h, f & (FM));                                                                    \
        }                                                                                                           \
        report(#NAME, h);                                                                                           \
    }
#define BIN4(N, OP, PRE, FM) BIN(N##64, OP "q", "q", PRE, FM) BIN(N##32, OP "l", "k", PRE, FM) BIN(N##16, OP "w", "w", PRE, FM) BIN(N##8, OP "b", "b", PRE, FM)
BIN4(add, "add", "clc", ARITH) BIN4(sub, "sub", "clc", ARITH) BIN4(adc0, "adc", "clc", ARITH) BIN4(adc1, "adc", "stc", ARITH)
BIN4(sbb0, "sbb", "clc", ARITH) BIN4(sbb1, "sbb", "stc", ARITH) BIN4(and, "and", "clc", LOGIC) BIN4(or, "or", "clc", LOGIC)
BIN4(xor, "xor", "clc", LOGIC) BIN4(cmp, "cmp", "clc", ARITH) BIN4(test, "test", "clc", LOGIC)
BIN(imul2_64, "imulq", "q", "clc", CF | OF) BIN(imul2_32, "imull", "k", "clc", CF | OF) BIN(imul2_16, "imulw", "w", "clc", CF | OF)

/* Geser/rotasi dengan CL. OF hanya terdefinisi untuk hitungan 1 → diperiksa terpisah. */
#define SHIFT(NAME, OP, M, BITS)                                                                                    \
    static void NAME(void) {                                                                                        \
        uint32_t h = 2166136261u;                                                                                   \
        for (int i = 0; i < NV; i++) for (int j = 0; j < NV; j++) {                                                 \
            uint64_t r = V[i], n = V[j] & 0xff, f;                                                                  \
            __asm__ volatile("clc\n\t" OP " %%cl, %" M "0\n\tpushfq\n\tpopq %1" : "+r"(r), "=r"(f) : "c"(n) : "cc"); \
            unsigned cnt = (unsigned)(n & ((BITS) == 64 ? 63 : 31));                                                \
            uint32_t fm = cnt == 0 ? 0 : (cnt == 1 ? (CF | OF) : CF);                                               \
            if (OP[1] == 'h' || OP[1] == 'a') fm |= cnt ? (ZF | SF | PF) : 0;                                       \
            if (cnt > (BITS) && (BITS) < 32) fm &= ~CF;                                                             \
            h = mix(h, r); h = mix(h, f & fm);                                                                      \
        }                                                                                                           \
        report(#NAME, h);                                                                                           \
    }
#define SHIFT4(N, OP) SHIFT(N##64, OP "q", "q", 64) SHIFT(N##32, OP "l", "k", 32) SHIFT(N##16, OP "w", "w", 16) SHIFT(N##8, OP "b", "b", 8)
SHIFT4(shl, "shl") SHIFT4(shr, "shr") SHIFT4(sar, "sar") SHIFT4(rol, "rol") SHIFT4(ror, "ror")

#define SHD(NAME, OP, M, BITS)                                                                                      \
    static void NAME(void) {                                                                                        \
        uint32_t h = 2166136261u;                                                                                   \
        for (int i = 0; i < NV; i++) for (int j = 0; j < NV; j++) for (int k = 0; k < 8; k++) {                     \
            uint64_t r = V[i], s = V[j], n = (uint64_t)(k * 9), f;                                                  \
            unsigned cnt = (unsigned)(n & ((BITS) == 64 ? 63 : 31));                                                \
            if (cnt == 0) continue;                                                                                 \
            __asm__ volatile(OP " %%cl, %" M "2, %" M "0\n\tpushfq\n\tpopq %1" : "+r"(r), "=r"(f) : "r"(s), "c"(n) : "cc"); \
            h = mix(h, r); h = mix(h, f & (CF | ZF | SF | PF | (cnt == 1 ? OF : 0)));                               \
        }                                                                                                           \
        report(#NAME, h);                                                                                           \
    }
SHD(shld64, "shldq", "q", 64) SHD(shld32, "shldl", "k", 32) SHD(shrd64, "shrdq", "q", 64) SHD(shrd32, "shrdl", "k", 32)

#define UN(NAME, OP, M, FM)                                                                                         \
    static void NAME(void) {                                                                                        \
        uint32_t h = 2166136261u;                                                                                   \
        for (int i = 0; i < NV; i++) for (int c = 0; c < 2; c++) {                                                  \
            uint64_t r = V[i], f;                                                                                   \
            if (c) __asm__ volatile("stc\n\t" OP " %" M "0\n\tpushfq\n\tpopq %1" : "+r"(r), "=r"(f) :: "cc");       \
            else __asm__ volatile("clc\n\t" OP " %" M "0\n\tpushfq\n\tpopq %1" : "+r"(r), "=r"(f) :: "cc");         \
            h = mix(h, r); h = mix(h, f & (FM));                                                                    \
        }                                                                                                           \
        report(#NAME, h);                                                                                           \
    }
#define UN4(N, OP, FM) UN(N##64, OP "q", "q", FM) UN(N##32, OP "l", "k", FM) UN(N##16, OP "w", "w", FM) UN(N##8, OP "b", "b", FM)
UN4(inc, "inc", ARITH) UN4(dec, "dec", ARITH) UN4(neg, "neg", ARITH) UN4(not, "not", ARITH)
UN(bswap64, "bswapq", "q", 0) UN(bswap32, "bswapl", "k", 0)

/* mul/imul satu operand: rdx:rax. */
#define MUL1(NAME, OP, M)                                                                                           \
    static void NAME(void) {                                                                                        \
        uint32_t h = 2166136261u;                                                                                   \
        for (int i = 0; i < NV; i++) for (int j = 0; j < NV; j++) {                                                 \
            uint64_t a = V[i], d = 0x1111, b = V[j], f;                                                             \
            __asm__ volatile(OP " %" M "3\n\tpushfq\n\tpopq %2" : "+a"(a), "+d"(d), "=r"(f) : "r"(b) : "cc");       \
            h = mix(h, a); h = mix(h, d); h = mix(h, f & (CF | OF));                                                \
        }                                                                                                           \
        report(#NAME, h);                                                                                           \
    }
MUL1(mul64, "mulq", "q") MUL1(mul32, "mull", "k") MUL1(mul16, "mulw", "w") MUL1(mul8, "mulb", "b")
MUL1(imul64, "imulq", "q") MUL1(imul32, "imull", "k") MUL1(imul16, "imulw", "w") MUL1(imul8, "imulb", "b")

static void divs(void) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < NV; i++) for (int j = 0; j < NV; j++) {
        uint64_t a = V[i], b = V[j];
        if (b) {
            uint64_t q = a, d = 0;
            __asm__ volatile("divq %2" : "+a"(q), "+d"(d) : "r"(b) : "cc");
            h = mix(h, q); h = mix(h, d);
            uint32_t b32 = (uint32_t)b;
            if (b32) { uint64_t q2 = (uint32_t)a, d2 = 0; __asm__ volatile("divl %k2" : "+a"(q2), "+d"(d2) : "r"((uint64_t)b32) : "cc"); h = mix(h, q2); h = mix(h, d2); }
            if ((uint16_t)b) { uint64_t q3 = (uint16_t)a, d3 = 0; __asm__ volatile("divw %w2" : "+a"(q3), "+d"(d3) : "r"((uint64_t)(uint16_t)b) : "cc"); h = mix(h, q3); h = mix(h, d3); }
            if ((uint8_t)b) { uint64_t q4 = (uint8_t)a; __asm__ volatile("divb %b1" : "+a"(q4) : "r"((uint64_t)(uint8_t)b) : "cc"); h = mix(h, q4); }
        }
        int64_t sa = (int64_t)a, sb = (int64_t)b;
        if (sb && !(sa == INT64_MIN && sb == -1)) {
            uint64_t q = a, d;
            __asm__ volatile("cqo\n\tidivq %2" : "+a"(q), "=d"(d) : "r"(b) : "cc");
            h = mix(h, q); h = mix(h, d);
        }
        int32_t xa = (int32_t)a, xb = (int32_t)b;
        if (xb && !(xa == INT32_MIN && xb == -1)) {
            uint64_t q = (uint32_t)xa, d;
            __asm__ volatile("cltd\n\tidivl %k2" : "+a"(q), "=d"(d) : "r"((uint64_t)(uint32_t)xb) : "cc");
            h = mix(h, q); h = mix(h, d);
        }
    }
    report("div_idiv", h);
}

static void bits(void) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < NV; i++) for (int j = 0; j < NV; j++) {
        uint64_t a = V[i], b = V[j], r, f;
        r = a; __asm__ volatile("btq %2, %0\n\tpushfq\n\tpopq %1" : "+r"(r), "=r"(f) : "r"(b) : "cc"); h = mix(h, f & CF);
        r = a; __asm__ volatile("btsq %2, %0\n\tpushfq\n\tpopq %1" : "+r"(r), "=r"(f) : "r"(b) : "cc"); h = mix(h, r); h = mix(h, f & CF);
        r = a; __asm__ volatile("btrl %k2, %k0\n\tpushfq\n\tpopq %1" : "+r"(r), "=r"(f) : "r"(b) : "cc"); h = mix(h, r); h = mix(h, f & CF);
        r = a; __asm__ volatile("btcw %w2, %w0\n\tpushfq\n\tpopq %1" : "+r"(r), "=r"(f) : "r"(b) : "cc"); h = mix(h, r); h = mix(h, f & CF);
        uint64_t m[2] = {a, b};
        int64_t off = (int64_t)(b & 127) - 32;
        if (off >= 0) { __asm__ volatile("btsq %1, %0" : "+m"(m) : "r"(off) : "cc", "memory"); h = mix(h, m[0]); h = mix(h, m[1]); }
        r = a; __asm__ volatile("btq $45, %0\n\tpushfq\n\tpopq %1" : "+r"(r), "=r"(f) :: "cc"); h = mix(h, f & CF);
    }
    for (int i = 0; i < NV; i++) {
        uint64_t a = V[i], r = 0x77, f;
        __asm__ volatile("bsfq %2, %0\n\tpushfq\n\tpopq %1" : "+r"(r), "=r"(f) : "r"(a) : "cc"); if (a) h = mix(h, r); h = mix(h, f & ZF);
        r = 0x77; __asm__ volatile("bsrq %2, %0\n\tpushfq\n\tpopq %1" : "+r"(r), "=r"(f) : "r"(a) : "cc"); if (a) h = mix(h, r); h = mix(h, f & ZF);
        r = 0; __asm__ volatile("bsrl %k2, %k0\n\tpushfq\n\tpopq %1" : "+r"(r), "=r"(f) : "r"(a) : "cc"); if ((uint32_t)a) h = mix(h, r); h = mix(h, f & ZF);
        __asm__ volatile("popcntq %2, %0\n\tpushfq\n\tpopq %1" : "=r"(r), "=r"(f) : "r"(a) : "cc"); h = mix(h, r); h = mix(h, f & LOGIC);
        __asm__ volatile("lzcntq %2, %0\n\tpushfq\n\tpopq %1" : "=r"(r), "=r"(f) : "r"(a) : "cc"); h = mix(h, r); h = mix(h, f & (CF | ZF));
        __asm__ volatile("tzcntl %k2, %k0\n\tpushfq\n\tpopq %1" : "=r"(r), "=r"(f) : "r"(a) : "cc"); h = mix(h, r); h = mix(h, f & (CF | ZF));
        r = a; __asm__ volatile("cbw" : "+a"(r)); h = mix(h, r);
        r = a; __asm__ volatile("cwtl" : "+a"(r)); h = mix(h, r);
        r = a; __asm__ volatile("cltq" : "+a"(r)); h = mix(h, r);
        uint64_t d = 5; r = a; __asm__ volatile("cqto" : "+a"(r), "+d"(d)); h = mix(h, d);
        d = 5; __asm__ volatile("cltd" : "+a"(r), "+d"(d)); h = mix(h, d);
        d = 5; __asm__ volatile("cwtd" : "+a"(r), "+d"(d)); h = mix(h, d);
        __asm__ volatile("movsbq %b1, %0" : "=r"(r) : "r"(a)); h = mix(h, r);
        __asm__ volatile("movswl %w1, %k0" : "=r"(r) : "r"(a)); h = mix(h, r);
        __asm__ volatile("movslq %k1, %0" : "=r"(r) : "r"(a)); h = mix(h, r);
        __asm__ volatile("movzbl %b1, %k0" : "=r"(r) : "r"(a)); h = mix(h, r);
        r = 0xffffffffffffffffull; __asm__ volatile("movb %b1, %h0" : "+Q"(r) : "Q"(a)); h = mix(h, r);
        r = a; __asm__ volatile("movb %h0, %b0" : "+Q"(r)); h = mix(h, r);
    }
    report("bits_misc", h);
}

/* setcc/cmovcc: 16 kondisi setelah cmp. */
#define CC(X)                                                                                                       \
    { uint64_t s = 0, m = 0x5555, n = 0xAAAA;                                                                       \
      __asm__ volatile("cmpq %3, %2\n\tset" X " %b0\n\tcmov" X "q %4, %1" : "+r"(s), "+r"(m) : "r"(a), "r"(b), "r"(n) : "cc"); \
      h = mix(h, s); h = mix(h, m);                                                                                 \
      uint64_t t = 0; __asm__ volatile("cmpl %k2, %k1\n\tset" X " %b0" : "+r"(t) : "r"(a), "r"(b) : "cc"); h = mix(h, t); }
static void conds(void) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < NV; i++) for (int j = 0; j < NV; j++) {
        uint64_t a = V[i], b = V[j];
        CC("o") CC("no") CC("b") CC("ae") CC("e") CC("ne") CC("be") CC("a") CC("s") CC("ns") CC("p") CC("np") CC("l") CC("ge") CC("le") CC("g")
    }
    report("setcc_cmovcc", h);
}

static void atomics(void) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < NV; i++) for (int j = 0; j < NV; j++) {
        uint64_t m = V[i], r = V[j], f, a;
        __asm__ volatile("lock xaddq %0, %2\n\tpushfq\n\tpopq %1" : "+r"(r), "=r"(f), "+m"(m) :: "cc", "memory");
        h = mix(h, r); h = mix(h, m); h = mix(h, f & ARITH);
        m = V[i]; a = V[j]; r = 0x42;
        __asm__ volatile("lock cmpxchgq %3, %1\n\tpushfq\n\tpopq %2" : "+a"(a), "+m"(m), "=r"(f) : "r"(r) : "cc", "memory");
        h = mix(h, a); h = mix(h, m); h = mix(h, f & ARITH);
        m = V[i]; a = V[i];
        __asm__ volatile("lock cmpxchgl %k3, %1\n\tpushfq\n\tpopq %2" : "+a"(a), "+m"(m), "=r"(f) : "r"(r) : "cc", "memory");
        h = mix(h, a); h = mix(h, m); h = mix(h, f & ZF);
        uint64_t x = V[i], y = V[j];
        __asm__ volatile("cmpxchgq %3, %1\n\tpushfq\n\tpopq %0" : "=r"(f), "+r"(x), "+a"(y) : "r"(r) : "cc");
        h = mix(h, x); h = mix(h, y); h = mix(h, f & ZF);
        m = V[i]; __asm__ volatile("lock addq %1, %0" : "+m"(m) : "r"(V[j]) : "cc", "memory"); h = mix(h, m);
        m = V[i]; __asm__ volatile("lock decl %0\n\tpushfq\n\tpopq %1" : "+m"(m), "=r"(f) :: "cc", "memory"); h = mix(h, m); h = mix(h, f & ARITH);
    }
    report("atomics", h);
}

static void strings(void) {
    uint32_t h = 2166136261u;
    uint8_t src[64], dst[64];
    for (int i = 0; i < 64; i++) { src[i] = (uint8_t)(i * 13 + 7); dst[i] = 0; }
    { void* d = dst + 3; const void* s = src; uint64_t n = 37; __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) :: "memory"); }
    { void* d = dst + 40; uint64_t n = 3; uint64_t v = 0x1122334455667788ull; __asm__ volatile("rep stosq" : "+D"(d), "+c"(n) : "a"(v) : "memory"); }
    for (int i = 0; i < 64; i++) h = mix(h, dst[i]);
    { const void* d = src; uint64_t n = 64; uint64_t v = (uint8_t)(20 * 13 + 7); __asm__ volatile("repne scasb" : "+D"(d), "+c"(n) : "a"(v) : "cc", "memory"); h = mix(h, n); }
    { const void* a = src; const void* b = dst + 3; uint64_t n = 40; uint64_t f; __asm__ volatile("repe cmpsb\n\tpushfq\n\tpopq %3" : "+S"(a), "+D"(b), "+c"(n), "=r"(f) :: "cc", "memory"); h = mix(h, n); h = mix(h, f & ARITH); }
    report("strings", h);
}

/* ------------------------------------------------------------------ SSE */

typedef struct { uint64_t lo, hi; } v128;
static v128 X[12];
static void init_x(void) {
    const float fv[] = {1.5f, -2.25f, 0.0f, -0.0f, 1e30f, -1e-30f, 3.0e9f, 123.456f};
    const double dv[] = {2.5, -3.5, 1e300, -0.0};
    union { float f[4]; double d[2]; uint64_t q[2]; } u;
    for (int i = 0; i < 4; i++) { for (int k = 0; k < 4; k++) u.f[k] = fv[(i + k) & 7] * (float)(i + 1); X[i] = (v128){u.q[0], u.q[1]}; }
    for (int i = 0; i < 2; i++) { u.d[0] = dv[i * 2]; u.d[1] = dv[i * 2 + 1]; X[4 + i] = (v128){u.q[0], u.q[1]}; }
    X[6] = (v128){0x7fc000007f800000ull, 0xff8000003f800000ull};   /* NaN, inf, -inf, 1.0 */
    X[7] = (v128){0x0123456789abcdefull, 0xfedcba9876543210ull};
    X[8] = (v128){0x8000800080008000ull, 0x7fff7fff7fff7fffull};
    X[9] = (v128){0x00000000ffffffffull, 0x80000000000000ffull};
    X[10] = (v128){0x0f0e0d0c03020100ull, 0x8080808007060504ull};  /* indeks pshufb */
    u.d[0] = 1e19; u.d[1] = -2.5e9; X[11] = (v128){u.q[0], u.q[1]};
}
#define NX 12

#define SSE2(NAME, OP)                                                                                              \
    static void NAME(void) {                                                                                        \
        uint32_t h = 2166136261u;                                                                                   \
        for (int i = 0; i < NX; i++) for (int j = 0; j < NX; j++) {                                                 \
            v128 r = X[i];                                                                                          \
            __asm__ volatile("movdqu %0, %%xmm0\n\tmovdqu %1, %%xmm1\n\t" OP "\n\tmovdqu %%xmm0, %0" : "+m"(r) : "m"(X[j]) : "xmm0", "xmm1", "xmm2"); \
            h = mix(h, r.lo); h = mix(h, r.hi);                                                                     \
        }                                                                                                           \
        report(#NAME, h);                                                                                           \
    }
#define S(n, op) SSE2(n, op " %%xmm1, %%xmm0")
S(addps, "addps") S(subps, "subps") S(mulps, "mulps") S(divps, "divps") S(minps, "minps") S(maxps, "maxps")
S(addpd, "addpd") S(mulpd, "mulpd") S(divpd, "divpd") S(minpd, "minpd") S(maxpd, "maxpd")
S(addss, "addss") S(subsd, "subsd") S(mulss, "mulss") S(divsd, "divsd") S(sqrtss, "sqrtss") S(sqrtpd, "sqrtpd") S(minss, "minss") S(maxsd, "maxsd")
S(andps, "andps") S(andnps, "andnps") S(orps, "orps") S(xorps, "xorps")
S(unpcklps, "unpcklps") S(unpckhps, "unpckhps") S(unpcklpd, "unpcklpd") S(unpckhpd, "unpckhpd")
S(punpcklbw, "punpcklbw") S(punpckhwd, "punpckhwd") S(punpckldq, "punpckldq") S(punpckhqdq, "punpckhqdq")
S(paddb, "paddb") S(paddw, "paddw") S(paddd, "paddd") S(paddq, "paddq") S(psubb, "psubb") S(psubd, "psubd")
S(paddsw, "paddsw") S(psubusb, "psubusb") S(paddusw, "paddusw") S(psubsb, "psubsb")
S(pcmpeqb, "pcmpeqb") S(pcmpeqd, "pcmpeqd") S(pcmpgtb, "pcmpgtb") S(pcmpgtw, "pcmpgtw") S(pcmpgtd, "pcmpgtd")
S(pminub, "pminub") S(pmaxsw, "pmaxsw") S(pminsd, "pminsd") S(pmaxud, "pmaxud")
S(pmullw, "pmullw") S(pmulld, "pmulld") S(pmuludq, "pmuludq") S(pmulhw, "pmulhw") S(pmulhuw, "pmulhuw") S(pmaddwd, "pmaddwd")
S(psadbw, "psadbw") S(pavgb, "pavgb") S(packsswb, "packsswb") S(packuswb, "packuswb") S(packssdw, "packssdw") S(packusdw, "packusdw")
S(pshufb, "pshufb") S(psllw_x, "psllw") S(psrld_x, "psrld") S(psraw_x, "psraw") S(psrlq_x, "psrlq")
S(cvtdq2ps, "cvtdq2ps") S(cvttps2dq, "cvttps2dq") S(cvtps2dq, "cvtps2dq") S(cvtps2pd, "cvtps2pd") S(cvtpd2ps, "cvtpd2ps")
S(cvttpd2dq, "cvttpd2dq") S(cvtdq2pd, "cvtdq2pd") S(cvtss2sd, "cvtss2sd") S(cvtsd2ss, "cvtsd2ss")
S(movss_rr, "movss") S(movsd_rr, "movsd") S(movhlps, "movhlps") S(movlhps, "movlhps") S(movq_rr, "movq") S(haddps, "haddps")
S(movddup, "movddup") S(movshdup, "movshdup") S(pabsw, "pabsw") S(ptest_like, "pxor")
SSE2(shufps, "shufps $0x9c, %%xmm1, %%xmm0") SSE2(shufpd, "shufpd $1, %%xmm1, %%xmm0") SSE2(pshufd, "pshufd $0x1b, %%xmm1, %%xmm0")
SSE2(pshuflw, "pshuflw $0xc6, %%xmm1, %%xmm0") SSE2(pshufhw, "pshufhw $0x39, %%xmm1, %%xmm0")
SSE2(cmpps0, "cmpps $0, %%xmm1, %%xmm0") SSE2(cmpps1, "cmpps $1, %%xmm1, %%xmm0") SSE2(cmpps2, "cmpps $2, %%xmm1, %%xmm0")
SSE2(cmpps3, "cmpps $3, %%xmm1, %%xmm0") SSE2(cmpps4, "cmpps $4, %%xmm1, %%xmm0") SSE2(cmpps5, "cmpps $5, %%xmm1, %%xmm0")
SSE2(cmpps6, "cmpps $6, %%xmm1, %%xmm0") SSE2(cmpps7, "cmpps $7, %%xmm1, %%xmm0") SSE2(cmpsd1, "cmpsd $1, %%xmm1, %%xmm0")
SSE2(pslld_i, "pslld $5, %%xmm0") SSE2(psrlw_i, "psrlw $17, %%xmm0") SSE2(psrad_i, "psrad $40, %%xmm0") SSE2(pslldq_i, "pslldq $5, %%xmm0")
SSE2(psrldq_i, "psrldq $11, %%xmm0") SSE2(palignr, "palignr $7, %%xmm1, %%xmm0")
SSE2(blendps, "blendps $0x5, %%xmm1, %%xmm0") SSE2(pblendw, "pblendw $0xa3, %%xmm1, %%xmm0") SSE2(insertps, "insertps $0x9a, %%xmm1, %%xmm0")
SSE2(dpps, "dpps $0xf1, %%xmm1, %%xmm0") SSE2(roundps, "roundps $1, %%xmm1, %%xmm0") SSE2(roundsd, "roundsd $2, %%xmm1, %%xmm0")
SSE2(roundss0, "roundss $0, %%xmm1, %%xmm0") SSE2(roundpd3, "roundpd $3, %%xmm1, %%xmm0")
SSE2(pmovzxbw, "pmovzxbw %%xmm1, %%xmm0") SSE2(pmovsxwd, "pmovsxwd %%xmm1, %%xmm0") SSE2(pmovsxdq, "pmovsxdq %%xmm1, %%xmm0")
SSE2(pinsrw, "pinsrw $3, %1, %%xmm0") SSE2(blendvps, "movdqu %1, %%xmm0\n\tmovdqu %0, %%xmm2\n\tblendvps %%xmm1, %%xmm2\n\tmovdqa %%xmm2, %%xmm0")

static void sse_scalar(void) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < NX; i++) for (int j = 0; j < NX; j++) {
        uint64_t f, r;
        __asm__ volatile("movdqu %2, %%xmm0\n\tmovdqu %3, %%xmm1\n\tucomiss %%xmm1, %%xmm0\n\tpushfq\n\tpopq %0\n\tmovl $0, %k1" : "=r"(f), "=r"(r) : "m"(X[i]), "m"(X[j]) : "xmm0", "xmm1", "cc");
        h = mix(h, f & (ZF | PF | CF | OF | SF | AF));
        __asm__ volatile("movdqu %1, %%xmm0\n\tmovdqu %2, %%xmm1\n\tcomisd %%xmm1, %%xmm0\n\tpushfq\n\tpopq %0" : "=r"(f) : "m"(X[i]), "m"(X[j]) : "xmm0", "xmm1", "cc");
        h = mix(h, f & (ZF | PF | CF | OF | SF | AF));
    }
    for (int i = 0; i < NX; i++) {
        uint64_t r;
        __asm__ volatile("movdqu %1, %%xmm0\n\tcvttss2si %%xmm0, %0" : "=r"(r) : "m"(X[i]) : "xmm0"); h = mix(h, r);
        __asm__ volatile("movdqu %1, %%xmm0\n\tcvtss2si %%xmm0, %k0" : "=r"(r) : "m"(X[i]) : "xmm0"); h = mix(h, (uint32_t)r);
        __asm__ volatile("movdqu %1, %%xmm0\n\tcvttsd2si %%xmm0, %k0" : "=r"(r) : "m"(X[i]) : "xmm0"); h = mix(h, (uint32_t)r);
        __asm__ volatile("movdqu %1, %%xmm0\n\tcvtsd2si %%xmm0, %0" : "=r"(r) : "m"(X[i]) : "xmm0"); h = mix(h, r);
        __asm__ volatile("movdqu %1, %%xmm0\n\tmovmskps %%xmm0, %k0" : "=r"(r) : "m"(X[i]) : "xmm0"); h = mix(h, r);
        __asm__ volatile("movdqu %1, %%xmm0\n\tpmovmskb %%xmm0, %k0" : "=r"(r) : "m"(X[i]) : "xmm0"); h = mix(h, r);
        __asm__ volatile("movdqu %1, %%xmm0\n\tmovmskpd %%xmm0, %k0" : "=r"(r) : "m"(X[i]) : "xmm0"); h = mix(h, r);
        __asm__ volatile("movdqu %1, %%xmm0\n\tpextrw $5, %%xmm0, %k0" : "=r"(r) : "m"(X[i]) : "xmm0"); h = mix(h, r);
        __asm__ volatile("movdqu %1, %%xmm0\n\tpextrd $2, %%xmm0, %k0" : "=r"(r) : "m"(X[i]) : "xmm0"); h = mix(h, r);
        __asm__ volatile("movdqu %1, %%xmm0\n\tmovq %%xmm0, %0" : "=r"(r) : "m"(X[i]) : "xmm0"); h = mix(h, r);
        __asm__ volatile("movdqu %1, %%xmm0\n\tptest %%xmm0, %%xmm0\n\tpushfq\n\tpopq %0" : "=r"(r) : "m"(X[i]) : "xmm0", "cc"); h = mix(h, r & (ZF | CF));
        v128 o = X[i];
        __asm__ volatile("movdqu %0, %%xmm0\n\tcvtsi2sdq %1, %%xmm0\n\tmovdqu %%xmm0, %0" : "+m"(o) : "r"(X[(i + 3) % NX].lo) : "xmm0"); h = mix(h, o.lo); h = mix(h, o.hi);
        __asm__ volatile("movdqu %0, %%xmm0\n\tcvtsi2ssl %k1, %%xmm0\n\tmovdqu %%xmm0, %0" : "+m"(o) : "r"(X[(i + 5) % NX].hi) : "xmm0"); h = mix(h, o.lo); h = mix(h, o.hi);
        __asm__ volatile("movdqu %0, %%xmm0\n\tmovd %k1, %%xmm0\n\tmovdqu %%xmm0, %0" : "+m"(o) : "r"(X[(i + 1) % NX].lo) : "xmm0"); h = mix(h, o.lo); h = mix(h, o.hi);
        __asm__ volatile("movdqu %0, %%xmm0\n\tmovss %1, %%xmm0\n\tmovdqu %%xmm0, %0" : "+m"(o) : "m"(X[(i + 2) % NX]) : "xmm0"); h = mix(h, o.lo); h = mix(h, o.hi);
        __asm__ volatile("movdqu %0, %%xmm0\n\tmovhps %1, %%xmm0\n\tmovdqu %%xmm0, %0" : "+m"(o) : "m"(X[(i + 4) % NX].lo) : "xmm0"); h = mix(h, o.lo); h = mix(h, o.hi);
    }
    report("sse_scalar_misc", h);
}

GUEST_MAIN {
    init_x();
    add64(); add32(); add16(); add8(); sub64(); sub32(); sub16(); sub8();
    adc064(); adc032(); adc016(); adc08(); adc164(); adc132(); adc116(); adc18();
    sbb064(); sbb032(); sbb016(); sbb08(); sbb164(); sbb132(); sbb116(); sbb18();
    and64(); and32(); and16(); and8(); or64(); or32(); or16(); or8(); xor64(); xor32(); xor16(); xor8();
    cmp64(); cmp32(); cmp16(); cmp8(); test64(); test32(); test16(); test8();
    imul2_64(); imul2_32(); imul2_16();
    shl64(); shl32(); shl16(); shl8(); shr64(); shr32(); shr16(); shr8(); sar64(); sar32(); sar16(); sar8();
    rol64(); rol32(); rol16(); rol8(); ror64(); ror32(); ror16(); ror8();
    shld64(); shld32(); shrd64(); shrd32();
    inc64(); inc32(); inc16(); inc8(); dec64(); dec32(); dec16(); dec8(); neg64(); neg32(); neg16(); neg8(); not64(); not32(); not16(); not8();
    bswap64(); bswap32();
    mul64(); mul32(); mul16(); mul8(); imul64(); imul32(); imul16(); imul8();
    divs(); bits(); conds(); atomics(); strings();
    addps(); subps(); mulps(); divps(); minps(); maxps(); addpd(); mulpd(); divpd(); minpd(); maxpd();
    addss(); subsd(); mulss(); divsd(); sqrtss(); sqrtpd(); minss(); maxsd(); andps(); andnps(); orps(); xorps();
    unpcklps(); unpckhps(); unpcklpd(); unpckhpd(); punpcklbw(); punpckhwd(); punpckldq(); punpckhqdq();
    paddb(); paddw(); paddd(); paddq(); psubb(); psubd(); paddsw(); psubusb(); paddusw(); psubsb();
    pcmpeqb(); pcmpeqd(); pcmpgtb(); pcmpgtw(); pcmpgtd(); pminub(); pmaxsw(); pminsd(); pmaxud();
    pmullw(); pmulld(); pmuludq(); pmulhw(); pmulhuw(); pmaddwd(); psadbw(); pavgb(); packsswb(); packuswb(); packssdw(); packusdw();
    pshufb(); psllw_x(); psrld_x(); psraw_x(); psrlq_x();
    cvtdq2ps(); cvttps2dq(); cvtps2dq(); cvtps2pd(); cvtpd2ps(); cvttpd2dq(); cvtdq2pd(); cvtss2sd(); cvtsd2ss();
    movss_rr(); movsd_rr(); movhlps(); movlhps(); movq_rr(); haddps(); movddup(); movshdup(); pabsw(); ptest_like();
    shufps(); shufpd(); pshufd(); pshuflw(); pshufhw();
    cmpps0(); cmpps1(); cmpps2(); cmpps3(); cmpps4(); cmpps5(); cmpps6(); cmpps7(); cmpsd1();
    pslld_i(); psrlw_i(); psrad_i(); pslldq_i(); psrldq_i(); palignr(); blendps(); pblendw(); insertps(); dpps();
    roundps(); roundsd(); roundss0(); roundpd3(); pmovzxbw(); pmovsxwd(); pmovsxdq(); pinsrw(); blendvps();
    sse_scalar();
    out("done\n");
    GUEST_EXIT(0);
}
