/**
 * @file vk_loader.cpp
 * @brief Loaderless entry-point resolution for the prebuilt NVK ICD archive.
 *
 * See vk_loader.h. The packaged `vkGetInstanceProcAddr` is a loaderless shim:
 * a NULL-instance lookup for `vkGetDeviceProcAddr` returns Mesa's common
 * implementation, which is what device commands are resolved through.
 *
 * Derived from `switch/experiments/nvk-smoke/vk_dispatch.cpp` (SSSVRecomp-NX,
 * 2026-12-11) with a wider entry-point table. The frozen probe stays unchanged.
 */

#include "vk_loader.h"

#include <cstdio>

extern "C" PFN_vkVoidFunction vkGetInstanceProcAddr(VkInstance instance,
                                                    const char *pName);

namespace {
PFN_vkGetDeviceProcAddr g_get_device_proc_addr = nullptr;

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

#define SSSV_VK_DEF(fn) PFN_##fn ssvv_##fn = nullptr;
SSSV_VK_GLOBAL_FUNCS(SSSV_VK_DEF)
SSSV_VK_INSTANCE_FUNCS(SSSV_VK_DEF)
SSSV_VK_DEVICE_FUNCS(SSSV_VK_DEF)
#undef SSSV_VK_DEF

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
    return ok;
}

bool
sssv_load_device(VkDevice device)
{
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
    return ok;
}
