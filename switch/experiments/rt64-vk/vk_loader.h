/**
 * @file vk_loader.h
 * @brief Loaderless dispatch for the prebuilt NVK ICD archive.
 *
 * The jhuz0 `nvk-switch` archive is a Vulkan ICD, not a Vulkan loader: it
 * exports `vkGetInstanceProcAddr` and `vk_common_GetDeviceProcAddr` but no
 * direct entry points. This header declares one function pointer per entry
 * point the V03/V04 probe calls and macro-aliases the standard Vulkan names,
 * exactly as the frozen V01/V02 probe does (`switch/experiments/nvk-smoke/`).
 *
 * The frozen probe is intentionally not modified or extended; this is a
 * separate, wider table for the feasibility probe. Probe-only glue, never for
 * production code.
 */

#pragma once

#include <vulkan/vulkan.h>

/* clang-format off */

/** Entry points resolvable with a NULL instance. */
#define SSSV_VK_GLOBAL_FUNCS(X)                    \
    X(vkCreateInstance)                            \
    X(vkEnumerateInstanceExtensionProperties)

/** Instance-level entry points. */
#define SSSV_VK_INSTANCE_FUNCS(X)                  \
    X(vkEnumeratePhysicalDevices)                  \
    X(vkEnumerateDeviceExtensionProperties)        \
    X(vkGetPhysicalDeviceProperties)               \
    X(vkGetPhysicalDeviceProperties2)              \
    X(vkGetPhysicalDeviceFeatures2)                \
    X(vkGetPhysicalDeviceMemoryProperties)         \
    X(vkGetPhysicalDeviceMemoryProperties2)        \
    X(vkGetPhysicalDeviceQueueFamilyProperties)    \
    X(vkGetPhysicalDeviceFormatProperties)         \
    X(vkCreateDevice)                              \
    X(vkDestroyDevice)                             \
    X(vkDestroyInstance)

/** Device-level entry points. */
#define SSSV_VK_DEVICE_FUNCS(X)                        \
    X(vkGetDeviceQueue)                                \
    X(vkCreateCommandPool)                             \
    X(vkDestroyCommandPool)                            \
    X(vkAllocateCommandBuffers)                        \
    X(vkFreeCommandBuffers)                            \
    X(vkBeginCommandBuffer)                            \
    X(vkEndCommandBuffer)                              \
    X(vkResetCommandBuffer)                            \
    X(vkQueueSubmit)                                   \
    X(vkQueueWaitIdle)                                 \
    X(vkDeviceWaitIdle)                                \
    X(vkCreateFence)                                   \
    X(vkDestroyFence)                                  \
    X(vkWaitForFences)                                 \
    X(vkResetFences)                                   \
    X(vkCreateBuffer)                                  \
    X(vkDestroyBuffer)                                 \
    X(vkGetBufferMemoryRequirements)                   \
    X(vkAllocateMemory)                                \
    X(vkFreeMemory)                                    \
    X(vkBindBufferMemory)                              \
    X(vkMapMemory)                                     \
    X(vkUnmapMemory)                                   \
    X(vkFlushMappedMemoryRanges)                       \
    X(vkInvalidateMappedMemoryRanges)                  \
    X(vkCreateBufferView)                              \
    X(vkDestroyBufferView)                             \
    X(vkCreateImage)                                   \
    X(vkDestroyImage)                                  \
    X(vkGetImageMemoryRequirements)                    \
    X(vkBindImageMemory)                               \
    X(vkCreateImageView)                               \
    X(vkDestroyImageView)                              \
    X(vkCreateSampler)                                 \
    X(vkDestroySampler)                                \
    X(vkCreateDescriptorSetLayout)                     \
    X(vkDestroyDescriptorSetLayout)                    \
    X(vkCreatePipelineLayout)                          \
    X(vkDestroyPipelineLayout)                         \
    X(vkCreateDescriptorPool)                          \
    X(vkDestroyDescriptorPool)                         \
    X(vkAllocateDescriptorSets)                        \
    X(vkFreeDescriptorSets)                            \
    X(vkUpdateDescriptorSets)                          \
    X(vkCreateShaderModule)                            \
    X(vkDestroyShaderModule)                           \
    X(vkCreateComputePipelines)                        \
    X(vkCreateGraphicsPipelines)                       \
    X(vkDestroyPipeline)                               \
    X(vkCmdBindPipeline)                               \
    X(vkCmdBindDescriptorSets)                         \
    X(vkCmdDispatch)                                   \
    X(vkCmdPushConstants)                              \
    X(vkCmdPipelineBarrier)                            \
    X(vkCmdCopyBuffer)                                 \
    X(vkCmdCopyBufferToImage)                          \
    X(vkCmdCopyImageToBuffer)                          \
    X(vkCmdBeginRenderPass)                            \
    X(vkCmdEndRenderPass)                              \
    X(vkCreateRenderPass)                              \
    X(vkDestroyRenderPass)                             \
    X(vkCreateFramebuffer)                             \
    X(vkDestroyFramebuffer)                            \
    X(vkCmdBindVertexBuffers)                          \
    X(vkCmdDraw)                                       \
    X(vkCmdSetViewport)                                \
    X(vkCmdSetScissor)                                 \
    X(vkCreateQueryPool)                               \
    X(vkDestroyQueryPool)                              \
    X(vkCmdResetQueryPool)                             \
    X(vkCmdWriteTimestamp)                             \
    X(vkGetQueryPoolResults)                           \
    X(vkCreatePipelineCache)                           \
    X(vkGetPipelineCacheData)                          \
    X(vkDestroyPipelineCache)

