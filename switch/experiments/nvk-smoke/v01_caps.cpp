/*
 * SSSVRecomp-NX 2026-12-10 — V01 device capability report.
 *
 * This file is original project code. It is called from SmokeTest.cpp, which
 * is derived from danfromtico/vulkan-smoke-test-switch @ a4c8de2 (MIT,
 * Copyright (c) 2026 dantiicu). The reference is used only as the V01/V02
 * bring-up harness; see README.md and THIRD_PARTY_NOTICES.md.
 *
 * The report is deliberately publication-safe: device name, API version,
 * limits, feature booleans, heap sizes and extension names only. It contains
 * no ROM data, game assets or user paths.
 */

#include <cinttypes>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#define VK_USE_PLATFORM_VI_NN 1
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_vi.h>

#include "vk_dispatch.h"

namespace {

bool has_extension(VkPhysicalDevice pd, const char *name) {
    uint32_t count = 0;
    if (vkEnumerateDeviceExtensionProperties(pd, nullptr, &count, nullptr) != VK_SUCCESS)
        return false;
    VkExtensionProperties *props = new VkExtensionProperties[count];
    VkResult r = vkEnumerateDeviceExtensionProperties(pd, nullptr, &count, props);
    bool found = false;
    if (r == VK_SUCCESS) {
        for (uint32_t i = 0; i < count; ++i) {
            if (std::strcmp(props[i].extensionName, name) == 0) {
                found = true;
                break;
            }
        }
    }
    delete[] props;
    return found;
}

const char *yes_no(bool value) {
    return value ? "yes" : "no";
}

std::FILE *g_caps_log = nullptr;

/** Print to the console and, when open, to sdmc:/nvk-v01-caps.log. */
void caps_printf(const char *format, ...) {
    va_list args;
    va_start(args, format);
    std::vprintf(format, args);
    va_end(args);
    if (g_caps_log != nullptr) {
        va_start(args, format);
        std::vfprintf(g_caps_log, format, args);
        va_end(args);
    }
}

} // namespace

