// Inti pengujian Vulkan sintetis NarutoStorm CM. Lihat vk_test_core.h.
#include "vk_test_core.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>

#include "shaders/scene_spv.h"

namespace nscm {

// ---------------------------------------------------------------- JSON
std::string Json::esc(const std::string &s) {
    std::string o;
    o.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) {
                    char b[8];
                    snprintf(b, sizeof b, "\\u%04x", c);
                    o += b;
                } else {
                    o += static_cast<char>(c);
                }
        }
    }
    return o;
}
void Json::sep(const char *key) {
    if (!first_.empty()) {
        if (!first_.back()) out_ += ',';
        first_.back() = false;
    }
    if (key) {
        out_ += '"';
        out_ += esc(key);
        out_ += "\":";
    }
}
void Json::beginObj(const char *key) { sep(key); out_ += '{'; first_.push_back(true); }
void Json::endObj() { out_ += '}'; first_.pop_back(); }
void Json::beginArr(const char *key) { sep(key); out_ += '['; first_.push_back(true); }
void Json::endArr() { out_ += ']'; first_.pop_back(); }
void Json::str(const char *key, const std::string &v) { sep(key); out_ += '"' + esc(v) + '"'; }
void Json::num(const char *key, double v) {
    sep(key);
    if (!std::isfinite(v)) { out_ += "null"; return; }
    char b[64];
    snprintf(b, sizeof b, "%.4f", v);
    out_ += b;
}
void Json::integer(const char *key, int64_t v) { sep(key); out_ += std::to_string(v); }
void Json::boolean(const char *key, bool v) { sep(key); out_ += v ? "true" : "false"; }
void Json::rawValue(const char *key, const std::string &json) { sep(key); out_ += json; }

// ---------------------------------------------------------------- Util
TimingStats computeStats(std::vector<double> s) {
    TimingStats t;
    if (s.empty()) return t;
    std::sort(s.begin(), s.end());
    double sum = 0;
    for (double v : s) sum += v;
    t.count = s.size();
    t.avg = sum / s.size();
    t.min = s.front();
    t.max = s.back();
    size_t idx = static_cast<size_t>(std::ceil(0.95 * s.size())) - 1;
    t.p95 = s[std::min(idx, s.size() - 1)];
    return t;
}

static void writeStats(Json &j, const char *key, const TimingStats &t) {
    j.beginObj(key);
    j.integer("samples", static_cast<int64_t>(t.count));
    j.num("avgMs", t.avg);
    j.num("minMs", t.min);
    j.num("maxMs", t.max);
    j.num("p95Ms", t.p95);
    j.endObj();
}

std::string decodeDriverVersion(uint32_t vendorId, uint32_t v) {
    char b[64];
    if (vendorId == 0x5143) {
        // Driver proprietary Qualcomm: bit 31 set, major di bit 22.., minor di bit 12.., patch di bawah.
        snprintf(b, sizeof b, "%u.%u.%u", (v >> 22) & 0x1ff, (v >> 12) & 0x3ff, v & 0xfff);
    } else {
        snprintf(b, sizeof b, "%u.%u.%u", VK_API_VERSION_MAJOR(v), VK_API_VERSION_MINOR(v), VK_API_VERSION_PATCH(v));
    }
    return b;
}

static std::string apiVersionStr(uint32_t v) {
    char b[48];
    snprintf(b, sizeof b, "%u.%u.%u", VK_API_VERSION_MAJOR(v), VK_API_VERSION_MINOR(v), VK_API_VERSION_PATCH(v));
    return b;
}

static std::string vkResultStr(VkResult r) {
    switch (r) {
#define C(x) case x: return #x;
        C(VK_SUCCESS) C(VK_NOT_READY) C(VK_TIMEOUT) C(VK_INCOMPLETE) C(VK_SUBOPTIMAL_KHR)
        C(VK_ERROR_OUT_OF_HOST_MEMORY) C(VK_ERROR_OUT_OF_DEVICE_MEMORY) C(VK_ERROR_INITIALIZATION_FAILED)
        C(VK_ERROR_DEVICE_LOST) C(VK_ERROR_MEMORY_MAP_FAILED) C(VK_ERROR_LAYER_NOT_PRESENT)
        C(VK_ERROR_EXTENSION_NOT_PRESENT) C(VK_ERROR_FEATURE_NOT_PRESENT) C(VK_ERROR_INCOMPATIBLE_DRIVER)
        C(VK_ERROR_TOO_MANY_OBJECTS) C(VK_ERROR_FORMAT_NOT_SUPPORTED) C(VK_ERROR_SURFACE_LOST_KHR)
        C(VK_ERROR_NATIVE_WINDOW_IN_USE_KHR) C(VK_ERROR_OUT_OF_DATE_KHR)
#undef C
        default: return "VkResult(" + std::to_string(static_cast<int>(r)) + ")";
    }
}

using Clock = std::chrono::steady_clock;
static double msSince(Clock::time_point a, Clock::time_point b) {
    return std::chrono::duration<double, std::milli>(b - a).count();
}

// ---------------------------------------------------------------- Tabel fungsi
#define NSCM_INSTANCE_FNS(X)                         \
    X(vkDestroyInstance)                             \
    X(vkEnumeratePhysicalDevices)                    \
    X(vkGetPhysicalDeviceProperties)                 \
    X(vkGetPhysicalDeviceFeatures)                   \
    X(vkGetPhysicalDeviceMemoryProperties)           \
    X(vkGetPhysicalDeviceQueueFamilyProperties)      \
    X(vkGetPhysicalDeviceFormatProperties)           \
    X(vkEnumerateDeviceExtensionProperties)          \
    X(vkCreateDevice)                                \
    X(vkGetDeviceProcAddr)

#define NSCM_INSTANCE_OPT_FNS(X)                     \
    X(vkGetPhysicalDeviceProperties2)                \
    X(vkGetPhysicalDeviceProperties2KHR)             \
    X(vkGetPhysicalDeviceSurfaceSupportKHR)          \
    X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR)     \
    X(vkGetPhysicalDeviceSurfaceFormatsKHR)          \
    X(vkGetPhysicalDeviceSurfacePresentModesKHR)

