// Harness host: menjalankan inti uji Vulkan (vk_test_core) di Linux desktop,
// mis. dengan lavapipe, untuk memverifikasi logika tanpa perangkat Android.
#include <dlfcn.h>
#include <cstdio>
#include "../../app/src/main/cpp/vk_test_core.h"

int main(int argc, char **argv) {
    const char *lib = argc > 1 ? argv[1] : "libvulkan.so.1";
    void *h = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
    if (!h) { fprintf(stderr, "dlopen gagal: %s\n", dlerror()); return 2; }
    auto gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(h, "vkGetInstanceProcAddr"));
    if (!gipa) { fprintf(stderr, "vkGetInstanceProcAddr tidak ada\n"); return 2; }
    nscm::Json j;
    j.beginObj();
    j.str("loadMode", "host-system-loader");
    bool ok;
    {
        nscm::VkTestContext ctx([](const std::string &s) { fprintf(stderr, "[step] %s\n", s.c_str()); });
        ok = ctx.init(gipa, {}, j) && ctx.runOffscreen(50, j);
        if (!ok) j.str("error", ctx.lastError());
    }
    j.boolean("passed", ok);
    j.endObj();
    printf("%s\n", j.result().c_str());
    return ok ? 0 : 1;
}
