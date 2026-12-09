#!/usr/bin/env bash
# Uji reservasi alamat di Pad 6: proses native terpisah dan proses ART (app_process).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; OUT="${OUT:-$HERE/../../../build/native_poc/memmap}"; ADB="${ADB:-adb}"
NDK_BIN="${NDK_BIN:-${ANDROID_HOME:-$HOME/Android/Sdk}/ndk/27.2.12479018/toolchains/llvm/prebuilt/linux-x86_64/bin}"
BT="${BUILD_TOOLS:-${ANDROID_HOME:-$HOME/Android/Sdk}/build-tools/35.0.0}"; JAR="${ANDROID_JAR:-${ANDROID_HOME:-$HOME/Android/Sdk}/platforms/android-35/android.jar}"
mkdir -p "$OUT/cls"
"$NDK_BIN/aarch64-linux-android29-clang" -O2 -Wall -fPIE -pie -o "$OUT/reserve_test" "$HERE/reserve_test.c"
"$NDK_BIN/aarch64-linux-android29-clang" -O2 -Wall -shared -fPIC -DNSCM_JNI -o "$OUT/libnscm_reserve.so" "$HERE/reserve_test.c"
javac -source 8 -target 8 -cp "$JAR" -d "$OUT/cls" "$HERE/NscmReserve.java" 2>/dev/null
"$BT/d8" --output "$OUT" "$OUT/cls/NscmReserve.class"
"$ADB" push "$OUT/reserve_test" "$OUT/libnscm_reserve.so" "$OUT/classes.dex" /data/local/tmp/ >/dev/null
echo "== proses native terpisah =="
"$ADB" shell "chmod 755 /data/local/tmp/reserve_test && /data/local/tmp/reserve_test" | tr -d '\r'
echo "== proses ART (app_process) =="
"$ADB" shell "CLASSPATH=/data/local/tmp/classes.dex app_process /data/local/tmp NscmReserve /data/local/tmp/libnscm_reserve.so" | tr -d '\r'
