/**
 * @file probe.cpp
 * @brief Logging, device bring-up and resource helpers for the V03/V04 probe.
 */

#include "probe.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <vector>

ProbeDevice g_dev = {};

namespace {
int g_checks = 0;
int g_failures = 0;
VkDeviceSize g_allocated_bytes = 0;
const double kTickHz = 19200000.0;

VkCommandPool g_pool = VK_NULL_HANDLE;
VkCommandBuffer g_cmd = VK_NULL_HANDLE;
VkFence g_fence = VK_NULL_HANDLE;

/** Previous log line, so repeated identical notes collapse to a counter. */
char g_last_line[512] = "";
int g_repeat = 0;
} // namespace

/* ------------------------------------------------------------------------- */
/* Logging                                                                   */
/* ------------------------------------------------------------------------- */

static void
log_write(const char *line)
{
    std::printf("%s\n", line);
    consoleUpdate(nullptr);

    std::FILE *f = std::fopen("sdmc:/rt64-vk.log", "a");
    if (f) {
        std::fprintf(f, "%s\n", line);
        std::fclose(f);
    }
}

void
probe_log(const char *fmt, ...)
{
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);

    if (std::strcmp(line, g_last_line) == 0) {
        g_repeat++;
        if (g_repeat == 1)
            log_write("  (previous line repeats)");
        return;
    }

    g_repeat = 0;
    std::snprintf(g_last_line, sizeof(g_last_line), "%s", line);
    log_write(line);
}

void
note(const char *fmt, ...)
{
    char body[460];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);
    probe_log("[i] %s", body);
}

void
check(const char *id, bool ok, const char *fmt, ...)
{
    char body[420];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);

    g_checks++;
    if (!ok)
        g_failures++;
    probe_log("[%s] %s %s", ok ? "PASS" : "FAIL", id, body);
}

int probe_checks()
{
    return g_checks;
}

int probe_failures()
{
    return g_failures;
}

double
probe_ms()
{
    return static_cast<double>(svcGetSystemTick()) * 1000.0 / kTickHz;
}

const char *
vk_result_str(VkResult r)
{
    switch (r) {
    case VK_SUCCESS: return "VK_SUCCESS";
    case VK_NOT_READY: return "VK_NOT_READY";
    case VK_TIMEOUT: return "VK_TIMEOUT";
    case VK_INCOMPLETE: return "VK_INCOMPLETE";
    case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
    case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
    case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
    case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
    case VK_ERROR_MEMORY_MAP_FAILED: return "VK_ERROR_MEMORY_MAP_FAILED";
    case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
    case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
    case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT";
    case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
    case VK_ERROR_TOO_MANY_OBJECTS: return "VK_ERROR_TOO_MANY_OBJECTS";
    case VK_ERROR_FORMAT_NOT_SUPPORTED: return "VK_ERROR_FORMAT_NOT_SUPPORTED";
    case VK_ERROR_FRAGMENTED_POOL: return "VK_ERROR_FRAGMENTED_POOL";
    case VK_ERROR_OUT_OF_POOL_MEMORY: return "VK_ERROR_OUT_OF_POOL_MEMORY";
    default: return "VK_ERROR_(other)";
    }
}

const char *
probe_vendor_name(uint32_t vendor_id)
{
    switch (vendor_id) {
    case 0x10de: return "NVIDIA";
    case 0x1002: return "AMD";
    case 0x8086: return "Intel";
    case 0x13b5: return "ARM";
    default: return "other";
    }
}

/* ------------------------------------------------------------------------- */
/* Device                                                                    */
/* ------------------------------------------------------------------------- */

uint32_t
probe_memory_type(uint32_t bits, VkMemoryPropertyFlags required)
{
    for (uint32_t i = 0; i < g_dev.mem.memoryTypeCount; i++) {
        if ((bits & (1u << i)) == 0)
            continue;
        if ((g_dev.mem.memoryTypes[i].propertyFlags & required) == required)
            return i;
    }
    return UINT32_MAX;
}

