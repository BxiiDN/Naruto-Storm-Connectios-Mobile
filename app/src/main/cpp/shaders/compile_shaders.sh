#!/usr/bin/env bash
# Mengompilasi shader GLSL ke SPIR-V lalu membuat header C++ (scene_spv.h).
# Jalankan ulang setelah mengubah scene.vert / scene.frag.
set -euo pipefail
cd "$(dirname "$0")"
GLSLC="${GLSLC:-${ANDROID_NDK_HOME:-$ANDROID_HOME/ndk/27.2.12479018}/shader-tools/linux-x86_64/glslc}"
"$GLSLC" -O --target-env=vulkan1.0 scene.vert -o scene.vert.spv
"$GLSLC" -O --target-env=vulkan1.0 scene.frag -o scene.frag.spv
python3 - <<'PY'
import struct
out = ["// Dihasilkan oleh compile_shaders.sh. Jangan disunting manual.", "#pragma once", "#include <cstdint>", ""]
for name, f in (("kSceneVertSpv", "scene.vert.spv"), ("kSceneFragSpv", "scene.frag.spv")):
    data = open(f, "rb").read()
    words = struct.unpack("<%dI" % (len(data) // 4), data)
    out.append("static const uint32_t %s[] = {" % name)
    for i in range(0, len(words), 8):
        out.append("    " + ", ".join("0x%08x" % w for w in words[i:i+8]) + ",")
    out.append("};")
    out.append("")
open("scene_spv.h", "w").write("\n".join(out))
PY
rm -f scene.vert.spv scene.frag.spv
echo "scene_spv.h diperbarui"
