#!/usr/bin/env bash
# Uji end-to-end static recompilation:
#   program Windows x86-64 (dibangun di sini dengan clang + lld-link, tanpa CRT)
#   → nscm-recomp → C → runtime native → dijalankan di host x86-64 dan ARM64.
# ARM64 dijalankan dengan qemu-aarch64 HANYA sebagai alat uji di mesin build (bukan bagian runtime).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
OUT="${1:-$ROOT/build/recomp-tests}"
NDK="${ANDROID_NDK:-${ANDROID_HOME:-/opt/android-sdk}/ndk/27.2.12479018}"
TC="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin"
CC_HOST="${CC_HOST:-clang}"
QEMU="${QEMU:-$(command -v qemu-aarch64-static || command -v qemu-aarch64 || true)}"
mkdir -p "$OUT"

echo "== tool"
cmake -S "$ROOT/recomp" -B "$OUT/cmake" -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER="$CC_HOST" -DCMAKE_CXX_COMPILER="${CXX_HOST:-clang++}" >/dev/null
cmake --build "$OUT/cmake" -j"${JOBS:-2}" >/dev/null
RECOMP="$OUT/cmake/nscm-recomp"

echo "== guest import lib"
"$TC/llvm-dlltool" -m i386:x86-64 -d "$HERE/kernel32.def" -l "$OUT/kernel32.lib"

# Unwind tables (.pdata) seperti EXE MSVC sungguhan; satu varian sengaja tanpa .pdata.
GUEST_FLAGS="--target=x86_64-pc-windows-msvc -fno-stack-protector -mno-stack-arg-probe -fno-exceptions -ffreestanding -fasynchronous-unwind-tables -I$HERE/guest"
"$TC/clang" $GUEST_FLAGS -O2 -fno-builtin -c "$HERE/guest/guest_rt.c" -o "$OUT/guest_rt.obj"

RT_SRC="$ROOT/recomp/runtime/src/rt_core.c $ROOT/recomp/runtime/src/loader.c $ROOT/recomp/runtime/src/vfs.c $ROOT/recomp/runtime/src/win32_kernel32.c $HERE/host_main.c"
RT_INC="-I$ROOT/recomp/runtime/include"

# Data uji VFS
DATA="$OUT/data"
rm -rf "$DATA"; mkdir -p "$DATA/game/data/chara" "$DATA/modA/data/chara" "$DATA/modB/data"
printf 'config-game' > "$DATA/game/data/config.txt"
printf 'naruto-game' > "$DATA/game/data/chara/naruto.txt"
printf 'only-game' > "$DATA/game/data/only_game.txt"
printf 'config-modA' > "$DATA/modA/data/config.txt"
printf 'naruto-modA' > "$DATA/modA/data/chara/Naruto.txt"
printf 'config-modB' > "$DATA/modB/data/CONFIG.TXT"

fail=0
check() {  # name expected actual
    if diff -u "$2" "$3" > "$3.diff"; then echo "   OK   $1"; else echo "   FAIL $1 (lihat $3.diff)"; fail=1; fi
}

run_variant() {  # test optname cflags
    local t=$1 v=$2 flags=$3
    local exe="$OUT/$t-$v/$t.exe" gen="$OUT/$t-$v/gen"
    mkdir -p "$OUT/$t-$v"
    "$TC/clang" $GUEST_FLAGS $flags -c "$HERE/guest/$t.c" -o "$OUT/$t-$v/$t.obj"
    "$TC/lld-link" /nologo /nodefaultlib /entry:start /subsystem:console /out:"$exe" "$OUT/$t-$v/$t.obj" "$OUT/guest_rt.obj" "$OUT/kernel32.lib"
    "$RECOMP" "$exe" --out "$gen" 2>&1 | grep -v "^laporan" | sed 's/^/   /'
    echo "   .pdata: $(grep -o '"pdataEntries": [0-9]*' "$gen/report.json" | grep -o '[0-9]*$') entri"
    local srcs; srcs=$(sed "s|^|$gen/|" "$gen/sources.txt" | tr '\n' ' ')
    "$CC_HOST" -O2 -w $RT_INC -I"$gen" -mcx16 $RT_SRC $srcs -o "$OUT/$t-$v/run_x86_64" -lm
    "$TC/aarch64-linux-android29-clang" -O2 -w -static $RT_INC -I"$gen" $RT_SRC $srcs -o "$OUT/$t-$v/run_arm64" -lm
    local expected="$OUT/$t.expected"
    [ -f "$HERE/expected/$t.txt" ] && expected="$HERE/expected/$t.txt"
    for arch in x86_64 arm64; do
        local save="$OUT/$t-$v/save-$arch"; rm -rf "$save"
        local cmd=("$OUT/$t-$v/run_$arch" "$exe" "$DATA/game" "$save" "$DATA/modA" "$DATA/modB")
        if [ "$arch" = arm64 ]; then
            [ -n "$QEMU" ] || { echo "   SKIP $t-$v arm64 (qemu-aarch64 tidak ada)"; continue; }
            cmd=("$QEMU" "${cmd[@]}")
        fi
        "${cmd[@]}" > "$OUT/$t-$v/out_$arch.txt" 2> "$OUT/$t-$v/log_$arch.txt" || true
        check "$t-$v $arch" "$expected" "$OUT/$t-$v/out_$arch.txt"
        if [ "$t" = t_core ] && [ "$v" = O2 ]; then
            NSCM_FORCE_RELOC=1 "${cmd[@]}" > "$OUT/$t-$v/out_${arch}_reloc.txt" 2> "$OUT/$t-$v/log_${arch}_reloc.txt" || true
            grep -q "relokasi" "$OUT/$t-$v/log_${arch}_reloc.txt" || { echo "   FAIL relokasi tidak terjadi"; fail=1; }
            check "$t-$v $arch (image direlokasi)" "$expected" "$OUT/$t-$v/out_${arch}_reloc.txt"
        fi
        if [ "$t" = t_files ]; then
            [ "$(cat "$DATA/game/data/only_game.txt")" = only-game ] || { echo "   FAIL file game asli berubah!"; fail=1; }
            [ -f "$save/profile/Documents/NSCM/save01.dat" ] || { echo "   FAIL save tidak ada di profil"; fail=1; }
            [ "$(cat "$save/gamedir/data/only_game.txt")" = only-game+patched ] || { echo "   FAIL copy-on-write"; fail=1; }
        fi
    done
}

echo "== referensi native (x86-64 asli)"
for t in t_core t_insn; do
    "$CC_HOST" -O1 -w -mno-red-zone -I"$HERE/guest" "$HERE/guest/$t.c" -o "$OUT/${t}_native" -lm
    { "$OUT/${t}_native"; echo "[exit $?]"; } > "$OUT/$t.expected" || true
done

echo "== rekompilasi & jalankan"
run_variant t_core O0 "-O0"
run_variant t_core O2 "-O2"
run_variant t_core O2-nopdata "-O2 -fno-asynchronous-unwind-tables"
run_variant t_core O2-sse41 "-O2 -msse4.1 -mpopcnt"
run_variant t_files O2 "-O2"
run_variant t_insn O1 "-O1"

if [ $fail = 0 ]; then echo "SEMUA LULUS"; else echo "ADA YANG GAGAL"; exit 1; fi