bool
probe_init_vulkan()
{
    VkApplicationInfo app = {};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "SSSVRecomp-NX V03/V04";
    app.applicationVersion = 1;
    app.pEngineName = "none";
    app.apiVersion = VK_API_VERSION_1_2;

    VkInstanceCreateInfo ici = {};
    ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ici.pApplicationInfo = &app;

    const double t_instance = probe_ms();
    VkResult r = vkCreateInstance(&ici, nullptr, &g_dev.instance);
    note("V05 init: vkCreateInstance %.2f ms", probe_ms() - t_instance);
    check("V00-01", r == VK_SUCCESS, "vkCreateInstance -> %s",
          vk_result_str(r));
    if (r != VK_SUCCESS)
        return false;

    if (!sssv_load_instance(g_dev.instance))
        return false;

    uint32_t count = 0;
    r = vkEnumeratePhysicalDevices(g_dev.instance, &count, nullptr);
    check("V00-02", r == VK_SUCCESS && count >= 1,
          "vkEnumeratePhysicalDevices -> %s count=%u", vk_result_str(r), count);
    if (r != VK_SUCCESS || count < 1)
        return false;

    VkPhysicalDevice devices[4] = {};
    if (count > 4)
        count = 4;
    r = vkEnumeratePhysicalDevices(g_dev.instance, &count, devices);
    if (r != VK_SUCCESS)
        return false;
    g_dev.physical = devices[0];

    vkGetPhysicalDeviceProperties(g_dev.physical, &g_dev.props);
    vkGetPhysicalDeviceMemoryProperties(g_dev.physical, &g_dev.mem);

    g_dev.indexing.sType =
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES;
    g_dev.indexing_props.sType =
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES;
    VkPhysicalDeviceFeatures2 f2 = {};
    f2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    f2.pNext = &g_dev.indexing;
    g_dev.indexing.pNext = &g_dev.scalar;
    g_dev.scalar.sType =
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SCALAR_BLOCK_LAYOUT_FEATURES;
    g_dev.scalar.pNext = nullptr;
    vkGetPhysicalDeviceFeatures2(g_dev.physical, &f2);
    g_dev.features = f2.features;
    /* Properties structs must be queried through Properties2, never chained
     * into a Features2 query (VUID-VkPhysicalDeviceFeatures2-pNext-pNext). */
    VkPhysicalDeviceProperties2 p2 = {};
    p2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    p2.pNext = &g_dev.indexing_props;
    vkGetPhysicalDeviceProperties2(g_dev.physical, &p2);

    note("device vendor=0x%04x (%s) name=%s api=%u.%u.%u",
         g_dev.props.vendorID, probe_vendor_name(g_dev.props.vendorID),
         g_dev.props.deviceName, VK_VERSION_MAJOR(g_dev.props.apiVersion),
         VK_VERSION_MINOR(g_dev.props.apiVersion),
         VK_VERSION_PATCH(g_dev.props.apiVersion));

    uint32_t families = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(g_dev.physical, &families, nullptr);
    if (families == 0)
        return false;
    VkQueueFamilyProperties qf[8] = {};
    if (families > 8)
        families = 8;
    vkGetPhysicalDeviceQueueFamilyProperties(g_dev.physical, &families, qf);

    g_dev.queue_family = UINT32_MAX;
    for (uint32_t i = 0; i < families; i++) {
        const VkQueueFlags need =
            VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
        if ((qf[i].queueFlags & need) == need) {
            g_dev.queue_family = i;
            break;
        }
    }
    check("V00-03", g_dev.queue_family != UINT32_MAX,
          "graphics+compute queue family found (families=%u index=%u)", families,
          g_dev.queue_family);
    if (g_dev.queue_family == UINT32_MAX)
        return false;

    float priority = 1.0f;
    VkDeviceQueueCreateInfo qci = {};
    qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qci.queueFamilyIndex = g_dev.queue_family;
    qci.queueCount = 1;
    qci.pQueuePriorities = &priority;

    /* Enable exactly the descriptor-indexing features RT64's layouts use and
     * the device reports. Enabling an unsupported bit fails device creation,
     * so every bit is gated on the queried value. */
    VkPhysicalDeviceDescriptorIndexingFeatures idx = {};
    idx.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES;
    idx.runtimeDescriptorArray = g_dev.indexing.runtimeDescriptorArray;
    idx.descriptorBindingPartiallyBound =
        g_dev.indexing.descriptorBindingPartiallyBound;
    idx.descriptorBindingVariableDescriptorCount =
        g_dev.indexing.descriptorBindingVariableDescriptorCount;
    idx.descriptorBindingSampledImageUpdateAfterBind =
        g_dev.indexing.descriptorBindingSampledImageUpdateAfterBind;
    idx.descriptorBindingStorageImageUpdateAfterBind =
        g_dev.indexing.descriptorBindingStorageImageUpdateAfterBind;
    idx.descriptorBindingStorageBufferUpdateAfterBind =
        g_dev.indexing.descriptorBindingStorageBufferUpdateAfterBind;
    idx.descriptorBindingUniformTexelBufferUpdateAfterBind =
        g_dev.indexing.descriptorBindingUniformTexelBufferUpdateAfterBind;
    idx.descriptorBindingStorageTexelBufferUpdateAfterBind =
        g_dev.indexing.descriptorBindingStorageTexelBufferUpdateAfterBind;
    idx.descriptorBindingUniformBufferUpdateAfterBind =
        g_dev.indexing.descriptorBindingUniformBufferUpdateAfterBind;
    idx.shaderSampledImageArrayNonUniformIndexing =
        g_dev.indexing.shaderSampledImageArrayNonUniformIndexing;
    idx.shaderStorageImageArrayNonUniformIndexing =
        g_dev.indexing.shaderStorageImageArrayNonUniformIndexing;
    idx.shaderStorageBufferArrayNonUniformIndexing =
        g_dev.indexing.shaderStorageBufferArrayNonUniformIndexing;
    idx.shaderUniformTexelBufferArrayNonUniformIndexing =
        g_dev.indexing.shaderUniformTexelBufferArrayNonUniformIndexing;
    idx.shaderStorageTexelBufferArrayNonUniformIndexing =
        g_dev.indexing.shaderStorageTexelBufferArrayNonUniformIndexing;

    VkPhysicalDeviceFeatures2 enabled = {};
    enabled.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    enabled.pNext = &idx;
    enabled.features.shaderStorageImageWriteWithoutFormat =
        g_dev.features.shaderStorageImageWriteWithoutFormat;
    enabled.features.shaderStorageImageReadWithoutFormat =
        g_dev.features.shaderStorageImageReadWithoutFormat;
    enabled.features.fragmentStoresAndAtomics =
        g_dev.features.fragmentStoresAndAtomics;
    enabled.features.vertexPipelineStoresAndAtomics =
        g_dev.features.vertexPipelineStoresAndAtomics;
    enabled.features.dualSrcBlend = g_dev.features.dualSrcBlend;
    enabled.features.independentBlend = g_dev.features.independentBlend;
    enabled.features.shaderInt64 = VK_FALSE;

    /* Optional device extensions: enable only what the driver advertises.
     * VK_EXT_depth_clip_enable reproduces RT64's `depthClipEnabled = !NoN`;
     * VK_EXT_pipeline_creation_feedback supplies per-pipeline compile evidence;
     * VK_EXT_memory_budget exposes driver heap usage for the churn fixture. */
    uint32_t ext_count = 0;
    vkEnumerateDeviceExtensionProperties(g_dev.physical, nullptr, &ext_count,
                                         nullptr);
    std::vector<VkExtensionProperties> extensions(ext_count);
    if (ext_count > 0)
        vkEnumerateDeviceExtensionProperties(g_dev.physical, nullptr, &ext_count,
                                             extensions.data());
    for (const VkExtensionProperties &e : extensions) {
        if (std::strcmp(e.extensionName, VK_EXT_DEPTH_CLIP_ENABLE_EXTENSION_NAME) == 0)
            g_dev.depth_clip_enable = true;
        else if (std::strcmp(e.extensionName, VK_EXT_PIPELINE_CREATION_FEEDBACK_EXTENSION_NAME) == 0)
            g_dev.pipeline_creation_feedback = true;
        else if (std::strcmp(e.extensionName, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME) == 0)
            g_dev.memory_budget = true;
    }
    const char *device_extensions[3] = {};
    uint32_t device_extension_count = 0;
    if (g_dev.depth_clip_enable)
        device_extensions[device_extension_count++] = VK_EXT_DEPTH_CLIP_ENABLE_EXTENSION_NAME;
    if (g_dev.pipeline_creation_feedback)
        device_extensions[device_extension_count++] = VK_EXT_PIPELINE_CREATION_FEEDBACK_EXTENSION_NAME;
    if (g_dev.memory_budget)
        device_extensions[device_extension_count++] = VK_EXT_MEMORY_BUDGET_EXTENSION_NAME;

    VkDeviceCreateInfo dci = {};
    dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dci.enabledExtensionCount = device_extension_count;
    dci.ppEnabledExtensionNames = device_extensions;
    /* plume enables VK_EXT_scalar_block_layout for RT64's -fvk-use-dx-layout
     * buffers; the SSBO/RDPParams layout requires it (vec3 at offset 92). */
    VkPhysicalDeviceScalarBlockLayoutFeatures scalar_enabled = {};
    scalar_enabled.sType =
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SCALAR_BLOCK_LAYOUT_FEATURES;
    scalar_enabled.scalarBlockLayout = g_dev.scalar.scalarBlockLayout;
    scalar_enabled.pNext = &enabled;
    dci.pNext = &scalar_enabled;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;

    const double t_device = probe_ms();
    r = vkCreateDevice(g_dev.physical, &dci, nullptr, &g_dev.device);
    note("V05 init: vkCreateDevice %.2f ms", probe_ms() - t_device);
    check("V00-04", r == VK_SUCCESS, "vkCreateDevice -> %s", vk_result_str(r));
    if (r != VK_SUCCESS)
        return false;

    if (!sssv_load_device(g_dev.device))
        return false;

    vkGetDeviceQueue(g_dev.device, g_dev.queue_family, 0, &g_dev.queue);
    check("V00-05", g_dev.queue != VK_NULL_HANDLE, "vkGetDeviceQueue -> handle",
          "");
    if (g_dev.queue == VK_NULL_HANDLE)
        return false;

    VkCommandPoolCreateInfo pci = {};
    pci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pci.queueFamilyIndex = g_dev.queue_family;
    r = vkCreateCommandPool(g_dev.device, &pci, nullptr, &g_pool);
    if (r != VK_SUCCESS) {
        check("V00-06", false, "vkCreateCommandPool -> %s", vk_result_str(r));
        return false;
    }

    VkCommandBufferAllocateInfo cbi = {};
    cbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cbi.commandPool = g_pool;
    cbi.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbi.commandBufferCount = 1;
    r = vkAllocateCommandBuffers(g_dev.device, &cbi, &g_cmd);
    if (r != VK_SUCCESS) {
        check("V00-06", false, "vkAllocateCommandBuffers -> %s",
              vk_result_str(r));
        return false;
    }

    VkFenceCreateInfo fci = {};
    fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    r = vkCreateFence(g_dev.device, &fci, nullptr, &g_fence);
    check("V00-06", r == VK_SUCCESS, "command pool/buffer/fence -> %s",
          vk_result_str(r));
    return r == VK_SUCCESS;
}

