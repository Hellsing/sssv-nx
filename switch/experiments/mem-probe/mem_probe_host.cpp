/**
 * @file mem_probe_host.cpp
 * @brief Host reference run of the M03 runtime-memory probe.
 *
 * Runs the same portable core as the Switch NRO against a 64 MiB,
 * 4096-byte-aligned allocation. Its printed report is the comparison baseline
 * for the hardware run.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "mem_probe_core.h"
#include "mem_semantics.h"

#ifdef _MSC_VER
#include <malloc.h>
#endif

namespace {

void write_stdout(const char *line, void *) { std::puts(line); }

} // namespace

int main() {
    std::printf("=== SSSVRecomp-NX M03 runtime-memory probe — HOST REFERENCE ===\n");
    std::printf("requested backing=%u MiB alignment=4096\n", sssv::memprobe::kRdramMib);

#ifdef _MSC_VER
    auto *rdram = static_cast<uint8_t *>(_aligned_malloc(sssv::memprobe::kRdramSize, 4096));
#else
    auto *rdram = static_cast<uint8_t *>(aligned_alloc(4096, sssv::memprobe::kRdramSize));
#endif
    if (rdram == nullptr) {
        std::printf("[X] 64 MiB allocation failed\n");
        return 2;
    }

    std::memset(rdram, 0, sssv::memprobe::kRdramSize);
    const int failures = sssv::memprobe::run_mem_probe(
        rdram, sssv::memprobe::kRdramSize, write_stdout, nullptr);

#ifdef _MSC_VER
    _aligned_free(rdram);
#else
    std::free(rdram);
#endif

    std::printf("\n[mem-probe] exit failures=%d\n", failures);
    return failures == 0 ? 0 : 1;
}