#define NSCM_DEVICE_FNS(X)                                                              \
    X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkDeviceWaitIdle) X(vkCreateCommandPool)   \
    X(vkDestroyCommandPool) X(vkAllocateCommandBuffers) X(vkFreeCommandBuffers)         \
    X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkResetCommandBuffer)               \
    X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements)                  \
    X(vkAllocateMemory) X(vkFreeMemory) X(vkBindImageMemory) X(vkCreateBuffer)          \
    X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) X(vkBindBufferMemory)           \
    X(vkMapMemory) X(vkUnmapMemory) X(vkInvalidateMappedMemoryRanges)                   \
    X(vkCreateImageView) X(vkDestroyImageView) X(vkCreateRenderPass)                    \
    X(vkDestroyRenderPass) X(vkCreateFramebuffer) X(vkDestroyFramebuffer)               \
    X(vkCreateShaderModule) X(vkDestroyShaderModule) X(vkCreatePipelineLayout)          \
    X(vkDestroyPipelineLayout) X(vkCreateGraphicsPipelines) X(vkDestroyPipeline)        \
    X(vkCmdBeginRenderPass) X(vkCmdEndRenderPass) X(vkCmdBindPipeline)                  \
    X(vkCmdPushConstants) X(vkCmdSetViewport) X(vkCmdSetScissor) X(vkCmdDraw)          \
    X(vkCmdCopyImageToBuffer) X(vkCmdPipelineBarrier) X(vkCmdResetQueryPool)            \
    X(vkCmdWriteTimestamp) X(vkCreateQueryPool) X(vkDestroyQueryPool)                   \
    X(vkGetQueryPoolResults) X(vkCreateFence) X(vkDestroyFence) X(vkWaitForFences)      \
    X(vkResetFences) X(vkCreateSemaphore) X(vkDestroySemaphore) X(vkQueueSubmit)        \
    X(vkQueueWaitIdle)

#define NSCM_SWAPCHAIN_FNS(X) \
    X(vkCreateSwapchainKHR) X(vkDestroySwapchainKHR) X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) X(vkQueuePresentKHR)

struct DeviceFns {
#define DECL(n) PFN_##n n = nullptr;
    NSCM_INSTANCE_FNS(DECL)
    NSCM_INSTANCE_OPT_FNS(DECL)
    NSCM_DEVICE_FNS(DECL)
    NSCM_SWAPCHAIN_FNS(DECL)
#undef DECL
};

// ---------------------------------------------------------------- Konteks
VkTestContext::~VkTestContext() { destroy(); }

bool VkTestContext::fail(const std::string &msg) {
    lastError_ = msg;
    step("ERROR: " + msg);
    return false;
}

bool VkTestContext::hasInstanceExt(const char *name) const {
    return std::find(instanceExts_.begin(), instanceExts_.end(), name) != instanceExts_.end();
}

void VkTestContext::destroy() {
    if (fn_ && device_) {
        fn_->vkDeviceWaitIdle(device_);
        if (cmdPool_) fn_->vkDestroyCommandPool(device_, cmdPool_, nullptr);
        if (pipelineLayout_) fn_->vkDestroyPipelineLayout(device_, pipelineLayout_, nullptr);
        if (vert_) fn_->vkDestroyShaderModule(device_, vert_, nullptr);
        if (frag_) fn_->vkDestroyShaderModule(device_, frag_, nullptr);
        fn_->vkDestroyDevice(device_, nullptr);
    }
    cmdPool_ = VK_NULL_HANDLE;
    pipelineLayout_ = VK_NULL_HANDLE;
    vert_ = frag_ = VK_NULL_HANDLE;
    device_ = VK_NULL_HANDLE;
    if (fn_ && instance_) fn_->vkDestroyInstance(instance_, nullptr);
    instance_ = VK_NULL_HANDLE;
    delete fn_;
    fn_ = nullptr;
}

