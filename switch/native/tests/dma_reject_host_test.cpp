/*
 * Deterministic host regression for the PI-DMA rejection path.
 *
 * A rejected transfer must post exactly one failure completion and account the
 * failure, but must not write `bytes` of zeros into a destination whose
 * capacity is unknown to the DMA contract. The canary variant uses a guarded
 * backing store large enough to absorb the old memset so the baseline failure
 * is observable without corrupting the host; the ASan variant uses the real
 * 16-byte destination so the old path is reported as an out-of-bounds write.
 */

#include "../src/dma_contract.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {
int g_checks = 0;
int g_failures = 0;

void Check(bool condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}

struct PostState {
    int calls;
    int last_status;
};

void Post(void* context, int status) {
    auto* state = static_cast<PostState*>(context);
    ++state->calls;
    state->last_status = status;
}

#ifdef DMA_REJECT_ASAN
std::uint8_t g_asan_destination[16];
#else
/* 16 valid destination bytes followed by a large canary region. The old
   rejection path zeroed `bytes` (4096) starting at the destination, so the
   canary detects the write without any host memory corruption. */
constexpr std::size_t kBackingBytes = 8192;
std::uint8_t g_backing[kBackingBytes];
#endif
}  // namespace

int main() {
    const std::uint8_t rom[32] = {0, 1, 2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15,
                                 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31};
    PostState post = {0, 99};
    std::uint32_t failures = 0;

#ifdef DMA_REJECT_ASAN
    std::memset(g_asan_destination, 0x5A, sizeof(g_asan_destination));
    const int rc = sssv_dma_transfer(24, g_asan_destination, 4096, rom, sizeof(rom),
                                     Post, &post, &failures);
    Check(rc == -1, "out-of-range read is rejected");
    Check(post.calls == 1 && post.last_status == -1,
          "rejected read posts exactly one failure completion");
    Check(failures == 1, "rejected read increments the observable failure counter");
    for (std::size_t i = 0; i < sizeof(g_asan_destination); ++i) {
        Check(g_asan_destination[i] == 0x5A, "rejected read leaves destination untouched");
        if (g_asan_destination[i] != 0x5A) {
            break;
        }
    }
    std::printf("RESULT: %s mode=asan checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
#else
    std::memset(g_backing, 0x5A, sizeof(g_backing));
    const int rc = sssv_dma_transfer(24, g_backing, 4096, rom, sizeof(rom),
                                     Post, &post, &failures);
    Check(rc == -1, "out-of-range read is rejected");
    Check(post.calls == 1 && post.last_status == -1,
          "rejected read posts exactly one failure completion");
    Check(failures == 1, "rejected read increments the observable failure counter");
    bool intact = true;
    std::size_t bad_index = 0;
    for (std::size_t i = 0; i < sizeof(g_backing); ++i) {
        if (g_backing[i] != 0x5A) {
            intact = false;
            bad_index = i;
            break;
        }
    }
    Check(intact, "rejected read performs no destination write");
    if (!intact) {
        std::printf("OBSERVED destination write at byte %zu (bytes=4096 destination=16)\n",
                    bad_index);
    }
    std::printf("RESULT: %s mode=canary checks=%d failures=%d destination_bytes=16 "
                "rejected_bytes=4096 first_write=%zu\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures,
                intact ? static_cast<std::size_t>(0) : bad_index);
#endif
    return g_failures == 0 ? 0 : 1;
}
