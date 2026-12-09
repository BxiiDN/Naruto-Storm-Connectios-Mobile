#!/usr/bin/env bash
# Membangun dan menjalankan harness host dengan lavapipe (Mesa CPU Vulkan).
set -euo pipefail
cd "$(dirname "$0")"
NDK="${ANDROID_NDK_HOME:-${ANDROID_HOME:-/opt/android-sdk}/ndk/27.2.12479018}"
INC="$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/include"
mkdir -p build
# Hanya header vulkan dari NDK yang dipakai (salin agar header libc host tidak tertimpa).
rm -rf build/inc && mkdir -p build/inc && cp -r "$INC/vulkan" "$INC/vk_video" build/inc/ 2>/dev/null || cp -r "$INC/vulkan" build/inc/
g++ -std=c++17 -O1 -g -Wall -Wextra -Wno-missing-field-initializers -fsanitize=address,undefined -Ibuild/inc \
    main.cpp ../../app/src/main/cpp/vk_test_core.cpp -ldl -o build/host_vktest
VK_ICD_FILENAMES="${VK_ICD_FILENAMES:-/opt/lavapipe/lvp_icd.json}" ./build/host_vktest "$@"