bool VkTestContext::init(PFN_vkGetInstanceProcAddr gipa, const std::vector<const char *> &wantedExts, Json &j) {
    gipa_ = gipa;
    fn_ = new DeviceFns();
    step("vkGetInstanceProcAddr didapat");

    auto enumVersion = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(gipa(nullptr, "vkEnumerateInstanceVersion"));
    uint32_t instVersion = VK_API_VERSION_1_0;
    if (enumVersion) enumVersion(&instVersion);

    auto enumExt = reinterpret_cast<PFN_vkEnumerateInstanceExtensionProperties>(
        gipa(nullptr, "vkEnumerateInstanceExtensionProperties"));
    auto createInstance = reinterpret_cast<PFN_vkCreateInstance>(gipa(nullptr, "vkCreateInstance"));
    if (!enumExt || !createInstance) return fail("Fungsi global Vulkan tidak tersedia");

    uint32_t n = 0;
    enumExt(nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> iexts(n);
    if (n) enumExt(nullptr, &n, iexts.data());
    for (auto &e : iexts) instanceExts_.emplace_back(e.extensionName);

    std::vector<const char *> enable;
    for (const char *w : wantedExts) {
        if (hasInstanceExt(w)) enable.push_back(w);
    }
    if (instVersion < VK_API_VERSION_1_1 && hasInstanceExt(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME))
        enable.push_back(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "NarutoStorm CM driver test";
    app.applicationVersion = 1;
    app.pEngineName = "nscm-synthetic";
    app.apiVersion = std::min<uint32_t>(instVersion, VK_API_VERSION_1_3);
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    ici.enabledExtensionCount = static_cast<uint32_t>(enable.size());
    ici.ppEnabledExtensionNames = enable.data();
    step("vkCreateInstance");
    VkResult r = createInstance(&ici, nullptr, &instance_);
    if (r != VK_SUCCESS) return fail("vkCreateInstance gagal: " + vkResultStr(r));

#define LOAD(nm) fn_->nm = reinterpret_cast<PFN_##nm>(gipa(instance_, #nm)); if (!fn_->nm) return fail("Fungsi hilang: " #nm);
    NSCM_INSTANCE_FNS(LOAD)
#undef LOAD
#define LOADOPT(nm) fn_->nm = reinterpret_cast<PFN_##nm>(gipa(instance_, #nm));
    NSCM_INSTANCE_OPT_FNS(LOADOPT)
#undef LOADOPT

    uint32_t devCount = 0;
    r = fn_->vkEnumeratePhysicalDevices(instance_, &devCount, nullptr);
    if (r != VK_SUCCESS || devCount == 0) return fail("Tidak ada GPU Vulkan (" + vkResultStr(r) + ")");
    std::vector<VkPhysicalDevice> devs(devCount);
    fn_->vkEnumeratePhysicalDevices(instance_, &devCount, devs.data());
    phys_ = devs[0];
    fn_->vkGetPhysicalDeviceProperties(phys_, &props_);
    fn_->vkGetPhysicalDeviceMemoryProperties(phys_, &memProps_);
    VkPhysicalDeviceFeatures feats{};
    fn_->vkGetPhysicalDeviceFeatures(phys_, &feats);
    step(std::string("GPU: ") + props_.deviceName);

    fn_->vkEnumerateDeviceExtensionProperties(phys_, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> dexts(n);
    if (n) fn_->vkEnumerateDeviceExtensionProperties(phys_, nullptr, &n, dexts.data());
    for (auto &e : dexts) deviceExts_.emplace_back(e.extensionName);
    auto hasDevExt = [&](const char *nm) { return std::find(deviceExts_.begin(), deviceExts_.end(), nm) != deviceExts_.end(); };

    j.beginObj("device");
    j.integer("physicalDeviceCount", devCount);
    j.str("instanceApiVersion", apiVersionStr(instVersion));
    j.str("deviceName", props_.deviceName);
    char hex[32];
    snprintf(hex, sizeof hex, "0x%04x", props_.vendorID);
    j.str("vendorId", hex);
    snprintf(hex, sizeof hex, "0x%08x", props_.deviceID);
    j.str("deviceId", hex);
    j.integer("deviceType", props_.deviceType);
    j.str("apiVersion", apiVersionStr(props_.apiVersion));
    snprintf(hex, sizeof hex, "0x%08x", props_.driverVersion);
    j.str("driverVersionRaw", hex);
    j.str("driverVersionDecoded", decodeDriverVersion(props_.vendorID, props_.driverVersion));

    // Properti driver (Vulkan 1.2 / VK_KHR_driver_properties).
    auto getProps2 = fn_->vkGetPhysicalDeviceProperties2 ? fn_->vkGetPhysicalDeviceProperties2 : fn_->vkGetPhysicalDeviceProperties2KHR;
    bool driverPropsOk = getProps2 && (props_.apiVersion >= VK_API_VERSION_1_2 || hasDevExt("VK_KHR_driver_properties")) &&
                         (instVersion >= VK_API_VERSION_1_1 || hasInstanceExt(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME));
    if (driverPropsOk) {
        VkPhysicalDeviceDriverProperties dp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
        VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
        p2.pNext = &dp;
        getProps2(phys_, &p2);
        j.integer("driverId", dp.driverID);
        j.str("driverName", dp.driverName);
        j.str("driverInfo", dp.driverInfo);
        char cv[32];
        snprintf(cv, sizeof cv, "%u.%u.%u.%u", dp.conformanceVersion.major, dp.conformanceVersion.minor,
                 dp.conformanceVersion.subminor, dp.conformanceVersion.patch);
        j.str("conformanceVersion", cv);
    }

    j.beginObj("features");
#define F(x) j.boolean(#x, feats.x == VK_TRUE);
    F(robustBufferAccess) F(fullDrawIndexUint32) F(imageCubeArray) F(independentBlend) F(geometryShader)
    F(tessellationShader) F(sampleRateShading) F(dualSrcBlend) F(logicOp) F(multiDrawIndirect)
    F(drawIndirectFirstInstance) F(depthClamp) F(depthBiasClamp) F(fillModeNonSolid) F(depthBounds)
    F(wideLines) F(largePoints) F(multiViewport) F(samplerAnisotropy) F(textureCompressionETC2)
    F(textureCompressionASTC_LDR) F(textureCompressionBC) F(occlusionQueryPrecise) F(pipelineStatisticsQuery)
    F(vertexPipelineStoresAndAtomics) F(fragmentStoresAndAtomics) F(shaderImageGatherExtended)
    F(shaderStorageImageExtendedFormats) F(shaderClipDistance) F(shaderCullDistance) F(shaderFloat64)
    F(shaderInt64) F(shaderInt16) F(variableMultisampleRate)
#undef F
    j.endObj();

    j.beginObj("limits");
    j.integer("maxImageDimension2D", props_.limits.maxImageDimension2D);
    j.integer("maxPushConstantsSize", props_.limits.maxPushConstantsSize);
    j.integer("maxBoundDescriptorSets", props_.limits.maxBoundDescriptorSets);
    j.num("maxSamplerAnisotropy", props_.limits.maxSamplerAnisotropy);
    j.integer("maxComputeWorkGroupInvocations", props_.limits.maxComputeWorkGroupInvocations);
    j.integer("framebufferColorSampleCounts", props_.limits.framebufferColorSampleCounts);
    j.num("timestampPeriodNs", props_.limits.timestampPeriod);
    j.boolean("timestampComputeAndGraphics", props_.limits.timestampComputeAndGraphics == VK_TRUE);
    j.endObj();

    j.beginArr("memoryHeaps");
    for (uint32_t i = 0; i < memProps_.memoryHeapCount; ++i) {
        j.beginObj();
        j.integer("sizeMiB", static_cast<int64_t>(memProps_.memoryHeaps[i].size / (1024 * 1024)));
        j.boolean("deviceLocal", (memProps_.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0);
        j.endObj();
    }
    j.endArr();

    j.beginArr("instanceExtensions");
    for (auto &e : instanceExts_) j.str(nullptr, e);
    j.endArr();
    j.beginArr("deviceExtensions");
    for (auto &e : deviceExts_) j.str(nullptr, e);
    j.endArr();

    // Antrian grafis.
    fn_->vkGetPhysicalDeviceQueueFamilyProperties(phys_, &n, nullptr);
    std::vector<VkQueueFamilyProperties> qf(n);
    fn_->vkGetPhysicalDeviceQueueFamilyProperties(phys_, &n, qf.data());
    bool found = false;
    uint32_t tsBits = 0;
    for (uint32_t i = 0; i < n; ++i) {
        if (qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
            queueFamily_ = i;
            tsBits = qf[i].timestampValidBits;
            found = true;
            break;
        }
    }
    j.integer("queueFamilyCount", n);
    j.integer("graphicsTimestampValidBits", tsBits);
    j.endObj();  // device
    if (!found) return fail("Tidak ada antrian grafis");

    swapchainExt_ = hasDevExt(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    std::vector<const char *> devEnable;
    if (swapchainExt_ && hasInstanceExt(VK_KHR_SURFACE_EXTENSION_NAME)) devEnable.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    else swapchainExt_ = false;

    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = queueFamily_;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = static_cast<uint32_t>(devEnable.size());
    dci.ppEnabledExtensionNames = devEnable.data();
    step("vkCreateDevice");
    r = fn_->vkCreateDevice(phys_, &dci, nullptr, &device_);
    if (r != VK_SUCCESS) return fail("vkCreateDevice gagal: " + vkResultStr(r));

#define LOADD(nm) fn_->nm = reinterpret_cast<PFN_##nm>(fn_->vkGetDeviceProcAddr(device_, #nm)); if (!fn_->nm) return fail("Fungsi device hilang: " #nm);
    NSCM_DEVICE_FNS(LOADD)
#undef LOADD
    if (swapchainExt_) {
#define LOADS(nm) fn_->nm = reinterpret_cast<PFN_##nm>(fn_->vkGetDeviceProcAddr(device_, #nm)); if (!fn_->nm) swapchainExt_ = false;
        NSCM_SWAPCHAIN_FNS(LOADS)
#undef LOADS
    }
    fn_->vkGetDeviceQueue(device_, queueFamily_, 0, &queue_);

    VkCommandPoolCreateInfo cpi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cpi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cpi.queueFamilyIndex = queueFamily_;
    r = fn_->vkCreateCommandPool(device_, &cpi, nullptr, &cmdPool_);
    if (r != VK_SUCCESS) return fail("vkCreateCommandPool gagal: " + vkResultStr(r));

    VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    smi.codeSize = sizeof(kSceneVertSpv);
    smi.pCode = kSceneVertSpv;
    step("Kompilasi shader vertex");
    r = fn_->vkCreateShaderModule(device_, &smi, nullptr, &vert_);
    if (r != VK_SUCCESS) return fail("Shader vertex gagal: " + vkResultStr(r));
    smi.codeSize = sizeof(kSceneFragSpv);
    smi.pCode = kSceneFragSpv;
    r = fn_->vkCreateShaderModule(device_, &smi, nullptr, &frag_);
    if (r != VK_SUCCESS) return fail("Shader fragment gagal: " + vkResultStr(r));

    VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT, 0, 16};
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pcr;
    r = fn_->vkCreatePipelineLayout(device_, &pli, nullptr, &pipelineLayout_);
    if (r != VK_SUCCESS) return fail("Pipeline layout gagal: " + vkResultStr(r));
    step("Device siap");
    return true;
}

bool VkTestContext::createPipeline(VkRenderPass rp, VkPipeline *out) {
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vert_, "main", nullptr};
    stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, frag_, "main", nullptr};
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_CLOCKWISE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState cba{};
    cba.colorWriteMask = 0xF;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 1;
    cb.pAttachments = &cba;
    VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    ds.dynamicStateCount = 2;
    ds.pDynamicStates = dyn;
    VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gp.stageCount = 2;
    gp.pStages = stages;
    gp.pVertexInputState = &vi;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vp;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pColorBlendState = &cb;
    gp.pDynamicState = &ds;
    gp.layout = pipelineLayout_;
    gp.renderPass = rp;
    step("vkCreateGraphicsPipelines");
    VkResult r = fn_->vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &gp, nullptr, out);
    if (r != VK_SUCCESS) return fail("vkCreateGraphicsPipelines gagal: " + vkResultStr(r));
    return true;
}

static int32_t findMemType(const VkPhysicalDeviceMemoryProperties &mp, uint32_t bits, VkMemoryPropertyFlags want) {
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want) return static_cast<int32_t>(i);
    }
    return -1;
}

