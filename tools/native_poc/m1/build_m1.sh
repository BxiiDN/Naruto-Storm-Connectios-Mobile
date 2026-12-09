#!/usr/bin/env bash
# Bangun PE uji sintetis M1: m1_test.exe (ImageBase 0x140000000, .pdata, .reloc, impor ext.dll!ext_mix).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; OUT="${1:?folder keluaran}"
mkdir -p "$OUT"
T=--target=x86_64-pc-windows-msvc
clang++ $T -O2 -mgeneral-regs-only -fno-exceptions -fno-rtti -fno-builtin -c "$HERE/m1_test.cpp" -o "$OUT/m1_test.o"
clang $T -c "$HERE/m1_msvc.s" -o "$OUT/m1_msvc.o"
clang $T -c "$HERE/m2_ops.s" -o "$OUT/m2_ops.o"
clang $T -c "$HERE/m2_fp.s" -o "$OUT/m2_fp.o"
clang $T -c "$HERE/m2_packed.s" -o "$OUT/m2_packed.o"
llvm-dlltool -m i386:x86-64 -d "$HERE/ext.def" -l "$OUT/ext.lib"
lld-link /nologo /entry:t_fptr /subsystem:console /nodefaultlib /base:0x140000000 /dynamicbase \
    /export:m2_cmpxchg /export:m2_xchg_xadd /export:m2_bt /export:m2_sbb_adc /export:m2_rot /export:m2_mul \
    /export:m2_sse /export:m2_gs /export:m2_misaligned /export:m2_fp32 /export:m2_fp64 /export:m2_cvt /export:m2_packed_mov /export:m2_packed_fp /export:m2_int_misc \
    /out:"$OUT/m1_test.exe" "$OUT/m1_test.o" "$OUT/m1_msvc.o" "$OUT/m2_ops.o" "$OUT/m2_fp.o" "$OUT/m2_packed.o" "$OUT/ext.lib"