void
probe_shutdown_vulkan()
{
    if (g_dev.device != VK_NULL_HANDLE)
        vkDeviceWaitIdle(g_dev.device);
    if (g_fence != VK_NULL_HANDLE)
        vkDestroyFence(g_dev.device, g_fence, nullptr);
    if (g_pool != VK_NULL_HANDLE)
        vkDestroyCommandPool(g_dev.device, g_pool, nullptr);
    if (g_dev.device != VK_NULL_HANDLE)
        vkDestroyDevice(g_dev.device, nullptr);
    if (g_dev.instance != VK_NULL_HANDLE)
        vkDestroyInstance(g_dev.instance, nullptr);
}

/* ------------------------------------------------------------------------- */
/* Resources                                                                 */
/* ------------------------------------------------------------------------- */

bool
probe_submit(const char *label, void (*record)(VkCommandBuffer, void *),
             void *user)
{
    VkResult r = vkResetCommandBuffer(g_cmd, 0);
    if (r != VK_SUCCESS) {
        note("%s: vkResetCommandBuffer -> %s", label, vk_result_str(r));
        return false;
    }

    VkCommandBufferBeginInfo bi = {};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    r = vkBeginCommandBuffer(g_cmd, &bi);
    if (r != VK_SUCCESS) {
        note("%s: vkBeginCommandBuffer -> %s", label, vk_result_str(r));
        return false;
    }

    record(g_cmd, user);

    r = vkEndCommandBuffer(g_cmd);
    if (r != VK_SUCCESS) {
        note("%s: vkEndCommandBuffer -> %s", label, vk_result_str(r));
        return false;
    }

    VkSubmitInfo si = {};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &g_cmd;
    r = vkQueueSubmit(g_dev.queue, 1, &si, g_fence);
    if (r != VK_SUCCESS) {
        note("%s: vkQueueSubmit -> %s", label, vk_result_str(r));
        return false;
    }

    r = vkWaitForFences(g_dev.device, 1, &g_fence, VK_TRUE, UINT64_MAX);
    if (r != VK_SUCCESS) {
        note("%s: vkWaitForFences -> %s", label, vk_result_str(r));
        return false;
    }

    vkResetFences(g_dev.device, 1, &g_fence);
    return true;
}

