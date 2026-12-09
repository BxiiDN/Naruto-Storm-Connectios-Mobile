// Inti pengujian Vulkan sintetis NarutoStorm CM.
// Dipakai oleh JNI Android (vk_jni.cpp) dan harness host (tools/host_vktest).
// Hasil adalah pengujian SINTETIS: tidak mewakili performa game.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>

namespace nscm {

using LogSink = std::function<void(const std::string &)>;

// Penyusun JSON minimal (tanpa dependensi luar).
class Json {
public:
    static std::string esc(const std::string &s);
    void beginObj(const char *key = nullptr);
    void endObj();
    void beginArr(const char *key = nullptr);
    void endArr();
    void str(const char *key, const std::string &v);
    void num(const char *key, double v);
    void integer(const char *key, int64_t v);
    void boolean(const char *key, bool v);
    void rawValue(const char *key, const std::string &json);
    const std::string &result() const { return out_; }

private:
    void sep(const char *key);
    std::string out_;
    std::vector<bool> first_;
};

struct LoadedVulkan {
    void *handle = nullptr;
    PFN_vkGetInstanceProcAddr gipa = nullptr;
    std::string mode;
    std::string error;
};

struct DeviceFns;

// Konteks Vulkan yang dipakai lintas langkah (probe -> render offscreen -> render ke surface).
class VkTestContext {
public:
    explicit VkTestContext(LogSink log) : log_(std::move(log)) {}
    ~VkTestContext();

    // Membuat instance & device, mengisi info perangkat ke json (objek "device").
    bool init(PFN_vkGetInstanceProcAddr gipa, const std::vector<const char *> &wantedInstanceExts, Json &json);

    // Render offscreen 256x256, baca balik piksel, ukur waktu. Mengisi objek "offscreen".
    bool runOffscreen(int iterations, Json &json);

    // Render ke surface (swapchain) selama durationMs. Mengisi objek "onscreen".
    bool runOnSurface(VkSurfaceKHR surface, uint32_t width, uint32_t height, int durationMs,
                      const std::atomic<bool> &cancel, Json &json);

    VkInstance instance() const { return instance_; }
    PFN_vkGetInstanceProcAddr gipa() const { return gipa_; }
    bool hasInstanceExt(const char *name) const;
    const std::string &lastError() const { return lastError_; }
    void destroy();

private:
    bool fail(const std::string &msg);
    bool createPipeline(VkRenderPass rp, VkPipeline *outPipeline);
    void step(const std::string &s) { if (log_) log_(s); }

    LogSink log_;
    std::string lastError_;
    PFN_vkGetInstanceProcAddr gipa_ = nullptr;
    VkInstance instance_ = VK_NULL_HANDLE;
    VkPhysicalDevice phys_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    uint32_t queueFamily_ = 0;
    VkPhysicalDeviceProperties props_{};
    VkPhysicalDeviceMemoryProperties memProps_{};
    std::vector<std::string> instanceExts_;
    std::vector<std::string> deviceExts_;
    bool swapchainExt_ = false;
    VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
    VkShaderModule vert_ = VK_NULL_HANDLE;
    VkShaderModule frag_ = VK_NULL_HANDLE;
    VkCommandPool cmdPool_ = VK_NULL_HANDLE;
    DeviceFns *fn_ = nullptr;
};

// Statistik waktu (ms).
struct TimingStats {
    double avg = 0, min = 0, max = 0, p95 = 0;
    size_t count = 0;
};
TimingStats computeStats(std::vector<double> samples);

// Mendekode versi driver; vendor 0x5143 = Qualcomm, selain itu format VK_MAKE_VERSION.
std::string decodeDriverVersion(uint32_t vendorId, uint32_t driverVersion);

}  // namespace nscm
