#!/usr/bin/env bash
# Bukti konsep jalur native: rekompilasi statis fungsi nyata NSUNSC.exe -> C -> ARM64,
# lalu bandingkan dengan eksekusi byte x86-64 asli (ground truth, hanya di host x86-64 Linux).
#
#   tools/native_poc/run_poc.sh /path/NSUNSC.exe [--device]
#
# --device: kirim biner ARM64 ke perangkat ADB dan jalankan terhadap
#           /storage/emulated/0/NSConnection/NSUNSC.exe (ADB=... untuk adb lain, mis. adb.exe di WSL).
# Kode C hasil rekompilasi adalah turunan kode game: dibuat di build/native_poc (di-gitignore),
# tidak pernah di-commit.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
EXE="${1:?path NSUNSC.exe}"
OUT="${OUT:-$HERE/../../build/native_poc}"
ADB="${ADB:-adb}"
NDK_BIN="${NDK_BIN:-${ANDROID_HOME:-$HOME/Android/Sdk}/ndk/27.2.12479018/toolchains/llvm/prebuilt/linux-x86_64/bin}"
ROOTS=(0x140eba300 0x14132d580 0x14132d1f0 0x1410ac040)
mkdir -p "$OUT"

"${PYTHON:-python3}" "$HERE/x64recomp.py" "$EXE" "$OUT/nucc_recomp.c" "${ROOTS[@]}"
CFLAGS=(-O2 -ffp-contract=off -fno-fast-math -Wall -Wno-unused-label -I"$HERE")
cc "${CFLAGS[@]}" -o "$OUT/native_ref" "$HERE/native_ref.c" "$HERE/recomp_rt.c"
cc "${CFLAGS[@]}" -o "$OUT/test_recomp_host" "$HERE/test_recomp.c" "$HERE/recomp_rt.c" "$OUT/nucc_recomp.c"
"$NDK_BIN/aarch64-linux-android29-clang" "${CFLAGS[@]}" -fPIE -pie -o "$OUT/test_recomp_arm64" \
    "$HERE/test_recomp.c" "$HERE/recomp_rt.c" "$OUT/nucc_recomp.c"

"$OUT/native_ref" "$EXE" > "$OUT/ref.txt"
"$OUT/test_recomp_host" "$EXE" > "$OUT/host.txt"
diff "$OUT/ref.txt" "$OUT/host.txt"
echo "host: hasil rekompilasi identik dengan x86-64 asli"

if [[ "${2:-}" == "--device" ]]; then
    "$ADB" push "$OUT/test_recomp_arm64" /data/local/tmp/nscm_test_recomp_arm64 >/dev/null
    "$ADB" shell "chmod 755 /data/local/tmp/nscm_test_recomp_arm64 && /data/local/tmp/nscm_test_recomp_arm64 /storage/emulated/0/NSConnection/NSUNSC.exe" \
        | tr -d '\r' > "$OUT/device.txt"
    diff "$OUT/ref.txt" "$OUT/device.txt"
    echo "perangkat ARM64: hasil identik dengan x86-64 asli"
fi
cat "$OUT/ref.txt"
