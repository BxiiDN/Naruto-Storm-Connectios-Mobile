#!/usr/bin/env bash
# Pipeline aset CPK dengan kode game hasil rekompilasi (dekripsi Nucc + CRILAYLA) vs byte x86-64 asli.
#
#   tools/native_poc/run_cpk.sh /path/NSUNSC.exe /path/root_game [sample|full:<cpk relatif>] [--device]
#
# --device: jalankan biner ARM64 di perangkat ADB terhadap salinan game di /storage/emulated/0/NSConnection.
# cpk_select.py hanya memilih input (offset/ukuran entri dari TOC); ia bukan kode game.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
EXE="${1:?path NSUNSC.exe}"; ROOT="${2:?root folder game}"; MODE="${3:-sample}"
OUT="${OUT:-$HERE/../../build/native_poc}"
ADB="${ADB:-adb}"
NDK_BIN="${NDK_BIN:-${ANDROID_HOME:-$HOME/Android/Sdk}/ndk/27.2.12479018/toolchains/llvm/prebuilt/linux-x86_64/bin}"
DEV_ROOT="${DEV_ROOT:-/storage/emulated/0/NSConnection}"
mkdir -p "$OUT"
"${PYTHON:-python3}" "$HERE/x64recomp.py" "$EXE" "$OUT/cpk_recomp.c" 0x14136a140 0x1414ed3d4 0x1414ed338
"${PYTHON:-python3}" "$HERE/cpk_select.py" "$ROOT" "$MODE" > "$OUT/entries.tsv"
CFLAGS=(-O2 -ffp-contract=off -fno-fast-math -Wall -Wno-unused-label -I"$HERE")
cc "${CFLAGS[@]}" -o "$OUT/cpk_ref" "$HERE/cpk_ref.c" "$HERE/recomp_rt.c"
cc "${CFLAGS[@]}" -o "$OUT/cpk_host" "$HERE/test_cpk_recomp.c" "$HERE/recomp_rt.c" "$OUT/cpk_recomp.c"
"$NDK_BIN/aarch64-linux-android29-clang" "${CFLAGS[@]}" -fPIE -pie -o "$OUT/cpk_arm64" \
    "$HERE/test_cpk_recomp.c" "$HERE/recomp_rt.c" "$OUT/cpk_recomp.c"
"$OUT/cpk_ref" "$EXE" "$ROOT" "$OUT/entries.tsv" > "$OUT/cpk_ref.txt"
"$OUT/cpk_host" "$EXE" "$ROOT" "$OUT/entries.tsv" > "$OUT/cpk_host.txt"
diff "$OUT/cpk_ref.txt" "$OUT/cpk_host.txt"
echo "host: pipeline hasil rekompilasi identik dengan x86-64 asli"
if [[ "${4:-}" == "--device" ]]; then
    "$ADB" push "$OUT/cpk_arm64" /data/local/tmp/nscm_cpk_arm64 >/dev/null
    "$ADB" push "$OUT/entries.tsv" /data/local/tmp/nscm_entries.tsv >/dev/null
    "$ADB" shell "chmod 755 /data/local/tmp/nscm_cpk_arm64 && /data/local/tmp/nscm_cpk_arm64 $DEV_ROOT/NSUNSC.exe $DEV_ROOT /data/local/tmp/nscm_entries.tsv" \
        | tr -d '\r' > "$OUT/cpk_device.txt"
    diff "$OUT/cpk_ref.txt" "$OUT/cpk_device.txt"
    echo "perangkat ARM64: pipeline identik dengan x86-64 asli"
fi
tail -3 "$OUT/cpk_ref.txt"
