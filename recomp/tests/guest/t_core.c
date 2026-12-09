/*
 * Uji inti rekompilasi: aritmetika 8/16/32/64-bit, flag, pembagian, geser/rotasi, switch (jump table),
 * pointer fungsi, rekursi, salinan struct, floating point SSE, loop yang divektorkan compiler.
 * Hasil harus identik dengan build native dari sumber yang sama.
 */
#include "guest.h"

/* volatile mencegah compiler menghitung semuanya saat kompilasi. */
static volatile int64_t seed_a = 1234567, seed_b = -98765;
static volatile uint32_t seed_c = 0xDEADBEEF;
static volatile double seed_d = 3.75, seed_e = -0.125;

static uint8_t sieve[4096];
static int32_t arr[512];
static float farr[256];
static uint8_t bytes[1024];

typedef int64_t (*binop)(int64_t, int64_t);
static int64_t op_add(int64_t a, int64_t b) { return a + b; }
static int64_t op_sub(int64_t a, int64_t b) { return a - b; }
static int64_t op_mul(int64_t a, int64_t b) { return a * b; }
static int64_t op_div(int64_t a, int64_t b) { return b ? a / b : 0; }
static int64_t op_mod(int64_t a, int64_t b) { return b ? a % b : 0; }
static int64_t op_xor(int64_t a, int64_t b) { return a ^ b; }
static binop ops[] = {op_add, op_sub, op_mul, op_div, op_mod, op_xor};

__attribute__((noinline)) static int classify(int v) {
    switch (v) {
    case 0: return 11; case 1: return 23; case 2: return 37; case 3: return 41;
    case 4: return 59; case 5: return 61; case 6: return 79; case 7: return 83;
    case 8: return 97; case 9: return 101; case 10: return 113; case 11: return 127;
    default: return -1;
    }
}

