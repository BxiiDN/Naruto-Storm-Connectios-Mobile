// JNI untuk pengujian driver Vulkan. Dijalankan di proses terpisah (:drivertest)
// sehingga crash driver tidak menghentikan launcher.
#include <android/log.h>
#include <android/native_window_jni.h>
#include <dlfcn.h>
#include <jni.h>
#include <sys/stat.h>
#include <time.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>

#define VK_USE_PLATFORM_ANDROID_KHR 1
#include "vk_test_core.h"

#include <adrenotools/driver.h>

namespace {
constexpr const char *kTag = "NSCM-VkTest";
std::mutex gMutex;
std::unique_ptr<nscm::VkTestContext> gCtx;
void *gHandle = nullptr;
std::atomic<bool> gCancel{false};
FILE *gLog = nullptr;

void logStep(const std::string &s) {
    __android_log_print(ANDROID_LOG_INFO, kTag, "%s", s.c_str());
    if (gLog) {
        timespec ts{};
        clock_gettime(CLOCK_REALTIME, &ts);
        fprintf(gLog, "%lld.%03ld %s\n", static_cast<long long>(ts.tv_sec), ts.tv_nsec / 1000000, s.c_str());
        fflush(gLog);
    }
}

std::string jstr(JNIEnv *env, jstring s) {
    if (!s) return {};
    const char *c = env->GetStringUTFChars(s, nullptr);
    std::string r = c ? c : "";
    if (c) env->ReleaseStringUTFChars(s, c);
    return r;
}

bool fileExists(const std::string &p) {
    struct stat st{};
    return stat(p.c_str(), &st) == 0;
}

nscm::LoadedVulkan loadVulkan(const std::string &mode, std::string driverDir, const std::string &libName,
                              const std::string &hookDir) {
    nscm::LoadedVulkan lv;
    lv.mode = mode;
    if (mode == "adrenotools") {
        if (!driverDir.empty() && driverDir.back() != '/') driverDir += '/';
        if (!fileExists(driverDir + libName)) { lv.error = "Library driver tidak ditemukan: " + driverDir + libName; return lv; }
        if (!fileExists(hookDir + "/libmain_hook.so") || !fileExists(hookDir + "/libhook_impl.so")) {
            lv.error = "Hook libadrenotools tidak ada di nativeLibraryDir (" + hookDir + ")";
            return lv;
        }
        logStep("adrenotools_open_libvulkan: " + libName);
        dlerror();
        lv.handle = adrenotools_open_libvulkan(RTLD_NOW | RTLD_LOCAL, ADRENOTOOLS_DRIVER_CUSTOM, nullptr, hookDir.c_str(),
                                               driverDir.c_str(), libName.c_str(), nullptr, nullptr);
        if (!lv.handle) {
            const char *e = dlerror();
            lv.error = std::string("adrenotools_open_libvulkan gagal (namespace/hook/driver tidak termuat)") + (e ? ": " + std::string(e) : "");
            return lv;
        }
    } else {
        logStep("dlopen libvulkan.so (driver sistem)");
        lv.handle = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
        if (!lv.handle) {
            const char *e = dlerror();
            lv.error = std::string("dlopen libvulkan.so gagal: ") + (e ? e : "?");
            return lv;
        }
    }
    lv.gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(lv.handle, "vkGetInstanceProcAddr"));
    if (!lv.gipa) lv.error = "Simbol vkGetInstanceProcAddr tidak ditemukan";
    return lv;
}
}  // namespace