bool
probe_create_buffer(VkDeviceSize size, VkBufferUsageFlags usage,
                    ProbeBuffer *out)
{
    std::memset(out, 0, sizeof(*out));

    VkBufferCreateInfo bci = {};
    bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.size = size;
    bci.usage = usage;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VkResult r = vkCreateBuffer(g_dev.device, &bci, nullptr, &out->buffer);
    if (r != VK_SUCCESS) {
        note("vkCreateBuffer(%llu) -> %s", (unsigned long long)size,
             vk_result_str(r));
        return false;
    }

    VkMemoryRequirements req = {};
    vkGetBufferMemoryRequirements(g_dev.device, out->buffer, &req);
    const uint32_t type = probe_memory_type(
        req.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (type == UINT32_MAX) {
        note("no host-visible coherent memory type for buffer");
        return false;
    }

    VkMemoryAllocateInfo ai = {};
    ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = type;
    r = vkAllocateMemory(g_dev.device, &ai, nullptr, &out->memory);
    if (r != VK_SUCCESS) {
        note("vkAllocateMemory(buffer %llu bytes) -> %s",
             (unsigned long long)req.size, vk_result_str(r));
        return false;
    }
    g_allocated_bytes += req.size;
    out->allocated_bytes = req.size;

    r = vkBindBufferMemory(g_dev.device, out->buffer, out->memory, 0);
    if (r != VK_SUCCESS) {
        note("vkBindBufferMemory -> %s", vk_result_str(r));
        return false;
    }

    r = vkMapMemory(g_dev.device, out->memory, 0, VK_WHOLE_SIZE, 0,
                    &out->mapped);
    if (r != VK_SUCCESS) {
        note("vkMapMemory -> %s", vk_result_str(r));
        return false;
    }

    std::memset(out->mapped, 0, static_cast<size_t>(size));
    out->size = size;
    return true;
}

void
probe_upload(ProbeBuffer *b, const void *src, VkDeviceSize size)
{
    if (size > b->size)
        size = b->size;
    std::memcpy(b->mapped, src, static_cast<size_t>(size));
}

void
probe_destroy_buffer(ProbeBuffer *b)
{
    if (b->mapped && b->memory != VK_NULL_HANDLE)
        vkUnmapMemory(g_dev.device, b->memory);
    if (b->buffer != VK_NULL_HANDLE)
        vkDestroyBuffer(g_dev.device, b->buffer, nullptr);
    if (b->memory != VK_NULL_HANDLE) {
        vkFreeMemory(g_dev.device, b->memory, nullptr);
        g_allocated_bytes -= b->allocated_bytes;
    }
    std::memset(b, 0, sizeof(*b));
}

void
probe_destroy_buffer_traced(ProbeBuffer *b, const char *label)
{
    note("destroy %s: unmap", label);
    if (b->mapped && b->memory != VK_NULL_HANDLE)
        vkUnmapMemory(g_dev.device, b->memory);
    note("destroy %s: buffer", label);
    if (b->buffer != VK_NULL_HANDLE)
        vkDestroyBuffer(g_dev.device, b->buffer, nullptr);
    note("destroy %s: memory", label);
    if (b->memory != VK_NULL_HANDLE) {
        vkFreeMemory(g_dev.device, b->memory, nullptr);
        g_allocated_bytes -= b->allocated_bytes;
    }
    note("destroy %s: done", label);
    std::memset(b, 0, sizeof(*b));
}

namespace {
struct ImageUpload {
    VkImage image;
    VkBuffer staging;
    uint32_t width;
    uint32_t height;
    VkDeviceSize bytes;
};

void
record_upload(VkCommandBuffer cmd, void *user)
{
    ImageUpload *u = static_cast<ImageUpload *>(user);

    /* Order the host writes to the staging buffer before the transfer. */
    VkMemoryBarrier host = {};
    host.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    host.srcAccessMask = VK_ACCESS_HOST_WRITE_BIT;
    host.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_HOST_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &host, 0,
                         nullptr, 0, nullptr);

    VkImageMemoryBarrier to_dst = {};
    to_dst.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    to_dst.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    to_dst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    to_dst.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_dst.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_dst.image = u->image;
    to_dst.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    to_dst.subresourceRange.levelCount = 1;
    to_dst.subresourceRange.layerCount = 1;
    to_dst.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0,
                         nullptr, 1, &to_dst);

    VkBufferImageCopy region = {};
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent.width = u->width;
    region.imageExtent.height = u->height;
    region.imageExtent.depth = 1;
    vkCmdCopyBufferToImage(cmd, u->staging, u->image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

    VkImageMemoryBarrier to_read = {};
    to_read.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    to_read.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    to_read.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    to_read.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_read.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_read.image = u->image;
    to_read.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    to_read.subresourceRange.levelCount = 1;
    to_read.subresourceRange.layerCount = 1;
    to_read.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    to_read.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT |
                             VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &to_read);
}
} // namespace

