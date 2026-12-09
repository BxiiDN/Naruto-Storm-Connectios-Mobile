#!/usr/bin/env bash
# Startup CRT asli NSUNSC.exe: x86-64 asli vs hasil rekompilasi (host, dan Pad 6 dengan --device).
#   run_start.sh NSUNSC.exe N [--device]     N = jumlah initializer __xc yang dijalankan sebelum titik pemeriksaan
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; P="$HERE/.."
EXE="${1:?path NSUNSC.exe}"; N="${2:-0}"
OUT="${OUT:-$P/../../build/native_poc/start}"; ADB="${ADB:-adb}"; PY="${PYTHON:-python3}"
NDK_BIN="${NDK_BIN:-${ANDROID_HOME:-$HOME/Android/Sdk}/ndk/27.2.12479018/toolchains/llvm/prebuilt/linux-x86_64/bin}"
mkdir -p "$OUT"
[[ -s "$OUT/cpu_sites.txt" ]] || llvm-objdump -d --no-show-raw-insn "$EXE" | grep -E $'\t(cpuid|xgetbv|rdtsc|rdtscp)\\s*$' | awk -F: '{print "0x"$1}' > "$OUT/cpu_sites.txt"
"$PY" "$HERE/crt_roots.py" "$EXE" "$N" > "$OUT/roots.txt"
touch "$OUT/found_roots.txt"
CF=(-O1 -ffp-contract=off -fno-fast-math -w -I"$P" -I"$P/w32" -I"$HERE")
cc "${CF[@]}" -masm=intel -o "$OUT/start_ref" "$HERE/init_ref.c" "$P/w32/w32_ref.c" "$P/w32/w32.c" "$P/recomp_rt.c" -lm
cc "${CF[@]}" -c -o "$OUT/rt.o" "$P/recomp_rt.c"; cc "${CF[@]}" -c -o "$OUT/w32.o" "$P/w32/w32.c"
cc "${CF[@]}" -c -o "$OUT/w32_rec.o" "$P/w32/w32_rec.c"; cc "${CF[@]}" -c -o "$OUT/init_rec.o" "$HERE/init_rec.c"
export NSCM_XC_LIMIT="$N"
set +e
"$OUT/start_ref" "$EXE" start "$OUT/cpu_sites.txt" > "$OUT/ref.txt" 2> "$OUT/ref.err"; echo "referensi x86 asli: exit $?"; grep -v "^\[game" "$OUT/ref.err" | tail -3
# Rekompilasi statis dengan penemuan akar saat build: lifter mengikuti panggilan langsung + pointer fungsi
# (lea), TIDAK memasukkan seluruh isi vtable. Dispatch ke awal fungsi game yang belum direkompilasi -> trap
# (alamat pemanggil & tujuan); skrip menambahkan tujuan sebagai akar dan merekompilasi. Tanpa interpreter/JIT.
for it in $(seq 1 "${MAX_ITER:-60}"); do
    cat "$OUT/roots.txt" "$OUT/found_roots.txt" > "$OUT/all_roots.txt"
    "$PY" "$P/x64recomp.py" --partial --no-tables --stop 0x1406110d0 --roots-file "$OUT/all_roots.txt" "$EXE" "$OUT/start_recomp.c" | tail -1 > "$OUT/lift.txt"
    cc "${CF[@]}" -O0 -c -o "$OUT/start_recomp.o" "$OUT/start_recomp.c" && cc -o "$OUT/start_rec" "$OUT/init_rec.o" "$OUT/w32_rec.o" "$OUT/w32.o" "$OUT/rt.o" "$OUT/start_recomp.o" -lm
    "$OUT/start_rec" "$EXE" start > "$OUT/host.txt" 2> "$OUT/host.err"; rc=$?
    t=$(grep -oE "tujuan 0x[0-9a-f]+ \((awal fungsi game|fungsi game \(alamatnya|fungsi ekspor)" "$OUT/host.err" | head -1 | awk '{print $2}')
    if [[ $rc -ne 0 && -n "$t" ]]; then
        if grep -q "^$t " "$OUT/found_roots.txt"; then echo "akar $t sudah ada tapi tetap gagal" >&2; break; fi
        echo "$t  # ditemukan iterasi $it" >> "$OUT/found_roots.txt"
        "$PY" "$HERE/expand_root.py" "$EXE" "$t" >> "$OUT/found_roots.txt"; continue
    fi
    break
done
echo "rekompilasi: $(cat "$OUT/lift.txt")"; echo "akar ditemukan saat build: $(wc -l < "$OUT/found_roots.txt")"
echo "rekompilasi host: exit $rc"; grep -v "^\[game" "$OUT/host.err" | tail -12
set -e
if [[ ! -s "$OUT/ref.txt" || ! -s "$OUT/host.txt" ]]; then echo "host: tidak ada state untuk dibandingkan (trap sebelum titik pemeriksaan)";
elif diff -q "$OUT/ref.txt" "$OUT/host.txt" >/dev/null; then echo "host: state IDENTIK"; else echo "host: state BERBEDA"; diff "$OUT/ref.txt" "$OUT/host.txt" | head -20; fi
if [[ "${3:-}" == "--device" ]]; then
    "$NDK_BIN/aarch64-linux-android29-clang" "${CF[@]}" -fPIE -pie -o "$OUT/start_arm64" "$HERE/init_rec.c" "$P/w32/w32_rec.c" "$P/w32/w32.c" "$P/recomp_rt.c" "$OUT/start_recomp.c" -lm
    "$ADB" push "$OUT/start_arm64" /data/local/tmp/nscm_start >/dev/null
    "$ADB" shell "chmod 755 /data/local/tmp/nscm_start; NSCM_XC_LIMIT=$N /data/local/tmp/nscm_start /storage/emulated/0/NSConnection/NSUNSC.exe start > /data/local/tmp/nscm_start.txt 2>/data/local/tmp/nscm_start.err; echo exit=\$?; grep -v '^\[game' /data/local/tmp/nscm_start.err | tail -3" | tr -d '\r'
    "$ADB" pull /data/local/tmp/nscm_start.txt "$OUT/device.txt" >/dev/null
    if diff -q "$OUT/ref.txt" "$OUT/device.txt" >/dev/null; then echo "Pad 6 ARM64: state IDENTIK"; else echo "Pad 6 ARM64: state BERBEDA"; diff "$OUT/ref.txt" "$OUT/device.txt" | head; fi
fi
grep -E "^(STOP|PROGRESS|SUMMARY)" "$OUT/ref.txt" || true