namespace {
struct PushConsts {
    float angle, aspect, scale, cols;
};

// Warna clear (UNORM): kira-kira (10, 14, 26).
constexpr float kClear[4] = {0.04f, 0.055f, 0.10f, 1.0f};

// Warna yang diharapkan pada titik NDC (x, y) untuk segitiga instans 0 tanpa rotasi.
bool expectedColor(float x, float y, float out[3]) {
    const float P[3][2] = {{0.0f, -0.8f}, {0.7f, 0.6f}, {-0.7f, 0.6f}};
    const float C[3][3] = {{1.0f, 0.45f, 0.05f}, {0.1f, 0.85f, 0.95f}, {0.95f, 0.95f, 1.0f}};
    float d = (P[1][1] - P[2][1]) * (P[0][0] - P[2][0]) + (P[2][0] - P[1][0]) * (P[0][1] - P[2][1]);
    float a = ((P[1][1] - P[2][1]) * (x - P[2][0]) + (P[2][0] - P[1][0]) * (y - P[2][1])) / d;
    float b = ((P[2][1] - P[0][1]) * (x - P[2][0]) + (P[0][0] - P[2][0]) * (y - P[2][1])) / d;
    float c = 1.0f - a - b;
    if (a < 0 || b < 0 || c < 0) return false;
    for (int k = 0; k < 3; ++k) out[k] = a * C[0][k] + b * C[1][k] + c * C[2][k];
    return true;
}
}  // namespace

