#!/usr/bin/env bash
# Uji diferensial M1 (pointer fungsi, virtual call, callback, tail call, jump table, pointer impor)
# atas PE sintetis milik proyek: x86-64 asli vs hasil rekompilasi (host, dan ARM64 dengan --device).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; P="$HERE/.."
OUT="${OUT:-$P/../../build/native_poc/m1}"; ADB="${ADB:-adb}"; PY="${PYTHON:-python3}"
NDK_BIN="${NDK_BIN:-${ANDROID_HOME:-$HOME/Android/Sdk}/ndk/27.2.12479018/toolchains/llvm/prebuilt/linux-x86_64/bin}"
"$HERE/build_m1.sh" "$OUT"
ROOTS=$("$PY" -c "import pefile,sys;p=pefile.PE(sys.argv[1]);print(' '.join(hex(p.OPTIONAL_HEADER.ImageBase+e.address) for e in p.DIRECTORY_ENTRY_EXPORT.symbols))" "$OUT/m1_test.exe")
"$PY" "$P/x64recomp.py" --any-pe "$OUT/m1_test.exe" "$OUT/m1_recomp.c" $ROOTS
CF=(-O1 -ffp-contract=off -fno-fast-math -Wall -Wno-unused-label -Wno-misleading-indentation -I"$P" -I"$HERE")
cc "${CF[@]}" -o "$OUT/m1_ref" "$HERE/m1_ref.c" "$P/recomp_rt.c"
cc "${CF[@]}" -o "$OUT/m1_rec" "$HERE/m1_rec.c" "$P/recomp_rt.c" "$OUT/m1_recomp.c" -lm
"$NDK_BIN/aarch64-linux-android29-clang" "${CF[@]}" -fPIE -pie -o "$OUT/m1_rec_arm64" "$HERE/m1_rec.c" "$P/recomp_rt.c" "$OUT/m1_recomp.c" -lm
"$OUT/m1_ref" "$OUT/m1_test.exe" > "$OUT/ref.txt"
"$OUT/m1_rec" "$OUT/m1_test.exe" > "$OUT/host.txt"
diff "$OUT/ref.txt" "$OUT/host.txt"; echo "host: identik"
if "$OUT/m1_rec" "$OUT/m1_test.exe" --bad 2> "$OUT/bad.txt"; then echo "GAGAL: target tengah fungsi tidak di-trap"; exit 1; fi
grep -q "BUKAN awal fungsi" "$OUT/bad.txt" && echo "negatif: target tengah fungsi -> TRAP dengan klasifikasi"
if [[ "${1:-}" == "--device" ]]; then
    "$ADB" push "$OUT/m1_rec_arm64" /data/local/tmp/nscm_m1 >/dev/null
    "$ADB" push "$OUT/m1_test.exe" /data/local/tmp/nscm_m1_test.exe >/dev/null
    "$ADB" shell "chmod 755 /data/local/tmp/nscm_m1 && /data/local/tmp/nscm_m1 /data/local/tmp/nscm_m1_test.exe" | tr -d '\r' > "$OUT/device.txt"
    diff "$OUT/ref.txt" "$OUT/device.txt"; echo "perangkat ARM64: identik"
    "$ADB" shell "/data/local/tmp/nscm_m1 /data/local/tmp/nscm_m1_test.exe --bad; echo exit=\$?" 2>&1 | tr -d '\r' | grep -E "TRAP|exit="
fi
tail -1 "$OUT/ref.txt"
