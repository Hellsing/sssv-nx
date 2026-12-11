/**
 * @file probe.h
 * @brief Shared declarations for the V03/V04 RT64-on-NVK feasibility probe.
 *
 * The probe is an isolated experiment. It does not link the game, RT64 or
 * N64ModernRuntime, and it writes only `sdmc:/rt64-vk.log`.
 */

#pragma once

#include <switch.h>
#include <vulkan/vulkan.h>

#include <cstdint>

#include "vk_loader.h"

/* ------------------------------------------------------------------------- */
/* Logging and result accounting                                             */
/* ------------------------------------------------------------------------- */

/** One line to the console and `sdmc:/rt64-vk.log`. */
void probe_log(const char *fmt, ...);

/** Descriptive line; never counts as a check. */
void note(const char *fmt, ...);

/**
 * Record one acceptance check. `detail` is a printf format describing the
 * observed value; the caller passes the same numbers it asserted on.
 */
void check(const char *id, bool ok, const char *fmt, ...);

int probe_checks();
int probe_failures();

/** Monotonic milliseconds since boot (19.2 MHz system tick). */
double probe_ms();

/** Stable short VkResult name for the values the probe can produce. */
const char *vk_result_str(VkResult r);

/* ------------------------------------------------------------------------- */
/* Device state                                                              */
/* ------------------------------------------------------------------------- */

struct ProbeDevice {
    VkInstance instance;
    VkPhysicalDevice physical;
    VkDevice device;
    VkQueue queue;
    uint32_t queue_family;
    VkPhysicalDeviceProperties props;
    VkPhysicalDeviceMemoryProperties mem;
    VkPhysicalDeviceFeatures features;
    VkPhysicalDeviceDescriptorIndexingFeatures indexing;
    VkPhysicalDeviceScalarBlockLayoutFeatures scalar;
    VkPhysicalDeviceDescriptorIndexingProperties indexing_props;

    /* Optional device extensions the performance fixtures use when the driver
     * advertises them. Enabling an unsupported extension fails vkCreateDevice,
     * so every flag is gated on enumeration. */
    bool depth_clip_enable;         /* VK_EXT_depth_clip_enable */
    bool pipeline_creation_feedback; /* VK_EXT_pipeline_creation_feedback */
    bool memory_budget;             /* VK_EXT_memory_budget */
};

extern ProbeDevice g_dev;

/**
 * Create the instance and device, enable the descriptor-indexing features the
 * RT64 layouts need, and report the limits. No surface and no swapchain: every
 * V03/V04 fixture renders or dispatches offscreen.
 */
bool probe_init_vulkan();

void probe_shutdown_vulkan();

/** Index of a memory type matching `bits`/`required`, or UINT32_MAX. */
uint32_t probe_memory_type(uint32_t bits, VkMemoryPropertyFlags required);

/** Bytes currently allocated through the probe's buffer/image helpers. */
VkDeviceSize probe_allocated_bytes();

/**
 * Driver heap usage/budget when VK_EXT_memory_budget is active. Returns false
 * when the extension is unavailable; the caller must not claim driver-level
 * leak freedom in that case.
 */
bool probe_memory_budget(uint64_t *usage, uint64_t *budget, uint32_t max_heaps,
                         uint32_t *heap_count);

/* ------------------------------------------------------------------------- */
/* Resources                                                                 */
/* ------------------------------------------------------------------------- */

struct ProbeBuffer {
    VkBuffer buffer;
    VkDeviceMemory memory;
    VkDeviceSize size;
    void *mapped;
    VkDeviceSize allocated_bytes;
};

/** Host-visible coherent buffer, permanently mapped. Zero-filled. */
bool probe_create_buffer(VkDeviceSize size, VkBufferUsageFlags usage,
                         ProbeBuffer *out);
void probe_destroy_buffer(ProbeBuffer *b);

/** Same as probe_destroy_buffer with one log line per step. */
void probe_destroy_buffer_traced(ProbeBuffer *b, const char *label);

struct ProbeImage {
    VkImage image;
    VkDeviceMemory memory;
    VkImageView view;
    VkFormat format;
    uint32_t width;
    uint32_t height;
    uint32_t layers;
    VkDeviceSize allocated_bytes;
};

/**
 * 2D image with an explicit format and usage. `initial` is a CPU pointer to
 * tightly packed rows (width*height*bpp) or null to leave it undefined.
 * Upload uses a staging buffer and a one-shot command buffer.
 */
bool probe_create_image(uint32_t width, uint32_t height, VkFormat format,
                        VkImageUsageFlags usage, const void *initial,
                        ProbeImage *out);
bool probe_create_image_1d(uint32_t width, VkFormat format,
                           VkImageUsageFlags usage, const void *initial,
                           ProbeImage *out);
bool probe_transition_image(ProbeImage *img, VkImageLayout from,
                            VkImageLayout to);
void probe_destroy_image(ProbeImage *img);

/** Same as probe_destroy_image with one log line per step. */
void probe_destroy_image_traced(ProbeImage *img, const char *label);

/** Read a 2D image back into `dst` (tightly packed, rowPitch = w*bpp). */
bool probe_read_image(ProbeImage *img, void *dst, VkDeviceSize bytes);

/** VkBufferView for a texel buffer (format must match the buffer contents). */
VkBufferView probe_buffer_view(VkBuffer buffer, VkFormat format,
                               VkDeviceSize offset, VkDeviceSize range);
void probe_destroy_buffer_view(VkBufferView view);

/** Nearest/linear sampler with clamp-to-edge and no mipmaps. */
bool probe_create_sampler(bool linear, VkSampler *out);

/**
 * Run `record` on a one-shot command buffer, submit it, and wait on a fence.
 * `label` names the failing step in the log.
 */
bool probe_submit(const char *label,
                  void (*record)(VkCommandBuffer cmd, void *user), void *user);

/** Fill `size` bytes from `src` through the mapped pointer (already coherent). */
void probe_upload(ProbeBuffer *b, const void *src, VkDeviceSize size);

/* ------------------------------------------------------------------------- */
/* Pipeline helpers                                                          */
/* ------------------------------------------------------------------------- */

VkShaderModule probe_shader_module(const char *blob, size_t size,
                                   const char *label);

/**
 * Compute pipeline with an empty "default" pipeline layout unless `layout` is
 * non-null. Reports the VkResult itself; the caller only asserts.
 */
VkPipeline probe_compute_pipeline(VkShaderModule module,
                                  VkPipelineLayout layout,
                                  const VkSpecializationInfo *spec,
                                  const char *label);

/** Helpers shared by the fixtures. */
bool probe_format_supports(VkFormat format, VkFormatFeatureFlags needed);

const char *probe_vendor_name(uint32_t vendor_id);
