/**
 * @file v05.cpp
 * @brief V05: bounded performance and memory measurements on the same device.
 *
 * These are measurements, not acceptance gates. Every number names its method
 * so the report can distinguish driver-advertised memory, application-visible
 * memory, measured allocation and observed consumption. Clocks are not changed;
 * results are configuration-specific unless the console reports stock clocks,
 * which this probe cannot establish.
 */

#include "probe.h"
#include "v03.h"

#include <cstring>

extern "C" {
extern const char HistogramClearCSBlobSPIRV[];
extern const size_t HistogramClearCSBlobSPIRV_size;
}

namespace {

/**
 * Vulkan timestamps advance by `VkPhysicalDeviceLimits::timestampPeriod`
 * nanoseconds per tick, which is not the CPU system-tick rate.
 */
double
timestamp_ticks_to_ms(uint64_t ticks)
{
    return static_cast<double>(ticks) *
           static_cast<double>(g_dev.props.limits.timestampPeriod) / 1000000.0;
}

/**
 * Submit an empty command buffer N times and wait for the queue each time.
 * Measures the CPU submit + driver round-trip, not GPU work.
 */
double
measure_submit_roundtrip(uint32_t iterations)
{
    const double t0 = probe_ms();
    for (uint32_t i = 0; i < iterations; i++) {
        if (!probe_submit("v05 empty", [](VkCommandBuffer, void *) {}, nullptr))
            return -1.0;
    }
    return (probe_ms() - t0) / static_cast<double>(iterations);
}

/** Host-visible allocation + mapping + write bandwidth. */
bool
measure_allocation_and_write(VkDeviceSize bytes, double *alloc_ms,
                             double *write_ms, double *mb_per_s)
{
    const double t0 = probe_ms();
    ProbeBuffer b = {};
    if (!probe_create_buffer(bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &b))
        return false;
    *alloc_ms = probe_ms() - t0;

    const double t1 = probe_ms();
    std::memset(b.mapped, 0xA5, static_cast<size_t>(bytes));
    *write_ms = probe_ms() - t1;
    *mb_per_s = (static_cast<double>(bytes) / (1024.0 * 1024.0)) /
                (*write_ms / 1000.0);

    probe_destroy_buffer(&b);
    return true;
}

} // namespace