void sssv_dump_caps(VkPhysicalDevice pd) {
    g_caps_log = std::fopen("sdmc:/nvk-v01-caps.log", "w");
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(pd, &props);

    caps_printf("        --- SSSV V01 capability report ---\n");
    caps_printf("        api=%u.%u.%u driver=0x%08x vendor=0x%04x device=0x%04x type=%d\n",
                VK_API_VERSION_MAJOR(props.apiVersion),
                VK_API_VERSION_MINOR(props.apiVersion),
                VK_API_VERSION_PATCH(props.apiVersion),
                props.driverVersion, props.vendorID, props.deviceID,
                int(props.deviceType));

    const VkPhysicalDeviceLimits &l = props.limits;
    caps_printf("        limits: maxBoundDescriptorSets=%u maxPerStageStorageBuffers=%u\n",
                l.maxBoundDescriptorSets, l.maxPerStageDescriptorStorageBuffers);
    caps_printf("        limits: maxDescriptorSetStorageBuffers=%u maxPerStageSampledImages=%u\n",
                l.maxDescriptorSetStorageBuffers, l.maxPerStageDescriptorSampledImages);
    caps_printf("        limits: maxDescriptorSetSampledImages=%u maxPerStageStorageImages=%u\n",
                l.maxDescriptorSetSampledImages, l.maxPerStageDescriptorStorageImages);
    caps_printf("        limits: maxDescriptorSetStorageImages=%u maxPushConstantsSize=%u\n",
                l.maxDescriptorSetStorageImages, l.maxPushConstantsSize);
    caps_printf("        limits: maxPerStageSamplers=%u maxDescriptorSetSamplers=%u\n",
                l.maxPerStageDescriptorSamplers, l.maxDescriptorSetSamplers);
    caps_printf("        limits: maxPerStageUniformBuffers=%u maxDescriptorSetUniformBuffers=%u\n",
                l.maxPerStageDescriptorUniformBuffers, l.maxDescriptorSetUniformBuffers);
    caps_printf("        limits: maxStorageBufferRange=%" PRIu32 " maxImageDimension2D=%u\n",
                l.maxStorageBufferRange, l.maxImageDimension2D);
    caps_printf("        limits: maxVertexInputAttributes=%u maxColorAttachments=%u\n",
                l.maxVertexInputAttributes, l.maxColorAttachments);
    caps_printf("        limits: maxComputeWorkGroupInvocations=%u maxComputeWorkGroupSize=%u,%u,%u\n",
                l.maxComputeWorkGroupInvocations,
                l.maxComputeWorkGroupSize[0], l.maxComputeWorkGroupSize[1],
                l.maxComputeWorkGroupSize[2]);

    VkPhysicalDeviceDescriptorIndexingFeatures indexing{};
    indexing.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES;
    VkPhysicalDeviceFeatures2 features2{};
    features2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    features2.pNext = &indexing;
    vkGetPhysicalDeviceFeatures2(pd, &features2);
    const VkPhysicalDeviceFeatures &f = features2.features;

    caps_printf("        features: geometryShader=%s fragmentStoresAndAtomics=%s\n",
                yes_no(f.geometryShader), yes_no(f.fragmentStoresAndAtomics));
    caps_printf("        features: storageImageWriteWithoutFormat=%s storageImageReadWithoutFormat=%s\n",
                yes_no(f.shaderStorageImageWriteWithoutFormat),
                yes_no(f.shaderStorageImageReadWithoutFormat));
    caps_printf("        features: shaderInt64=%s shaderInt16=%s independentBlend=%s dualSrcBlend=%s\n",
                yes_no(f.shaderInt64), yes_no(f.shaderInt16),
                yes_no(f.independentBlend), yes_no(f.dualSrcBlend));
    caps_printf("        indexing: runtimeDescriptorArray=%s partiallyBound=%s variableDescriptorCount=%s\n",
                yes_no(indexing.runtimeDescriptorArray != VK_FALSE),
                yes_no(indexing.descriptorBindingPartiallyBound != VK_FALSE),
                yes_no(indexing.descriptorBindingVariableDescriptorCount != VK_FALSE));
    caps_printf("        indexing: sampledImageArrayNonUniform=%s storageBufferArrayNonUniform=%s\n",
                yes_no(indexing.shaderSampledImageArrayNonUniformIndexing != VK_FALSE),
                yes_no(indexing.shaderStorageBufferArrayNonUniformIndexing != VK_FALSE));

    VkPhysicalDeviceMemoryProperties mem{};
    vkGetPhysicalDeviceMemoryProperties(pd, &mem);
    caps_printf("        memory: %u heaps, %u types\n", mem.memoryHeapCount, mem.memoryTypeCount);
    for (uint32_t i = 0; i < mem.memoryHeapCount; ++i) {
        caps_printf("        heap[%u]: %" PRIu64 " MiB flags=0x%08x\n", i,
                    uint64_t(mem.memoryHeaps[i].size / (1024ull * 1024ull)),
                    uint32_t(mem.memoryHeaps[i].flags));
    }
    for (uint32_t i = 0; i < mem.memoryTypeCount; ++i) {
        caps_printf("        type[%u]: heap=%u flags=0x%08x\n", i,
                    mem.memoryTypes[i].heapIndex,
                    uint32_t(mem.memoryTypes[i].propertyFlags));
    }

    uint32_t qf_count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(pd, &qf_count, nullptr);
    caps_printf("        queues: %u family/families\n", qf_count);
    VkQueueFamilyProperties *qfs = new VkQueueFamilyProperties[qf_count];
    vkGetPhysicalDeviceQueueFamilyProperties(pd, &qf_count, qfs);
    for (uint32_t i = 0; i < qf_count; ++i) {
        caps_printf("        queue[%u]: count=%u flags=0x%08x timestampBits=%u\n", i,
                    qfs[i].queueCount, uint32_t(qfs[i].queueFlags),
                    qfs[i].timestampValidBits);
    }
    delete[] qfs;

    struct { const char *name; bool present; } exts[] = {
        {VK_KHR_SWAPCHAIN_EXTENSION_NAME, has_extension(pd, VK_KHR_SWAPCHAIN_EXTENSION_NAME)},
        {VK_EXT_DESCRIPTOR_INDEXING_EXTENSION_NAME, has_extension(pd, VK_EXT_DESCRIPTOR_INDEXING_EXTENSION_NAME)},
        {VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME, has_extension(pd, VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME)},
        {VK_KHR_PRESENT_ID_EXTENSION_NAME, has_extension(pd, VK_KHR_PRESENT_ID_EXTENSION_NAME)},
        {VK_KHR_PRESENT_WAIT_EXTENSION_NAME, has_extension(pd, VK_KHR_PRESENT_WAIT_EXTENSION_NAME)},
        {VK_EXT_ROBUSTNESS_2_EXTENSION_NAME, has_extension(pd, VK_EXT_ROBUSTNESS_2_EXTENSION_NAME)},
        {VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME, has_extension(pd, VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME)},
        {VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME, has_extension(pd, VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME)},
        {VK_EXT_SAMPLE_LOCATIONS_EXTENSION_NAME, has_extension(pd, VK_EXT_SAMPLE_LOCATIONS_EXTENSION_NAME)},
    };
    for (const auto &e : exts)
        caps_printf("        ext: %s=%s\n", e.name, yes_no(e.present));

    caps_printf("        --- end V01 report ---\n");

    if (g_caps_log != nullptr) {
        std::fclose(g_caps_log);
        g_caps_log = nullptr;
    }
}