/* clang-format on */

#define SSSV_VK_DECL(fn) extern PFN_##fn ssvv_##fn;
SSSV_VK_GLOBAL_FUNCS(SSSV_VK_DECL)
SSSV_VK_INSTANCE_FUNCS(SSSV_VK_DECL)
SSSV_VK_DEVICE_FUNCS(SSSV_VK_DECL)
#undef SSSV_VK_DECL

/* Object-like aliases; PFN_ type names are distinct tokens and unaffected. */

#define vkCreateInstance ssvv_vkCreateInstance
#define vkEnumerateInstanceExtensionProperties ssvv_vkEnumerateInstanceExtensionProperties

#define vkEnumeratePhysicalDevices ssvv_vkEnumeratePhysicalDevices
#define vkEnumerateDeviceExtensionProperties ssvv_vkEnumerateDeviceExtensionProperties
#define vkGetPhysicalDeviceProperties ssvv_vkGetPhysicalDeviceProperties
#define vkGetPhysicalDeviceProperties2 ssvv_vkGetPhysicalDeviceProperties2
#define vkGetPhysicalDeviceFeatures2 ssvv_vkGetPhysicalDeviceFeatures2
#define vkGetPhysicalDeviceMemoryProperties ssvv_vkGetPhysicalDeviceMemoryProperties
#define vkGetPhysicalDeviceMemoryProperties2 ssvv_vkGetPhysicalDeviceMemoryProperties2
#define vkGetPhysicalDeviceQueueFamilyProperties ssvv_vkGetPhysicalDeviceQueueFamilyProperties
#define vkGetPhysicalDeviceFormatProperties ssvv_vkGetPhysicalDeviceFormatProperties
#define vkCreateDevice ssvv_vkCreateDevice
#define vkDestroyDevice ssvv_vkDestroyDevice
#define vkDestroyInstance ssvv_vkDestroyInstance

