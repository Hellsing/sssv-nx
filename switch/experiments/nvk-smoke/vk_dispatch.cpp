/**
 * @file vk_dispatch.cpp
 * @brief Loaderless entry-point resolution for the prebuilt NVK ICD archive.
 *
 * See vk_dispatch.h. The archive exports:
 *   vkGetInstanceProcAddr
 *   vk_icdGetInstanceProcAddr
 *   vk_icdGetPhysicalDeviceProcAddr
 *   vk_icdNegotiateLoaderICDInterfaceVersion
 *   vk_common_GetDeviceProcAddr
 *
 * `vkGetInstanceProcAddr` is the packaged loaderless shim: it forwards to the
 * ICD entry point and supplies `vkGetDeviceProcAddr` (mapped to
 * vk_common_GetDeviceProcAddr) on a NULL-instance lookup. Device commands are
 * resolved through `vk_common_GetDeviceProcAddr`, which is what the shim
 * returns for `vkGetDeviceProcAddr`.
 */

#include "vk_dispatch.h"

#include <cstdio>

extern "C" PFN_vkVoidFunction vkGetInstanceProcAddr(VkInstance instance,
                                                    const char *pName);

namespace {
PFN_vkGetDeviceProcAddr g_get_device_proc_addr = nullptr;
}

#define SSSV_VK_DEF(fn) PFN_##fn ssvv_##fn = nullptr;
SSSV_VK_GLOBAL_FUNCS(SSSV_VK_DEF)
SSSV_VK_INSTANCE_FUNCS(SSSV_VK_DEF)
SSSV_VK_INSTANCE_OPTIONAL_FUNCS(SSSV_VK_DEF)
SSSV_VK_DEVICE_FUNCS(SSSV_VK_DEF)
SSSV_VK_DEVICE_SWAPCHAIN_FUNCS(SSSV_VK_DEF)
#undef SSSV_VK_DEF

namespace {

template <typename Fn>
bool
load_one(Fn *slot, PFN_vkVoidFunction resolved, const char *name)
{
    *slot = reinterpret_cast<Fn>(resolved);
    if (*slot == nullptr) {
        std::printf("[!] missing Vulkan entry point: %s\n", name);
        return false;
    }
    return true;
}

} // namespace

bool
sssv_load_global()
{
    bool ok = true;
#define SSSV_VK_LOAD_GLOBAL(fn)                                            \
    ok &= load_one(&ssvv_##fn, vkGetInstanceProcAddr(nullptr, #fn), #fn);
    SSSV_VK_GLOBAL_FUNCS(SSSV_VK_LOAD_GLOBAL)
#undef SSSV_VK_LOAD_GLOBAL
    return ok;
}

bool
sssv_load_instance(VkInstance instance)
{
    bool ok = true;
#define SSSV_VK_LOAD_INSTANCE(fn)                                          \
    ok &= load_one(&ssvv_##fn, vkGetInstanceProcAddr(instance, #fn), #fn);
    SSSV_VK_INSTANCE_FUNCS(SSSV_VK_LOAD_INSTANCE)
#undef SSSV_VK_LOAD_INSTANCE
    // Optional extensions are loaded, but their absence is not fatal.
#define SSSV_VK_LOAD_INSTANCE_OPTIONAL(fn)                                 \
    ssvv_##fn = reinterpret_cast<PFN_##fn>(                                \
        vkGetInstanceProcAddr(instance, #fn));
    SSSV_VK_INSTANCE_OPTIONAL_FUNCS(SSSV_VK_LOAD_INSTANCE_OPTIONAL)
#undef SSSV_VK_LOAD_INSTANCE_OPTIONAL
    return ok;
}

bool
sssv_load_device(VkDevice device)
{
    /* The packaged shim maps a NULL-instance vkGetDeviceProcAddr lookup to
     * Mesa's common implementation. Use that mapping instead of referencing a
     * Mesa-internal symbol directly. */
    g_get_device_proc_addr = reinterpret_cast<PFN_vkGetDeviceProcAddr>(
        vkGetInstanceProcAddr(nullptr, "vkGetDeviceProcAddr"));
    if (g_get_device_proc_addr == nullptr) {
        std::printf("[!] missing Vulkan entry point: vkGetDeviceProcAddr\n");
        return false;
    }

    bool ok = true;
#define SSSV_VK_LOAD_DEVICE(fn)                                            \
    ok &= load_one(&ssvv_##fn, g_get_device_proc_addr(device, #fn), #fn);
    SSSV_VK_DEVICE_FUNCS(SSSV_VK_LOAD_DEVICE)
#undef SSSV_VK_LOAD_DEVICE
    // VK_KHR_swapchain entry points are absent when the extension is not
    // enabled; the probe only calls them after checking the extension.
#define SSSV_VK_LOAD_SWAPCHAIN(fn)                                         \
    ssvv_##fn = reinterpret_cast<PFN_##fn>(                                \
        g_get_device_proc_addr(device, #fn));
    SSSV_VK_DEVICE_SWAPCHAIN_FUNCS(SSSV_VK_LOAD_SWAPCHAIN)
#undef SSSV_VK_LOAD_SWAPCHAIN
    return ok;
}