static bool
probe_create_image_impl(VkImageType image_type, VkImageViewType view_type,
                        uint32_t width, uint32_t height, VkFormat format,
                        VkImageUsageFlags usage, const void *initial,
                        ProbeImage *out)
{
    std::memset(out, 0, sizeof(*out));
    out->format = format;
    out->width = width;
    out->height = height;
    out->layers = 1;

    const bool wants_upload = (initial != nullptr);
    VkImageUsageFlags effective = usage;
    if (wants_upload)
        effective |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    effective |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT; /* readback + copies */

    VkImageCreateInfo ici = {};
    ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ici.imageType = image_type;
    ici.format = format;
    ici.extent.width = width;
    ici.extent.height = height;
    ici.extent.depth = 1;
    ici.mipLevels = 1;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = effective;
    ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VkResult r = vkCreateImage(g_dev.device, &ici, nullptr, &out->image);
    if (r != VK_SUCCESS) {
        note("vkCreateImage(%ux%u fmt=%d) -> %s", width, height, (int)format,
             vk_result_str(r));
        return false;
    }

    VkMemoryRequirements req = {};
    vkGetImageMemoryRequirements(g_dev.device, out->image, &req);
    /* This driver exposes one host-visible, host-coherent, non-DEVICE_LOCAL
     * type for everything. Prefer device-local when it exists, then fall back
     * to any host-visible coherent type, then to any allowed type. */
    uint32_t type = probe_memory_type(
        req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT |
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (type == UINT32_MAX) {
        type = probe_memory_type(req.memoryTypeBits,
                                 VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                     VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    }
    if (type == UINT32_MAX)
        type = probe_memory_type(req.memoryTypeBits, 0);
    if (type == UINT32_MAX) {
        for (uint32_t i = 0; i < g_dev.mem.memoryTypeCount; i++) {
            if (req.memoryTypeBits & (1u << i)) {
                type = i;
                break;
            }
        }
    }
    if (type == UINT32_MAX) {
        note("no allowed memory type for image");
        return false;
    }

    VkMemoryAllocateInfo ai = {};
    ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = type;
    r = vkAllocateMemory(g_dev.device, &ai, nullptr, &out->memory);
    if (r != VK_SUCCESS) {
        note("vkAllocateMemory(image %llu bytes) -> %s",
             (unsigned long long)req.size, vk_result_str(r));
        return false;
    }
    g_allocated_bytes += req.size;
    out->allocated_bytes = req.size;

    r = vkBindImageMemory(g_dev.device, out->image, out->memory, 0);
    if (r != VK_SUCCESS) {
        note("vkBindImageMemory -> %s", vk_result_str(r));
        return false;
    }

    VkImageViewCreateInfo vci = {};
    vci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    vci.image = out->image;
    vci.viewType = view_type;
    vci.format = format;
    const bool depth_format = (format == VK_FORMAT_D32_SFLOAT) ||
                              (format == VK_FORMAT_D16_UNORM) ||
                              (format == VK_FORMAT_D24_UNORM_S8_UINT) ||
                              (format == VK_FORMAT_D32_SFLOAT_S8_UINT);
    vci.subresourceRange.aspectMask =
        depth_format ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    vci.subresourceRange.levelCount = 1;
    vci.subresourceRange.layerCount = 1;
    r = vkCreateImageView(g_dev.device, &vci, nullptr, &out->view);
    if (r != VK_SUCCESS) {
        note("vkCreateImageView -> %s", vk_result_str(r));
        return false;
    }

    if (!wants_upload)
        return true;

    VkDeviceSize texel_bytes = 4;
    switch (format) {
    case VK_FORMAT_R8_UINT:
    case VK_FORMAT_R8_UNORM: texel_bytes = 1; break;
    case VK_FORMAT_R16_UINT:
    case VK_FORMAT_R16_UNORM: texel_bytes = 2; break;
    case VK_FORMAT_R32G32B32A32_SFLOAT: texel_bytes = 16; break;
    default: texel_bytes = 4; break;
    }
    const VkDeviceSize bytes =
        static_cast<VkDeviceSize>(width) * height * texel_bytes;
    ProbeBuffer staging = {};
    if (!probe_create_buffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &staging))
        return false;
    probe_upload(&staging, initial, bytes);

    ImageUpload up = {};
    up.image = out->image;
    up.staging = staging.buffer;
    up.width = width;
    up.height = height;
    up.bytes = bytes;

    const bool ok = probe_submit("image upload", record_upload, &up);
    probe_destroy_buffer(&staging);
    return ok;
}

bool
probe_create_image(uint32_t width, uint32_t height, VkFormat format,
                   VkImageUsageFlags usage, const void *initial,
                   ProbeImage *out)
{
    return probe_create_image_impl(VK_IMAGE_TYPE_2D, VK_IMAGE_VIEW_TYPE_2D,
                                   width, height, format, usage, initial, out);
}

bool
probe_create_image_1d(uint32_t width, VkFormat format, VkImageUsageFlags usage,
                      const void *initial, ProbeImage *out)
{
    return probe_create_image_impl(VK_IMAGE_TYPE_1D, VK_IMAGE_VIEW_TYPE_1D,
                                   width, 1, format, usage, initial, out);
}

namespace {
struct ImageTransition {
    VkImage image;
    VkImageLayout from;
    VkImageLayout to;
};

void
record_transition(VkCommandBuffer cmd, void *user)
{
    ImageTransition *t = static_cast<ImageTransition *>(user);
    VkImageMemoryBarrier b = {};
    b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    b.oldLayout = t->from;
    b.newLayout = t->to;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = t->image;
    b.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    b.subresourceRange.levelCount = 1;
    b.subresourceRange.layerCount = 1;
    b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr,
                         0, nullptr, 1, &b);
}
} // namespace

