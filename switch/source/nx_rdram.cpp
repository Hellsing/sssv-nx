// SSSVRecomp-NX 2026-12-11 (T06a) - Horizon RDRAM backing store.
//
// The pinned N64ModernRuntime reserves 4 GiB of address space on Windows/POSIX
// and commits `recomp::mem_size` bytes. Horizon has no mmap and cannot reserve
// a 4 GiB guard range, so `recomp::start` takes its `__SWITCH__` branch and
// calls this allocator instead.
//
// Contract:
//   - one allocation only (the Runtime allocates RDRAM once per process);
//   - exactly `recomp::mem_size` bytes (64 MiB on this build), so a stale
//     runtime patch cannot silently request a different size;
//   - 4096-byte aligned, matching the hardware-validated memory probe;
//   - zero-initialised, matching MAP_ANON / VirtualAlloc(MEM_COMMIT) semantics
//     that the desktop path relies on;
//   - `release` only accepts the pointer this file handed out.
//
// The desktop path additionally leaves everything above `mem_size` protected.
// That guard cannot be reproduced without a 4 GiB reservation, so out-of-range
// guest addresses are diagnosed at the integration boundaries instead of
// faulting. See docs/m03/t06/rdram-allocation.md.

#include <switch.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
constexpr size_t kRdramSize = 64ULL * 1024ULL * 1024ULL;
constexpr size_t kRdramAlignment = 4096;

uint8_t *g_rdram = nullptr;
}

extern "C" uint8_t *sssvnx_rdram_allocate(size_t size) {
    if (g_rdram != nullptr) {
        std::fprintf(stderr, "[rdram] allocation rejected: already allocated\n");
        return nullptr;
    }
    if (size != kRdramSize) {
        std::fprintf(stderr,
            "[rdram] allocation rejected: requested 0x%llX, build expects 0x%llX\n",
            static_cast<unsigned long long>(size),
            static_cast<unsigned long long>(kRdramSize));
        return nullptr;
    }

    void *memory = std::aligned_alloc(kRdramAlignment, kRdramSize);
    if (memory == nullptr) {
        std::fprintf(stderr, "[rdram] aligned_alloc(4096, 0x%llX) failed\n",
            static_cast<unsigned long long>(kRdramSize));
        return nullptr;
    }

    std::memset(memory, 0, kRdramSize);
    g_rdram = static_cast<uint8_t *>(memory);

    u64 total = 0;
    u64 used = 0;
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    std::fprintf(stderr,
        "[rdram] allocated base=%p size=0x%llX align=%llu zeroed=1 total_mem=%llu used_mem=%llu\n",
        static_cast<void *>(g_rdram),
        static_cast<unsigned long long>(kRdramSize),
        static_cast<unsigned long long>(kRdramAlignment),
        static_cast<unsigned long long>(total),
        static_cast<unsigned long long>(used));
    return g_rdram;
}

extern "C" int sssvnx_rdram_release(uint8_t *ptr) {
    if ((ptr == nullptr) || (ptr != g_rdram)) {
        std::fprintf(stderr, "[rdram] release rejected: ptr=%p owner=%p\n",
            static_cast<void *>(ptr), static_cast<void *>(g_rdram));
        return -1;
    }

    std::free(g_rdram);
    g_rdram = nullptr;
    std::fprintf(stderr, "[rdram] released\n");
    return 0;
}