extern "C" JNIEXPORT jstring JNICALL
Java_com_narutostorm_cm_driver_test_NativeVkTest_nativeProbe(JNIEnv *env, jclass, jstring jmode, jstring jdriverDir,
                                                             jstring jlibName, jstring jhookDir, jstring jlogPath,
                                                             jint iterations) {
    std::lock_guard<std::mutex> lock(gMutex);
    gCancel = false;
    std::string logPath = jstr(env, jlogPath);
    if (!logPath.empty() && !gLog) gLog = fopen(logPath.c_str(), "a");
    std::string mode = jstr(env, jmode);
    nscm::Json j;
    j.beginObj();
    j.boolean("synthetic", true);
    j.str("loadMode", mode);
    auto t0 = std::chrono::steady_clock::now();
    if (!gHandle) {
        nscm::LoadedVulkan lv = loadVulkan(mode, jstr(env, jdriverDir), jstr(env, jlibName), jstr(env, jhookDir));
        j.num("loadMs", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        if (!lv.error.empty()) {
            logStep("ERROR: " + lv.error);
            j.str("stage", "load");
            j.str("error", lv.error);
            j.boolean("passed", false);
            j.endObj();
            return env->NewStringUTF(j.result().c_str());
        }
        gHandle = lv.handle;
        gCtx = std::make_unique<nscm::VkTestContext>(logStep);
        if (!gCtx->init(lv.gipa, {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME}, j)) {
            j.str("stage", "init");
            j.str("error", gCtx->lastError());
            j.boolean("passed", false);
            j.endObj();
            return env->NewStringUTF(j.result().c_str());
        }
    }
    bool ok = gCtx->runOffscreen(iterations, j);
    if (!ok) {
        j.str("stage", "offscreen");
        j.str("error", gCtx->lastError());
    }
    j.boolean("passed", ok);
    j.endObj();
    return env->NewStringUTF(j.result().c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_narutostorm_cm_driver_test_NativeVkTest_nativeRenderSurface(JNIEnv *env, jclass, jobject surface, jint durationMs) {
    std::lock_guard<std::mutex> lock(gMutex);
    nscm::Json j;
    j.beginObj();
    if (!gCtx || !gCtx->instance()) {
        j.str("error", "Konteks Vulkan belum siap (probe gagal)");
        j.endObj();
        return env->NewStringUTF(j.result().c_str());
    }
    if (!gCtx->hasInstanceExt(VK_KHR_ANDROID_SURFACE_EXTENSION_NAME)) {
        j.str("error", "VK_KHR_android_surface tidak tersedia");
        j.endObj();
        return env->NewStringUTF(j.result().c_str());
    }
    ANativeWindow *win = ANativeWindow_fromSurface(env, surface);
    if (!win) {
        j.str("error", "Surface tidak valid");
        j.endObj();
        return env->NewStringUTF(j.result().c_str());
    }
    auto createSurface = reinterpret_cast<PFN_vkCreateAndroidSurfaceKHR>(gCtx->gipa()(gCtx->instance(), "vkCreateAndroidSurfaceKHR"));
    auto destroySurface = reinterpret_cast<PFN_vkDestroySurfaceKHR>(gCtx->gipa()(gCtx->instance(), "vkDestroySurfaceKHR"));
    VkAndroidSurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
    ci.window = win;
    VkSurfaceKHR vs = VK_NULL_HANDLE;
    logStep("vkCreateAndroidSurfaceKHR");
    VkResult r = createSurface ? createSurface(gCtx->instance(), &ci, nullptr, &vs) : VK_ERROR_EXTENSION_NOT_PRESENT;
    if (r != VK_SUCCESS) {
        j.str("error", "vkCreateAndroidSurfaceKHR gagal: " + std::to_string(r));
    } else {
        uint32_t w = static_cast<uint32_t>(ANativeWindow_getWidth(win));
        uint32_t h = static_cast<uint32_t>(ANativeWindow_getHeight(win));
        gCtx->runOnSurface(vs, w, h, durationMs, gCancel, j);
        if (destroySurface) destroySurface(gCtx->instance(), vs, nullptr);
    }
    ANativeWindow_release(win);
    j.endObj();
    logStep("Render ke layar selesai");
    return env->NewStringUTF(j.result().c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_com_narutostorm_cm_driver_test_NativeVkTest_nativeCancel(JNIEnv *, jclass) {
    gCancel = true;
}

extern "C" JNIEXPORT void JNICALL
Java_com_narutostorm_cm_driver_test_NativeVkTest_nativeShutdown(JNIEnv *, jclass) {
    std::lock_guard<std::mutex> lock(gMutex);
    gCtx.reset();
    // Driver sengaja tidak di-dlclose: proses uji akan diakhiri setelah hasil disimpan.
    if (gLog) {
        fclose(gLog);
        gLog = nullptr;
    }
}