bool
probe_transition_image(ProbeImage *img, VkImageLayout from, VkImageLayout to)
{
    if (img == nullptr || img->image == VK_NULL_HANDLE)
        return false;
    ImageTransition t = {img->image, from, to};
    return probe_submit("image transition", record_transition, &t);
}

void
probe_destroy_image(ProbeImage *img)
{
    if (img->view != VK_NULL_HANDLE)
        vkDestroyImageView(g_dev.device, img->view, nullptr);
    if (img->image != VK_NULL_HANDLE)
        vkDestroyImage(g_dev.device, img->image, nullptr);
    if (img->memory != VK_NULL_HANDLE) {
        vkFreeMemory(g_dev.device, img->memory, nullptr);
        g_allocated_bytes -= img->allocated_bytes;
    }
    std::memset(img, 0, sizeof(*img));
}

void
probe_destroy_image_traced(ProbeImage *img, const char *label)
{
    note("destroy %s: view", label);
    if (img->view != VK_NULL_HANDLE)
        vkDestroyImageView(g_dev.device, img->view, nullptr);
    note("destroy %s: image", label);
    if (img->image != VK_NULL_HANDLE)
        vkDestroyImage(g_dev.device, img->image, nullptr);
    note("destroy %s: memory", label);
    if (img->memory != VK_NULL_HANDLE) {
        vkFreeMemory(g_dev.device, img->memory, nullptr);
        g_allocated_bytes -= img->allocated_bytes;
    }
    note("destroy %s: done", label);
    std::memset(img, 0, sizeof(*img));
}