bool VkTestContext::runOffscreen(int iterations, Json &j) {
    const uint32_t W = 256, H = 256;
    const VkFormat fmt = VK_FORMAT_R8G8B8A8_UNORM;
    auto &f = *fn_;
    VkImage img = VK_NULL_HANDLE;
    VkDeviceMemory imgMem = VK_NULL_HANDLE, bufMem = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkRenderPass rp = VK_NULL_HANDLE;
    VkFramebuffer fb = VK_NULL_HANDLE;
    VkPipeline pipe = VK_NULL_HANDLE;
    VkBuffer buf = VK_NULL_HANDLE;
    VkQueryPool qp = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    VkCommandBuffer cmds[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    bool ok = false;
    std::string err;

    j.beginObj("offscreen");
    j.integer("width", W);
    j.integer("height", H);
    do {
        VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = fmt;
        ici.extent = {W, H, 1};
        ici.mipLevels = 1;
        ici.arrayLayers = 1;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if (f.vkCreateImage(device_, &ici, nullptr, &img) != VK_SUCCESS) { err = "vkCreateImage gagal"; break; }
        VkMemoryRequirements mr;
        f.vkGetImageMemoryRequirements(device_, img, &mr);
        int32_t mt = findMemType(memProps_, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (mt < 0) mt = findMemType(memProps_, mr.memoryTypeBits, 0);
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.allocationSize = mr.size;
        mai.memoryTypeIndex = static_cast<uint32_t>(mt);
        if (mt < 0 || f.vkAllocateMemory(device_, &mai, nullptr, &imgMem) != VK_SUCCESS) { err = "Alokasi memori image gagal"; break; }
        f.vkBindImageMemory(device_, img, imgMem, 0);

        VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vci.image = img;
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = fmt;
        vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (f.vkCreateImageView(device_, &vci, nullptr, &view) != VK_SUCCESS) { err = "vkCreateImageView gagal"; break; }

        VkAttachmentDescription att{};
        att.format = fmt;
        att.samples = VK_SAMPLE_COUNT_1_BIT;
        att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        att.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        att.finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 1;
        sub.pColorAttachments = &ref;
        VkSubpassDependency dep{};
        dep.srcSubpass = 0;
        dep.dstSubpass = VK_SUBPASS_EXTERNAL;
        dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dep.dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT;
        dep.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        dep.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        VkRenderPassCreateInfo rpi{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        rpi.attachmentCount = 1;
        rpi.pAttachments = &att;
        rpi.subpassCount = 1;
        rpi.pSubpasses = &sub;
        rpi.dependencyCount = 1;
        rpi.pDependencies = &dep;
        if (f.vkCreateRenderPass(device_, &rpi, nullptr, &rp) != VK_SUCCESS) { err = "vkCreateRenderPass gagal"; break; }

        VkFramebufferCreateInfo fci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fci.renderPass = rp;
        fci.attachmentCount = 1;
        fci.pAttachments = &view;
        fci.width = W;
        fci.height = H;
        fci.layers = 1;
        if (f.vkCreateFramebuffer(device_, &fci, nullptr, &fb) != VK_SUCCESS) { err = "vkCreateFramebuffer gagal"; break; }
        if (!createPipeline(rp, &pipe)) { err = lastError_; break; }

        VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bci.size = W * H * 4;
        bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if (f.vkCreateBuffer(device_, &bci, nullptr, &buf) != VK_SUCCESS) { err = "vkCreateBuffer gagal"; break; }
        f.vkGetBufferMemoryRequirements(device_, buf, &mr);
        mt = findMemType(memProps_, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        bool coherent = mt >= 0;
        if (mt < 0) mt = findMemType(memProps_, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        mai.allocationSize = mr.size;
        mai.memoryTypeIndex = static_cast<uint32_t>(mt);
        if (mt < 0 || f.vkAllocateMemory(device_, &mai, nullptr, &bufMem) != VK_SUCCESS) { err = "Alokasi buffer baca-balik gagal"; break; }
        f.vkBindBufferMemory(device_, buf, bufMem, 0);

        uint32_t tsBits = 0;
        {
            uint32_t n = 0;
            f.vkGetPhysicalDeviceQueueFamilyProperties(phys_, &n, nullptr);
            std::vector<VkQueueFamilyProperties> qf(n);
            f.vkGetPhysicalDeviceQueueFamilyProperties(phys_, &n, qf.data());
            tsBits = qf[queueFamily_].timestampValidBits;
        }
        bool timestamps = tsBits > 0 && props_.limits.timestampPeriod > 0;
        if (timestamps) {
            VkQueryPoolCreateInfo qpi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            qpi.queryType = VK_QUERY_TYPE_TIMESTAMP;
            qpi.queryCount = 2;
            if (f.vkCreateQueryPool(device_, &qpi, nullptr, &qp) != VK_SUCCESS) timestamps = false;
        }

        VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cai.commandPool = cmdPool_;
        cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cai.commandBufferCount = 2;
        if (f.vkAllocateCommandBuffers(device_, &cai, cmds) != VK_SUCCESS) { err = "vkAllocateCommandBuffers gagal"; break; }

        // cmds[0]: validasi (1 instans + salin ke buffer). cmds[1]: beban grid 1024 instans.
        for (int c = 0; c < 2; ++c) {
            VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            f.vkBeginCommandBuffer(cmds[c], &bi);
            if (timestamps) {
                f.vkCmdResetQueryPool(cmds[c], qp, 0, 2);
                f.vkCmdWriteTimestamp(cmds[c], VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, qp, 0);
            }
            VkClearValue cv{};
            std::memcpy(cv.color.float32, kClear, sizeof kClear);
            VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            rbi.renderPass = rp;
            rbi.framebuffer = fb;
            rbi.renderArea = {{0, 0}, {W, H}};
            rbi.clearValueCount = 1;
            rbi.pClearValues = &cv;
            f.vkCmdBeginRenderPass(cmds[c], &rbi, VK_SUBPASS_CONTENTS_INLINE);
            f.vkCmdBindPipeline(cmds[c], VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
            VkViewport v{0, 0, float(W), float(H), 0, 1};
            VkRect2D sc{{0, 0}, {W, H}};
            f.vkCmdSetViewport(cmds[c], 0, 1, &v);
            f.vkCmdSetScissor(cmds[c], 0, 1, &sc);
            PushConsts pc = c == 0 ? PushConsts{0.0f, 1.0f, 1.0f, 1.0f} : PushConsts{0.3f, 1.0f, 0.05f, 32.0f};
            f.vkCmdPushConstants(cmds[c], pipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof pc, &pc);
            f.vkCmdDraw(cmds[c], 3, c == 0 ? 1 : 1024, 0, 0);
            f.vkCmdEndRenderPass(cmds[c]);
            if (timestamps) f.vkCmdWriteTimestamp(cmds[c], VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, qp, 1);
            if (c == 0) {
                VkBufferImageCopy region{};
                region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                region.imageExtent = {W, H, 1};
                f.vkCmdCopyImageToBuffer(cmds[c], img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buf, 1, &region);
                VkBufferMemoryBarrier bb{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
                bb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                bb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
                bb.srcQueueFamilyIndex = bb.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                bb.buffer = buf;
                bb.size = VK_WHOLE_SIZE;
                f.vkCmdPipelineBarrier(cmds[c], VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, nullptr, 1, &bb, 0, nullptr);
            }
            f.vkEndCommandBuffer(cmds[c]);
        }

        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        if (f.vkCreateFence(device_, &fi, nullptr, &fence) != VK_SUCCESS) { err = "vkCreateFence gagal"; break; }

        auto submitWait = [&](VkCommandBuffer cb, double *cpuMs) -> VkResult {
            VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
            si.commandBufferCount = 1;
            si.pCommandBuffers = &cb;
            auto t0 = Clock::now();
            VkResult r = f.vkQueueSubmit(queue_, 1, &si, fence);
            if (r != VK_SUCCESS) return r;
            r = f.vkWaitForFences(device_, 1, &fence, VK_TRUE, 5000000000ull);
            *cpuMs = msSince(t0, Clock::now());
            f.vkResetFences(device_, 1, &fence);
            return r;
        };
        auto gpuMs = [&](double *out) -> bool {
            if (!timestamps) return false;
            uint64_t ts[2] = {0, 0};
            if (f.vkGetQueryPoolResults(device_, qp, 0, 2, sizeof ts, ts, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) return false;
            uint64_t mask = tsBits >= 64 ? ~0ull : ((1ull << tsBits) - 1);
            uint64_t d = ((ts[1] & mask) - (ts[0] & mask)) & mask;
            *out = d * static_cast<double>(props_.limits.timestampPeriod) / 1e6;
            return true;
        };

        step("Render offscreen validasi");
        double firstMs = 0;
        VkResult r = submitWait(cmds[0], &firstMs);
        if (r != VK_SUCCESS) { err = "Submit validasi gagal: " + vkResultStr(r); break; }
        j.num("firstSubmitMs", firstMs);

        // Baca balik piksel.
        void *mapped = nullptr;
        if (f.vkMapMemory(device_, bufMem, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS) { err = "vkMapMemory gagal"; break; }
        if (!coherent) {
            VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
            range.memory = bufMem;
            range.size = VK_WHOLE_SIZE;
            f.vkInvalidateMappedMemoryRanges(device_, 1, &range);
        }
        const uint8_t *px = static_cast<const uint8_t *>(mapped);
        auto pixel = [&](uint32_t x, uint32_t y) { return px + (y * W + x) * 4; };
        int clearRef[3] = {int(std::lround(kClear[0] * 255)), int(std::lround(kClear[1] * 255)), int(std::lround(kClear[2] * 255))};
        bool cornerOk = true;
        const uint32_t corners[3][2] = {{0, 0}, {W - 1, 0}, {W - 1, H - 1}};
        for (auto &cxy : corners) {
            const uint8_t *p = pixel(cxy[0], cxy[1]);
            for (int k = 0; k < 3; ++k) if (std::abs(int(p[k]) - clearRef[k]) > 2) cornerOk = false;
        }
        bool insideOk = true;
        double maxErr = 0;
        const uint32_t samples[4][2] = {{128, 128}, {128, 64}, {100, 170}, {160, 170}};
        j.beginArr("samples");
        for (auto &s : samples) {
            float x = (s[0] + 0.5f) / W * 2.0f - 1.0f;
            float y = (s[1] + 0.5f) / H * 2.0f - 1.0f;
            float e[3];
            const uint8_t *p = pixel(s[0], s[1]);
            j.beginObj();
            j.integer("x", s[0]);
            j.integer("y", s[1]);
            char rgb[32];
            snprintf(rgb, sizeof rgb, "%u,%u,%u", p[0], p[1], p[2]);
            j.str("rgb", rgb);
            if (expectedColor(x, y, e)) {
                for (int k = 0; k < 3; ++k) {
                    double d = std::fabs(p[k] / 255.0 - e[k]);
                    maxErr = std::max(maxErr, d);
                    if (d > 0.06) insideOk = false;
                }
                snprintf(rgb, sizeof rgb, "%d,%d,%d", int(std::lround(e[0] * 255)), int(std::lround(e[1] * 255)), int(std::lround(e[2] * 255)));
                j.str("expected", rgb);
            }
            j.endObj();
        }
        j.endArr();
        f.vkUnmapMemory(device_, bufMem);
        j.boolean("clearColorOk", cornerOk);
        j.boolean("triangleColorOk", insideOk);
        j.num("maxChannelError", maxErr);
        bool pixelsOk = cornerOk && insideOk;
        j.boolean("pixelCheckPassed", pixelsOk);
        double gv = 0;
        if (gpuMs(&gv)) j.num("validationGpuMs", gv);

        step("Beban offscreen grid 1024 instans");
        std::vector<double> cpuSamples, gpuSamples;
        for (int i = 0; i < iterations; ++i) {
            double ms = 0;
            r = submitWait(cmds[1], &ms);
            if (r != VK_SUCCESS) { err = "Submit beban gagal pada iterasi " + std::to_string(i) + ": " + vkResultStr(r); break; }
            cpuSamples.push_back(ms);
            if (gpuMs(&gv)) gpuSamples.push_back(gv);
        }
        j.integer("iterationsRequested", iterations);
        j.integer("instancesPerFrame", 1024);
        writeStats(j, "submitToFenceMs", computeStats(cpuSamples));
        if (!gpuSamples.empty()) writeStats(j, "gpuTimestampMs", computeStats(gpuSamples));
        j.boolean("gpuTimestampsAvailable", timestamps);
        if (!err.empty()) break;
        ok = pixelsOk;
        if (!pixelsOk) err = "Hasil render tidak sesuai piksel yang diharapkan";
    } while (false);

    if (device_) f.vkDeviceWaitIdle(device_);
    if (fence) f.vkDestroyFence(device_, fence, nullptr);
    if (cmds[0]) f.vkFreeCommandBuffers(device_, cmdPool_, 2, cmds);
    if (qp) f.vkDestroyQueryPool(device_, qp, nullptr);
    if (buf) f.vkDestroyBuffer(device_, buf, nullptr);
    if (bufMem) f.vkFreeMemory(device_, bufMem, nullptr);
    if (pipe) f.vkDestroyPipeline(device_, pipe, nullptr);
    if (fb) f.vkDestroyFramebuffer(device_, fb, nullptr);
    if (rp) f.vkDestroyRenderPass(device_, rp, nullptr);
    if (view) f.vkDestroyImageView(device_, view, nullptr);
    if (img) f.vkDestroyImage(device_, img, nullptr);
    if (imgMem) f.vkFreeMemory(device_, imgMem, nullptr);

    j.boolean("passed", ok);
    if (!err.empty()) {
        j.str("error", err);
        lastError_ = err;
        step("ERROR: " + err);
    }
    j.endObj();
    return ok;
}

bool VkTestContext::runOnSurface(VkSurfaceKHR surface, uint32_t width, uint32_t height, int durationMs,
                                 const std::atomic<bool> &cancel, Json &j) {
    auto &f = *fn_;
    j.beginObj("onscreen");
    std::string err;
    bool ok = false;
    VkSwapchainKHR sc = VK_NULL_HANDLE;
    VkRenderPass rp = VK_NULL_HANDLE;
    VkPipeline pipe = VK_NULL_HANDLE;
    std::vector<VkImageView> views;
    std::vector<VkFramebuffer> fbs;
    std::vector<VkSemaphore> renderDone;
    VkSemaphore acquired = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    do {
        if (!swapchainExt_ || !f.vkGetPhysicalDeviceSurfaceCapabilitiesKHR) { err = "VK_KHR_swapchain tidak tersedia"; break; }
        VkBool32 supported = VK_FALSE;
        f.vkGetPhysicalDeviceSurfaceSupportKHR(phys_, queueFamily_, surface, &supported);
        if (!supported) { err = "Antrian tidak mendukung present ke surface"; break; }
        VkSurfaceCapabilitiesKHR caps{};
        VkResult r = f.vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phys_, surface, &caps);
        if (r != VK_SUCCESS) { err = "Surface capabilities gagal: " + vkResultStr(r); break; }
        uint32_t n = 0;
        f.vkGetPhysicalDeviceSurfaceFormatsKHR(phys_, surface, &n, nullptr);
        std::vector<VkSurfaceFormatKHR> formats(n);
        if (n) f.vkGetPhysicalDeviceSurfaceFormatsKHR(phys_, surface, &n, formats.data());
        if (formats.empty()) { err = "Surface tanpa format"; break; }
        VkSurfaceFormatKHR sf = formats[0];
        for (auto &cand : formats) {
            if (cand.format == VK_FORMAT_R8G8B8A8_UNORM || cand.format == VK_FORMAT_B8G8R8A8_UNORM) { sf = cand; break; }
        }
        VkExtent2D ext = caps.currentExtent;
        if (ext.width == 0xFFFFFFFFu) ext = {width, height};
        if (ext.width == 0 || ext.height == 0) { err = "Ukuran surface 0"; break; }
        uint32_t imgCount = caps.minImageCount + 1;
        if (caps.maxImageCount > 0) imgCount = std::min(imgCount, caps.maxImageCount);
        VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        const VkCompositeAlphaFlagBitsKHR alphas[4] = {VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
                                                       VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR};
        for (auto a : alphas) if (caps.supportedCompositeAlpha & a) { alpha = a; break; }

        VkSwapchainCreateInfoKHR sci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        sci.surface = surface;
        sci.minImageCount = imgCount;
        sci.imageFormat = sf.format;
        sci.imageColorSpace = sf.colorSpace;
        sci.imageExtent = ext;
        sci.imageArrayLayers = 1;
        sci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        sci.preTransform = caps.currentTransform;
        sci.compositeAlpha = alpha;
        sci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
        sci.clipped = VK_TRUE;
        step("vkCreateSwapchainKHR");
        r = f.vkCreateSwapchainKHR(device_, &sci, nullptr, &sc);
        if (r != VK_SUCCESS) { err = "vkCreateSwapchainKHR gagal: " + vkResultStr(r); break; }
        j.integer("width", ext.width);
        j.integer("height", ext.height);
        j.integer("format", sf.format);
        j.str("presentMode", "FIFO (vsync)");
        j.integer("preTransform", caps.currentTransform);

        f.vkGetSwapchainImagesKHR(device_, sc, &n, nullptr);
        std::vector<VkImage> images(n);
        f.vkGetSwapchainImagesKHR(device_, sc, &n, images.data());
        j.integer("swapchainImages", n);

        VkAttachmentDescription att{};
        att.format = sf.format;
        att.samples = VK_SAMPLE_COUNT_1_BIT;
        att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        att.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        att.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 1;
        sub.pColorAttachments = &ref;
        VkSubpassDependency dep{};
        dep.srcSubpass = VK_SUBPASS_EXTERNAL;
        dep.dstSubpass = 0;
        dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        VkRenderPassCreateInfo rpi{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        rpi.attachmentCount = 1;
        rpi.pAttachments = &att;
        rpi.subpassCount = 1;
        rpi.pSubpasses = &sub;
        rpi.dependencyCount = 1;
        rpi.pDependencies = &dep;
        if (f.vkCreateRenderPass(device_, &rpi, nullptr, &rp) != VK_SUCCESS) { err = "Render pass swapchain gagal"; break; }
        if (!createPipeline(rp, &pipe)) { err = lastError_; break; }

        bool setupOk = true;
        for (VkImage im : images) {
            VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vci.image = im;
            vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
            vci.format = sf.format;
            vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            VkImageView v;
            if (f.vkCreateImageView(device_, &vci, nullptr, &v) != VK_SUCCESS) { setupOk = false; break; }
            views.push_back(v);
            VkFramebufferCreateInfo fci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
            fci.renderPass = rp;
            fci.attachmentCount = 1;
            fci.pAttachments = &v;
            fci.width = ext.width;
            fci.height = ext.height;
            fci.layers = 1;
            VkFramebuffer fbo;
            if (f.vkCreateFramebuffer(device_, &fci, nullptr, &fbo) != VK_SUCCESS) { setupOk = false; break; }
            fbs.push_back(fbo);
            VkSemaphoreCreateInfo semi{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
            VkSemaphore s;
            if (f.vkCreateSemaphore(device_, &semi, nullptr, &s) != VK_SUCCESS) { setupOk = false; break; }
            renderDone.push_back(s);
        }
        if (!setupOk) { err = "Pembuatan view/framebuffer swapchain gagal"; break; }
        VkSemaphoreCreateInfo semi{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        f.vkCreateSemaphore(device_, &semi, nullptr, &acquired);
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        f.vkCreateFence(device_, &fi, nullptr, &fence);
        VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cai.commandPool = cmdPool_;
        cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cai.commandBufferCount = 1;
        f.vkAllocateCommandBuffers(device_, &cai, &cmd);

        step("Loop render ke layar");
        std::vector<double> frameMs;
        auto start = Clock::now();
        auto last = start;
        int frames = 0;
        bool cancelled = false;
        std::string loopErr;
        while (true) {
            if (cancel.load()) { cancelled = true; break; }
            auto now = Clock::now();
            if (msSince(start, now) >= durationMs) break;
            f.vkWaitForFences(device_, 1, &fence, VK_TRUE, 2000000000ull);
            uint32_t idx = 0;
            r = f.vkAcquireNextImageKHR(device_, sc, 1000000000ull, acquired, VK_NULL_HANDLE, &idx);
            if (r == VK_ERROR_OUT_OF_DATE_KHR) { loopErr = "Swapchain usang (ukuran/rotasi berubah)"; break; }
            if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) { loopErr = "vkAcquireNextImageKHR: " + vkResultStr(r); break; }
            f.vkResetFences(device_, 1, &fence);
            f.vkResetCommandBuffer(cmd, 0);
            VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            f.vkBeginCommandBuffer(cmd, &bi);
            VkClearValue cv{};
            float t = static_cast<float>(msSince(start, now) / 1000.0);
            cv.color.float32[0] = kClear[0];
            cv.color.float32[1] = kClear[1] + 0.03f * std::sin(t);
            cv.color.float32[2] = kClear[2] + 0.05f * std::sin(t * 0.7f);
            cv.color.float32[3] = 1.0f;
            VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            rbi.renderPass = rp;
            rbi.framebuffer = fbs[idx];
            rbi.renderArea = {{0, 0}, ext};
            rbi.clearValueCount = 1;
            rbi.pClearValues = &cv;
            f.vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
            f.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
            VkViewport v{0, 0, float(ext.width), float(ext.height), 0, 1};
            VkRect2D scr{{0, 0}, ext};
            f.vkCmdSetViewport(cmd, 0, 1, &v);
            f.vkCmdSetScissor(cmd, 0, 1, &scr);
            PushConsts pc{t * 1.5f, float(ext.width) / float(ext.height), 0.06f, 16.0f};
            f.vkCmdPushConstants(cmd, pipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof pc, &pc);
            f.vkCmdDraw(cmd, 3, 256, 0, 0);
            PushConsts big{t, float(ext.width) / float(ext.height), 0.55f, 1.0f};
            f.vkCmdPushConstants(cmd, pipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof big, &big);
            f.vkCmdDraw(cmd, 3, 1, 0, 0);
            f.vkCmdEndRenderPass(cmd);
            f.vkEndCommandBuffer(cmd);
            VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
            si.waitSemaphoreCount = 1;
            si.pWaitSemaphores = &acquired;
            si.pWaitDstStageMask = &waitStage;
            si.commandBufferCount = 1;
            si.pCommandBuffers = &cmd;
            si.signalSemaphoreCount = 1;
            si.pSignalSemaphores = &renderDone[idx];
            r = f.vkQueueSubmit(queue_, 1, &si, fence);
            if (r != VK_SUCCESS) { loopErr = "vkQueueSubmit: " + vkResultStr(r); break; }
            VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
            pi.waitSemaphoreCount = 1;
            pi.pWaitSemaphores = &renderDone[idx];
            pi.swapchainCount = 1;
            pi.pSwapchains = &sc;
            pi.pImageIndices = &idx;
            r = f.vkQueuePresentKHR(queue_, &pi);
            auto after = Clock::now();
            if (frames > 0) frameMs.push_back(msSince(last, after));
            last = after;
            ++frames;
            if (r == VK_ERROR_OUT_OF_DATE_KHR) { loopErr = "Swapchain usang saat present"; break; }
            if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) { loopErr = "vkQueuePresentKHR: " + vkResultStr(r); break; }
        }
        f.vkDeviceWaitIdle(device_);
        double total = msSince(start, Clock::now());
        j.integer("frames", frames);
        j.num("durationMs", total);
        j.num("avgFps", total > 0 ? frames * 1000.0 / total : 0.0);
        writeStats(j, "frameTimeMs", computeStats(frameMs));
        j.integer("instancesPerFrame", 257);
        j.boolean("cancelled", cancelled);
        if (!loopErr.empty()) err = loopErr;
        ok = loopErr.empty() && !cancelled && frames > 0;
    } while (false);

    if (device_) f.vkDeviceWaitIdle(device_);
    if (cmd) f.vkFreeCommandBuffers(device_, cmdPool_, 1, &cmd);
    if (fence) f.vkDestroyFence(device_, fence, nullptr);
    if (acquired) f.vkDestroySemaphore(device_, acquired, nullptr);
    for (auto s : renderDone) f.vkDestroySemaphore(device_, s, nullptr);
    for (auto fb : fbs) f.vkDestroyFramebuffer(device_, fb, nullptr);
    for (auto v : views) f.vkDestroyImageView(device_, v, nullptr);
    if (pipe) f.vkDestroyPipeline(device_, pipe, nullptr);
    if (rp) f.vkDestroyRenderPass(device_, rp, nullptr);
    if (sc) f.vkDestroySwapchainKHR(device_, sc, nullptr);
    j.boolean("passed", ok);
    if (!err.empty()) {
        j.str("error", err);
        lastError_ = err;
        step("ERROR: " + err);
    }
    j.endObj();
    return ok;
}

}  // namespace nscm