__attribute__((noinline)) static uint64_t fib(uint32_t n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
__attribute__((noinline)) static uint32_t ackermann(uint32_t m, uint32_t n) {
    if (!m) return n + 1;
    if (!n) return ackermann(m - 1, 1);
    return ackermann(m - 1, ackermann(m, n - 1));
}

typedef int (*cmpfn)(const void*, const void*);
static int cmp_i32(const void* a, const void* b) { int32_t x = *(const int32_t*)a, y = *(const int32_t*)b; return (x > y) - (x < y); }
__attribute__((noinline)) static void sort_i32(int32_t* v, int n, cmpfn cmp) {
    for (int i = 1; i < n; i++) {
        int32_t key = v[i]; int j = i - 1;
        while (j >= 0 && cmp(&v[j], &key) > 0) { v[j + 1] = v[j]; j--; }
        v[j + 1] = key;
    }
}

struct big { int64_t a[24]; double d[8]; char name[40]; };
__attribute__((noinline)) static struct big make_big(int64_t s) {
    struct big b;
    for (int i = 0; i < 24; i++) b.a[i] = s * (i + 1) - i * i;
    for (int i = 0; i < 8; i++) b.d[i] = (double)s / (i + 2);
    for (int i = 0; i < 39; i++) b.name[i] = (char)('a' + (s + i) % 26);
    b.name[39] = 0;
    return b;
}

static uint32_t fnv1a(const uint8_t* p, size_t n) { uint32_t h = 2166136261u; while (n--) { h ^= *p++; h *= 16777619u; } return h; }

__attribute__((noinline)) static double newton_sqrt(double x) { double r = x / 2; for (int i = 0; i < 30; i++) r = 0.5 * (r + x / r); return r; }

GUEST_MAIN {
    int64_t a = seed_a, b = seed_b;
    uint32_t c = seed_c;
    out("== integer ==\n");
    kv("add", a + b); kv("sub", a - b); kv("mul", a * b);
    kv("div", a / b); kv("mod", a % b); kv("udiv", (int64_t)((uint64_t)a / 7u)); kv("umod", (int64_t)((uint64_t)a % 7u));
    kv("neg_div", (-a) / 13); kv("neg_mod", (-a) % 13);
    kv("i32div", (int32_t)c / -3); kv("u32div", c / 3u);
    kvx("mulhi", (uint64_t)(((unsigned __int128)(uint64_t)a * (uint64_t)0x9E3779B97F4A7C15ull) >> 64));
    kvx("smulhi", (uint64_t)(((__int128)a * (__int128)b * 1000003) >> 32));
    kvx("shl", (uint64_t)a << 13); kvx("shr", (uint64_t)b >> 7); kv("sar", b >> 5);
    kvx("rol32", (c << 7) | (c >> 25)); kvx("ror64", ((uint64_t)a >> 9) | ((uint64_t)a << 55));
    kvx("u8", (uint8_t)(c + 200)); kvx("u16", (uint16_t)(c * 3)); kv("s8", (int8_t)(c ^ 0x5A)); kv("s16", (int16_t)(c >> 3));
    kv("clz", __builtin_clzll((uint64_t)a)); kv("ctz", __builtin_ctzll((uint64_t)b)); kv("pop", __builtin_popcountll((uint64_t)a ^ (uint64_t)b));
    kvx("bswap", __builtin_bswap32(c));
    kv("cmp_lt", a < b); kv("cmp_ult", (uint64_t)a < (uint64_t)b); kv("min", a < b ? a : b); kv("max", a > b ? a : b);
    int64_t acc = 0;
    for (int i = 0; i < 1000; i++) {
        uint32_t x = c * (uint32_t)i + 0x9E37u;
        acc += (x & 1) ? (int64_t)(x >> 3) : -(int64_t)(x % 97);
        acc ^= (int64_t)(int8_t)x;
        if ((int16_t)x < 0) acc += 3;
    }
    kv("loop_acc", acc);

    out("== control ==\n");
    int64_t cs = 0;
    for (int i = -2; i < 14; i++) cs = cs * 3 + classify(i);
    kv("switch", cs);
    for (int i = 0; i < 6; i++) { out("op"); out_i64(i); out("="); out_i64(ops[i](a, b + 17)); out("\n"); }
    kv("fib20", (int64_t)fib(20));
    kv("ack23", ackermann(2, 3));
    int primes = 0;
    for (int i = 2; i < 4096; i++) sieve[i] = 1;
    for (int i = 2; i * i < 4096; i++) if (sieve[i]) for (int j = i * i; j < 4096; j += i) sieve[j] = 0;
    for (int i = 0; i < 4096; i++) primes += sieve[i];
    kv("primes", primes);
    uint64_t collatz_max = 0;
    for (uint64_t s = 1; s < 3000; s++) { uint64_t n = s, k = 0; while (n != 1) { n = (n & 1) ? 3 * n + 1 : n / 2; k++; } if (k > collatz_max) collatz_max = k; }
    kv("collatz", (int64_t)collatz_max);

    out("== memory ==\n");
    for (int i = 0; i < 512; i++) arr[i] = (int32_t)((c >> (i & 15)) * 2654435761u + (uint32_t)i);
    sort_i32(arr, 512, cmp_i32);
    kv("sorted0", arr[0]); kv("sorted511", arr[511]);
    int64_t vsum = 0;
    for (int i = 0; i < 512; i++) vsum += arr[i];
    kv("vsum", vsum);
    struct big bg = make_big(a);
    struct big copy = bg;
    copy.a[3] += 1;
    kv("big_a3", copy.a[3]); kv("big_a23", bg.a[23]); out("big_name="); out(bg.name); out("\n");
    kvf("big_d5", bg.d[5]);
    for (int i = 0; i < 1024; i++) bytes[i] = (uint8_t)(i * 7 + c);
    kvx("fnv", fnv1a(bytes, sizeof bytes));
    int found = -1;
    for (int i = 0; i < 1024; i++) if (bytes[i] == (uint8_t)(c >> 8)) { found = i; break; }
    kv("find", found);

    out("== float ==\n");
    double d = seed_d, e = seed_e;
    kvf("fadd", d + e); kvf("fmul", d * e); kvf("fdiv", d / e); kvf("fsqrt", __builtin_sqrt(d * 10));
    kvf("newton", newton_sqrt(2.0));
    kv("f2i", (int64_t)(d * 1000.7)); kv("f2i_neg", (int64_t)(e * 999.9)); kvf("i2f", (double)a / 3.0);
    float fs = (float)d, ft = (float)e;
    kvf("float_ops", (double)(fs * ft + fs / 3.0f - ft));
    kv("fcmp", (d > e) * 4 + (d == d) * 2 + (e < 0));
    double z = 0.0, nan = z / z;
    kv("nan_cmp", (nan == nan) + 2 * (nan < 1.0) + 4 * (nan != nan));
    double h = 0;
    for (int i = 1; i <= 200; i++) h += 1.0 / i;
    kvf("harmonic", h);
    for (int i = 0; i < 256; i++) farr[i] = (float)i * 0.5f - 17.25f;
    float fsum = 0;
    for (int i = 0; i < 256; i++) fsum += farr[i] * farr[i] * 0.001f;
    kvf("fvec", (double)fsum);
    uint32_t fbits; float fb = (float)e; __builtin_memcpy(&fbits, &fb, 4); kvx("fbits", fbits);
    out("== done ==\n");
    GUEST_EXIT((uint32_t)(primes & 0x7f));
}