namespace {
struct ImageRead {
    VkImage image;
    VkBuffer buffer;
    uint32_t width;
    uint32_t height;
};

void
record_read(VkCommandBuffer cmd, void *user)
{
    ImageRead *rd = static_cast<ImageRead *>(user);

    VkImageMemoryBarrier to_src = {};
    to_src.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    to_src.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
    to_src.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    to_src.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_src.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_src.image = rd->image;
    to_src.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    to_src.subresourceRange.levelCount = 1;
    to_src.subresourceRange.layerCount = 1;
    to_src.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    to_src.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cmd,
                         VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT |
                             VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0,
                         nullptr, 1, &to_src);

    VkBufferImageCopy region = {};
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent.width = rd->width;
    region.imageExtent.height = rd->height;
    region.imageExtent.depth = 1;
    vkCmdCopyImageToBuffer(cmd, rd->image,
                           VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rd->buffer, 1,
                           &region);
}
} // namespace

bool
probe_read_image(ProbeImage *img, void *dst, VkDeviceSize bytes)
{
    ProbeBuffer staging = {};
    if (!probe_create_buffer(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, &staging))
        return false;

    ImageRead rd = {};
    rd.image = img->image;
    rd.buffer = staging.buffer;
    rd.width = img->width;
    rd.height = img->height;

    const bool ok = probe_submit("image readback", record_read, &rd);
    if (ok)
        std::memcpy(dst, staging.mapped, static_cast<size_t>(bytes));
    probe_destroy_buffer(&staging);
    return ok;
}