void
v05_run()
{
    probe_log("--- V05 performance and memory ---");

    const VkPhysicalDeviceLimits &l = g_dev.props.limits;
    note("V05 clocks: timestampPeriod=%.3f ns, timestampComputeAndGraphics=%s, "
         "timestampBits=64 per queue family report",
         l.timestampPeriod, l.timestampComputeAndGraphics ? "yes" : "no");
    note("V05 memory: %u heap(s), %u type(s), heap0=%llu MiB",
         g_dev.mem.memoryHeapCount, g_dev.mem.memoryTypeCount,
         (unsigned long long)(g_dev.mem.memoryHeaps[0].size / (1024ull * 1024ull)));
    for (uint32_t i = 0; i < g_dev.mem.memoryTypeCount && i < 8; i++) {
        note("V05 type[%u]: flags=0x%08x heap=%u", i,
             g_dev.mem.memoryTypes[i].propertyFlags,
             g_dev.mem.memoryTypes[i].heapIndex);
    }

    /* 1. Submit + fence round-trip. */
    {
        const double per = measure_submit_roundtrip(32);
        check("V05-01", per >= 0.0,
              "empty submit+fence round-trip %.3f ms/op over 32 ops", per);
    }

    /* 2. Allocation and host write bandwidth at 64 MiB and 4 MiB. */
    {
        double a = 0, w = 0, bw = 0;
        if (measure_allocation_and_write(64ull * 1024 * 1024, &a, &w, &bw)) {
            note("V05 filewrite-equivalent: 64 MiB alloc %.2f ms, host write "
                 "%.2f ms, %.1f MiB/s (mapped, coherent)", a, w, bw);
        }
        if (measure_allocation_and_write(4ull * 1024 * 1024, &a, &w, &bw)) {
            note("V05: 4 MiB alloc %.2f ms, host write %.2f ms, %.1f MiB/s", a,
                 w, bw);
        }
    }

    /* 3. Buffer copy throughput, device-side. */
    {
        const VkDeviceSize bytes = 16ull * 1024 * 1024;
        ProbeBuffer src = {};
        ProbeBuffer dst = {};
        if (probe_create_buffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &src) &&
            probe_create_buffer(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, &dst)) {
            struct Copy {
                VkBuffer src;
                VkBuffer dst;
                VkDeviceSize bytes;
            } copy = {src.buffer, dst.buffer, bytes};

            const double t0 = probe_ms();
            const bool ok = probe_submit(
                "v05 copy", [](VkCommandBuffer cmd, void *user) {
                    Copy *c = static_cast<Copy *>(user);
                    VkBufferCopy region = {};
                    region.size = c->bytes;
                    vkCmdCopyBuffer(cmd, c->src, c->dst, 1, &region);
                },
                &copy);
            const double ms = probe_ms() - t0;
            const double bw = (static_cast<double>(bytes) / (1024.0 * 1024.0)) /
                              (ms / 1000.0);
            check("V05-02", ok, "16 MiB device copy %.2f ms (%.1f MiB/s)", ms, bw);
        }
        probe_destroy_buffer(&dst);
        probe_destroy_buffer(&src);
    }

    /* 4. Descriptor update overhead: 8,192 individual writes vs one bulk write
     * is measured in V03-C for the bulk case; here the per-element cost. */
    {
        VkDescriptorPoolSize ps = {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 8192};
        VkDescriptorPoolCreateInfo pci = {};
        pci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        pci.maxSets = 2;
        pci.poolSizeCount = 1;
        pci.pPoolSizes = &ps;
        VkDescriptorPool pool = VK_NULL_HANDLE;
        if (vkCreateDescriptorPool(g_dev.device, &pci, nullptr, &pool) ==
            VK_SUCCESS) {
            uint32_t count = 1024;
            VkDescriptorSetVariableDescriptorCountAllocateInfo vc = {};
            vc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO;
            vc.descriptorSetCount = 1;
            vc.pDescriptorCounts = &count;
            VkDescriptorSet set = VK_NULL_HANDLE;
            VkDescriptorSetAllocateInfo ai = {};
            ai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
            ai.pNext = &vc;
            ai.descriptorPool = pool;
            ai.descriptorSetCount = 1;
            ai.pSetLayouts = &v03_layouts()->texture;

            if (vkAllocateDescriptorSets(g_dev.device, &ai, &set) == VK_SUCCESS) {
                VkDescriptorImageInfo info = {};
                info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                VkWriteDescriptorSet w = {};
                w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                w.dstSet = set;
                w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
                w.descriptorCount = 1;
                w.pImageInfo = &info;

                const double t0 = probe_ms();
                for (uint32_t i = 0; i < count; i++) {
                    w.dstArrayElement = i;
                    vkUpdateDescriptorSets(g_dev.device, 1, &w, 0, nullptr);
                }
                const double ms = probe_ms() - t0;
                check("V05-03", ms >= 0.0,
                      "1024 single-descriptor updates %.2f ms (%.1f us each)", ms,
                      ms * 1000.0 / count);
            }
            vkDestroyDescriptorPool(g_dev.device, pool, nullptr);
        }
    }

    /* 5. GPU execution time for a repeated genuine compute shader, using
     * timestamps when the queue supports them. */
    {
        const bool timestamps = (g_dev.props.limits.timestampComputeAndGraphics == VK_TRUE) ||
                                (g_dev.props.limits.timestampPeriod > 0.0f);
        probe_log("[i] V05 timestamp support: %s",
                  timestamps ? "yes" : "unavailable");

        VkQueryPool qpool = VK_NULL_HANDLE;
        VkQueryPoolCreateInfo qci = {};
        qci.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        qci.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qci.queryCount = 2;
        const VkResult qr = vkCreateQueryPool(g_dev.device, &qci, nullptr, &qpool);
        if (qr == VK_SUCCESS && timestamps) {
            /* A trivial but genuine dispatch repeated 64 times: one command
             * buffer, one submit, timestamps around the batch. */
            ProbeBuffer buf = {};
            if (probe_create_buffer(4096, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &buf)) {
                const V03Layouts *L = v03_layouts();
                /* Reuse the histogram pipeline layout and a matching set. */
                VkDescriptorPoolSize ps = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1};
                VkDescriptorPoolCreateInfo pci = {};
                pci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
                pci.maxSets = 1;
                pci.poolSizeCount = 1;
                pci.pPoolSizes = &ps;
                VkDescriptorPool pool = VK_NULL_HANDLE;
                if (vkCreateDescriptorPool(g_dev.device, &pci, nullptr, &pool) ==
                    VK_SUCCESS) {
                    VkDescriptorSet set = VK_NULL_HANDLE;
                    VkDescriptorSetAllocateInfo ai = {};
                    ai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
                    ai.descriptorPool = pool;
                    ai.descriptorSetCount = 1;
                    ai.pSetLayouts = &L->histogram;
                    if (vkAllocateDescriptorSets(g_dev.device, &ai, &set) ==
                        VK_SUCCESS) {
                        VkDescriptorBufferInfo bi = {};
                        bi.buffer = buf.buffer;
                        bi.range = VK_WHOLE_SIZE;
                        VkWriteDescriptorSet w = {};
                        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                        w.dstSet = set;
                        w.dstBinding = 0;
                        w.descriptorCount = 1;
                        w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                        w.pBufferInfo = &bi;
                        vkUpdateDescriptorSets(g_dev.device, 1, &w, 0, nullptr);

                        /* The module is created here from the pinned blob. */
                        extern const char HistogramClearCSBlobSPIRV[];
                        extern const size_t HistogramClearCSBlobSPIRV_size;
                        VkShaderModule module = probe_shader_module(
                            HistogramClearCSBlobSPIRV,
                            HistogramClearCSBlobSPIRV_size, "V05 histogram");
                        struct Batch {
                            VkPipeline pipeline;
                            VkPipelineLayout layout;
                            VkDescriptorSet set;
                            VkQueryPool qpool;
                            uint32_t count;
                        } batch = {VK_NULL_HANDLE, L->histogram_pipeline, set,
                                   qpool, 64};

                        if (module != VK_NULL_HANDLE) {
                            batch.pipeline = probe_compute_pipeline(
                                module, L->histogram_pipeline, nullptr,
                                "V05 histogram");
                        }
                        if (batch.pipeline != VK_NULL_HANDLE) {
                            const bool ok = probe_submit(
                                "v05 timestamped batch",
                                [](VkCommandBuffer cmd, void *user) {
                                    Batch *b = static_cast<Batch *>(user);
                                    vkCmdResetQueryPool(cmd, b->qpool, 0, 2);
                                    vkCmdWriteTimestamp(
                                        cmd,
                                        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                        b->qpool, 0);
                                    vkCmdBindPipeline(
                                        cmd, VK_PIPELINE_BIND_POINT_COMPUTE,
                                        b->pipeline);
                                    vkCmdBindDescriptorSets(
                                        cmd, VK_PIPELINE_BIND_POINT_COMPUTE,
                                        b->layout, 0, 1, &b->set, 0, nullptr);
                                    for (uint32_t i = 0; i < b->count; i++)
                                        vkCmdDispatch(cmd, 1, 1, 1);
                                    vkCmdWriteTimestamp(
                                        cmd,
                                        VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                                        b->qpool, 1);
                                },
                                &batch);

                            uint64_t stamps[2] = {};
                            const VkResult gr = vkGetQueryPoolResults(
                                g_dev.device, qpool, 0, 2, sizeof(stamps), stamps,
                                sizeof(uint64_t),
                                VK_QUERY_RESULT_64_BIT |
                                    VK_QUERY_RESULT_WAIT_BIT);
                            const double gpu_ms =
                                timestamp_ticks_to_ms(stamps[1] - stamps[0]);
                            check("V05-04",
                                  ok && gr == VK_SUCCESS && gpu_ms > 0.0,
                                  "64 dispatches GPU %.3f ms total, %.4f ms each "
                                  "(query %s)",
                                  gpu_ms, gpu_ms / 64.0, vk_result_str(gr));
                        }
                        if (batch.pipeline != VK_NULL_HANDLE)
                            vkDestroyPipeline(g_dev.device, batch.pipeline,
                                              nullptr);
                        if (module != VK_NULL_HANDLE)
                            vkDestroyShaderModule(g_dev.device, module, nullptr);
                    }
                    vkDestroyDescriptorPool(g_dev.device, pool, nullptr);
                }
                probe_destroy_buffer(&buf);
            }
            vkDestroyQueryPool(g_dev.device, qpool, nullptr);
        } else {
            note("V05: timestamp query pool unavailable (%s); no GPU timing",
                 vk_result_str(qr));
        }
    }

    /* 6. Queue idle after a submitted empty batch = synchronization cost. */
    {
        const double t0 = probe_ms();
        for (int i = 0; i < 16; i++)
            vkQueueWaitIdle(g_dev.queue);
        const double ms = (probe_ms() - t0) / 16.0;
        note("V05: vkQueueWaitIdle on an idle queue %.4f ms/call", ms);
    }
}
