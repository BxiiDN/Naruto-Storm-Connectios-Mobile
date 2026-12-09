// PE uji sintetis untuk M1 (pemanggilan tidak langsung). Kode milik proyek, bukan kode game.
// Dikompilasi clang --target=x86_64-pc-windows-msvc (ABI MSVC: vtable, ms_abi, .pdata).
typedef unsigned long long u64;
#define NI __attribute__((noinline))
#define EXPORT extern "C" __declspec(dllexport)

extern "C" __declspec(dllimport) u64 ext_mix(u64 a, u64 b);   // impor dari ext.dll (disediakan harness)

static u64 rotl(u64 x, int r) { return (x << r) | (x >> (64 - r)); }

// ---- pointer fungsi (tabel di .rdata, call/jmp [tabel + idx*8]) ----
NI static u64 op_add(u64 a, u64 b) { return a + b; }
NI static u64 op_xor(u64 a, u64 b) { return a ^ (b * 0x9E3779B97F4A7C15ull); }
NI static u64 op_mul(u64 a, u64 b) { return (a | 1) * (b | 3); }
NI static u64 op_rot(u64 a, u64 b) { return rotl(a, (int)(b & 63) | 1) - b; }
static u64 (*const volatile OPS[4])(u64, u64) = { op_add, op_xor, op_mul, op_rot };

EXPORT u64 t_fptr(u64 a, u64 b) {
    u64 acc = 0;
    for (u64 k = 0; k < 8; k++) acc = OPS[(a >> (2 * k)) & 3](acc ^ a, b + k) + acc;   // call [rax+rcx*8]
    return acc;
}

// ---- virtual call (vtable MSVC, objek dibuat di stack) ----
struct Shape {
    virtual u64 area(u64 k) const = 0;
    virtual u64 grow(u64 k) = 0;
    virtual u64 id() const { return 7; }          // leaf tanpa .pdata
    u64 v;
};
struct Sq : Shape { u64 area(u64 k) const override { return v * v + k; } u64 grow(u64 k) override { v += k; return v; } };
struct Tri : Shape { u64 area(u64 k) const override { return (v * (v + 1)) / 2 ^ k; } u64 grow(u64 k) override { v = rotl(v, 3) + k; return v; } u64 id() const override { return 9; } };
struct Mix : Tri { u64 area(u64 k) const override { return Tri::area(k) * 3 + id(); } };

NI static u64 use_shape(Shape *s, u64 k) { return s->area(k) + s->grow(k) * 5 + s->id(); }
NI static u64 tail_virtual(Shape *s, u64 k) { return s->grow(k ^ 0x55); }            // jmp [rax+N]

EXPORT u64 t_virtual(u64 a, u64 b) {
    Sq q; Tri t; Mix m;
    q.v = a; t.v = b; m.v = a ^ b;
    Shape *all[3] = { &q, &t, &m };
    u64 acc = 0;
    for (u64 k = 0; k < 9; k++) { Shape *s = all[(a + k * b) % 3]; acc += use_shape(s, k) ^ tail_virtual(s, acc); }
    return acc;
}

// ---- callback (pointer fungsi sebagai argumen, termasuk pointer ke impor) ----
NI static u64 fold(u64 n, u64 seed, u64 (*cb)(u64, u64)) {
    u64 acc = seed;
    for (u64 i = 0; i < n; i++) acc = cb(acc, i);
    return acc;
}
NI static u64 cb_a(u64 acc, u64 i) { return acc * 31 + i; }
NI static u64 cb_b(u64 acc, u64 i) { return rotl(acc ^ i, 13); }
EXPORT u64 t_callback(u64 a, u64 b) {
    u64 (*cb)(u64, u64);
    switch (a & 3) { case 0: cb = cb_a; break; case 1: cb = cb_b; break; case 2: cb = op_mul; break; default: cb = ext_mix; }
    return fold((b & 31) + 1, a, cb);
}

// ---- tail call tidak langsung (jmp reg / jmp [mem]) dan rantai tail call langsung ----
NI static u64 h0(u64 x) { return x * 3; }
NI static u64 h1(u64 x) { return x ^ 0xA5A5A5A5A5A5A5A5ull; }
NI static u64 h2(u64 x) { return rotl(x, 17); }
NI static u64 h3(u64 x) { return ~x + 11; }
NI static u64 h4(u64 x) { return x >> 3 | 1; }
static u64 (*const volatile H[5])(u64) = { h0, h1, h2, h3, h4 };
NI static u64 dispatch_tail(u64 sel, u64 x) { return H[sel % 5](x); }
NI static u64 chain_b(u64 n, u64 x);
NI static u64 chain_a(u64 n, u64 x) { if (!n) return x; return chain_b(n - 1, x * 7 + 1); }
NI static u64 chain_b(u64 n, u64 x) { if (!n) return x ^ 0xFF; return chain_a(n - 1, x + 13); }
EXPORT u64 t_tail(u64 a, u64 b) { return dispatch_tail(a, b) + chain_a(a & 15, b); }

// ---- jump table pola clang (tabel relatif) ----
NI static u64 sink(u64 x) { return x + 1; }
EXPORT u64 t_switch_clang(u64 a, u64 b) {
    switch (a % 13) {
    case 0: return sink(b) * 2;
    case 1: return sink(b ^ 1) + 7;
    case 2: return h2(b) - 3;
    case 3: return h1(b + a);
    case 4: return sink(b) << 3;
    case 5: return h3(b) ^ a;
    case 6: return h0(b) + h4(a);
    case 7: return sink(a * b);
    case 8: return h2(a) | 1;
    case 9: return b - sink(a);
    case 10: return h1(b) * 5;
    default: return 99 + b;
    }
}

// ---- dari asm: pola MSVC ----
extern "C" u64 msvc_switch(u64 a, u64 b);
extern "C" u64 msvc_switch_byte(u64 a, u64 b);
extern "C" u64 msvc_import_ptr(u64 a, u64 b);
EXPORT u64 t_switch_msvc(u64 a, u64 b) { return msvc_switch(a, b); }
EXPORT u64 t_switch_msvc_byte(u64 a, u64 b) { return msvc_switch_byte(a, b); }
EXPORT u64 t_import_ptr(u64 a, u64 b) { return msvc_import_ptr(a, b); }

// ---- negatif: target di tengah fungsi (harus TRAP di hasil rekompilasi) ----
EXPORT u64 t_bad_target(u64 a, u64 b) {
    u64 (*f)(u64, u64) = (u64 (*)(u64, u64))((const char *)OPS[0] + 1 + (a & 0));
    return f(a, b);
}