VkBufferView
probe_buffer_view(VkBuffer buffer, VkFormat format, VkDeviceSize offset,
                  VkDeviceSize range)
{
    VkBufferViewCreateInfo vci = {};
    vci.sType = VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO;
    vci.buffer = buffer;
    vci.format = format;
    vci.offset = offset;
    vci.range = range;

    VkBufferView view = VK_NULL_HANDLE;
    const VkResult r = vkCreateBufferView(g_dev.device, &vci, nullptr, &view);
    if (r != VK_SUCCESS) {
        note("vkCreateBufferView(fmt=%d) -> %s", (int)format,
             vk_result_str(r));
        return VK_NULL_HANDLE;
    }
    return view;
}

void
probe_destroy_buffer_view(VkBufferView view)
{
    if (view != VK_NULL_HANDLE)
        vkDestroyBufferView(g_dev.device, view, nullptr);
}

bool
probe_create_sampler(bool linear, VkSampler *out)
{
    VkSamplerCreateInfo sci = {};
    sci.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sci.magFilter = linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    sci.minFilter = linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.maxLod = 0.0f;
    const VkResult r = vkCreateSampler(g_dev.device, &sci, nullptr, out);
    if (r != VK_SUCCESS) {
        note("vkCreateSampler -> %s", vk_result_str(r));
        return false;
    }
    return true;
}

bool
probe_format_supports(VkFormat format, VkFormatFeatureFlags needed)
{
    VkFormatProperties props = {};
    vkGetPhysicalDeviceFormatProperties(g_dev.physical, format, &props);
    const VkFormatFeatureFlags all = props.optimalTilingFeatures |
                                     props.linearTilingFeatures |
                                     props.bufferFeatures;
    return (all & needed) == needed;
}

/* ------------------------------------------------------------------------- */
/* Shader modules and compute pipelines                                      */
/* ------------------------------------------------------------------------- */

VkShaderModule
probe_shader_module(const char *blob, size_t size, const char *label)
{
    VkShaderModuleCreateInfo sci = {};
    sci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    sci.codeSize = size;
    sci.pCode = reinterpret_cast<const uint32_t *>(blob);

    VkShaderModule module = VK_NULL_HANDLE;
    const VkResult r = vkCreateShaderModule(g_dev.device, &sci, nullptr,
                                            &module);
    if (r != VK_SUCCESS)
        note("%s: vkCreateShaderModule -> %s", label, vk_result_str(r));
    return module;
}

VkPipeline
probe_compute_pipeline(VkShaderModule module, VkPipelineLayout layout,
                       const VkSpecializationInfo *spec, const char *label)
{
    VkComputePipelineCreateInfo ci = {};
    ci.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    ci.stage.module = module;
    ci.stage.pName = "CSMain";
    ci.stage.pSpecializationInfo = spec;
    ci.layout = layout;

    VkPipeline pipeline = VK_NULL_HANDLE;
    const VkResult r = vkCreateComputePipelines(g_dev.device, VK_NULL_HANDLE, 1,
                                                &ci, nullptr, &pipeline);
    if (r != VK_SUCCESS)
        note("%s: vkCreateComputePipelines -> %s", label, vk_result_str(r));
    return pipeline;
}

/* ------------------------------------------------------------------------- */
/* Memory observations                                                       */
/* ------------------------------------------------------------------------- */

VkDeviceSize
probe_allocated_bytes()
{
    return g_allocated_bytes;
}

bool
probe_memory_budget(uint64_t *usage, uint64_t *budget, uint32_t max_heaps,
                    uint32_t *heap_count)
{
    if (!g_dev.memory_budget || usage == nullptr || budget == nullptr ||
        heap_count == nullptr)
        return false;

    VkPhysicalDeviceMemoryBudgetPropertiesEXT mb = {};
    mb.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT;
    VkPhysicalDeviceMemoryProperties2 p2 = {};
    p2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2;
    p2.pNext = &mb;
    vkGetPhysicalDeviceMemoryProperties2(g_dev.physical, &p2);

    const uint32_t n = p2.memoryProperties.memoryHeapCount < max_heaps
                           ? p2.memoryProperties.memoryHeapCount
                           : max_heaps;
    for (uint32_t i = 0; i < n; i++) {
        usage[i] = mb.heapUsage[i];
        budget[i] = mb.heapBudget[i];
    }
    *heap_count = n;
    return true;
}