#define vkGetDeviceQueue ssvv_vkGetDeviceQueue
#define vkCreateCommandPool ssvv_vkCreateCommandPool
#define vkDestroyCommandPool ssvv_vkDestroyCommandPool
#define vkAllocateCommandBuffers ssvv_vkAllocateCommandBuffers
#define vkFreeCommandBuffers ssvv_vkFreeCommandBuffers
#define vkBeginCommandBuffer ssvv_vkBeginCommandBuffer
#define vkEndCommandBuffer ssvv_vkEndCommandBuffer
#define vkResetCommandBuffer ssvv_vkResetCommandBuffer
#define vkQueueSubmit ssvv_vkQueueSubmit
#define vkQueueWaitIdle ssvv_vkQueueWaitIdle
#define vkDeviceWaitIdle ssvv_vkDeviceWaitIdle
#define vkCreateFence ssvv_vkCreateFence
#define vkDestroyFence ssvv_vkDestroyFence
#define vkWaitForFences ssvv_vkWaitForFences
#define vkResetFences ssvv_vkResetFences
#define vkCreateBuffer ssvv_vkCreateBuffer
#define vkDestroyBuffer ssvv_vkDestroyBuffer
#define vkGetBufferMemoryRequirements ssvv_vkGetBufferMemoryRequirements
#define vkAllocateMemory ssvv_vkAllocateMemory
#define vkFreeMemory ssvv_vkFreeMemory
#define vkBindBufferMemory ssvv_vkBindBufferMemory
#define vkMapMemory ssvv_vkMapMemory
#define vkUnmapMemory ssvv_vkUnmapMemory
#define vkFlushMappedMemoryRanges ssvv_vkFlushMappedMemoryRanges
#define vkInvalidateMappedMemoryRanges ssvv_vkInvalidateMappedMemoryRanges
#define vkCreateBufferView ssvv_vkCreateBufferView
#define vkDestroyBufferView ssvv_vkDestroyBufferView
#define vkCreateImage ssvv_vkCreateImage
#define vkDestroyImage ssvv_vkDestroyImage
#define vkGetImageMemoryRequirements ssvv_vkGetImageMemoryRequirements
#define vkBindImageMemory ssvv_vkBindImageMemory
#define vkCreateImageView ssvv_vkCreateImageView
#define vkDestroyImageView ssvv_vkDestroyImageView
#define vkCreateSampler ssvv_vkCreateSampler
#define vkDestroySampler ssvv_vkDestroySampler
#define vkCreateDescriptorSetLayout ssvv_vkCreateDescriptorSetLayout
#define vkDestroyDescriptorSetLayout ssvv_vkDestroyDescriptorSetLayout
#define vkCreatePipelineLayout ssvv_vkCreatePipelineLayout
#define vkDestroyPipelineLayout ssvv_vkDestroyPipelineLayout
#define vkCreateDescriptorPool ssvv_vkCreateDescriptorPool
#define vkDestroyDescriptorPool ssvv_vkDestroyDescriptorPool
#define vkAllocateDescriptorSets ssvv_vkAllocateDescriptorSets
#define vkFreeDescriptorSets ssvv_vkFreeDescriptorSets
#define vkUpdateDescriptorSets ssvv_vkUpdateDescriptorSets
#define vkCreateShaderModule ssvv_vkCreateShaderModule
#define vkDestroyShaderModule ssvv_vkDestroyShaderModule
#define vkCreateComputePipelines ssvv_vkCreateComputePipelines
#define vkCreateGraphicsPipelines ssvv_vkCreateGraphicsPipelines
#define vkDestroyPipeline ssvv_vkDestroyPipeline
#define vkCmdBindPipeline ssvv_vkCmdBindPipeline
#define vkCmdBindDescriptorSets ssvv_vkCmdBindDescriptorSets
#define vkCmdDispatch ssvv_vkCmdDispatch
#define vkCmdPushConstants ssvv_vkCmdPushConstants
#define vkCmdPipelineBarrier ssvv_vkCmdPipelineBarrier
#define vkCmdCopyBuffer ssvv_vkCmdCopyBuffer
#define vkCmdCopyBufferToImage ssvv_vkCmdCopyBufferToImage
#define vkCmdCopyImageToBuffer ssvv_vkCmdCopyImageToBuffer
#define vkCmdBeginRenderPass ssvv_vkCmdBeginRenderPass
#define vkCmdEndRenderPass ssvv_vkCmdEndRenderPass
#define vkCreateRenderPass ssvv_vkCreateRenderPass
#define vkDestroyRenderPass ssvv_vkDestroyRenderPass
#define vkCreateFramebuffer ssvv_vkCreateFramebuffer
#define vkDestroyFramebuffer ssvv_vkDestroyFramebuffer
#define vkCmdBindVertexBuffers ssvv_vkCmdBindVertexBuffers
#define vkCmdDraw ssvv_vkCmdDraw
#define vkCmdSetViewport ssvv_vkCmdSetViewport
#define vkCmdSetScissor ssvv_vkCmdSetScissor
#define vkCreateQueryPool ssvv_vkCreateQueryPool
#define vkDestroyQueryPool ssvv_vkDestroyQueryPool
#define vkCmdResetQueryPool ssvv_vkCmdResetQueryPool
#define vkCmdWriteTimestamp ssvv_vkCmdWriteTimestamp
#define vkGetQueryPoolResults ssvv_vkGetQueryPoolResults
#define vkCreatePipelineCache ssvv_vkCreatePipelineCache
#define vkGetPipelineCacheData ssvv_vkGetPipelineCacheData
#define vkDestroyPipelineCache ssvv_vkDestroyPipelineCache

/**
 * Resolve the NULL-instance entry points. Call once before the first Vulkan
 * call. Returns false and names the first missing entry point.
 */
bool sssv_load_global();

/** Resolve instance-level entry points after a successful vkCreateInstance. */
bool sssv_load_instance(VkInstance instance);

/** Resolve device-level entry points after a successful vkCreateDevice. */
bool sssv_load_device(VkDevice device);
