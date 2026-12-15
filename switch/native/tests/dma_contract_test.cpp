/*
 * Host regression for the PI-DMA contract. Rejected requests post exactly one
 * failure completion, increment the observable failure counter and perform no
 * destination write (the request length is not a trusted destination
 * capacity).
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
}  // namespace

int main() {
    const uint8_t rom[32] = {0, 1, 2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15,
                             16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31};
    uint8_t destination[64];
    uint32_t failures = 0;
    PostState post = {0, 99};

    std::memset(destination, 0xAA, sizeof(destination));
    Check(sssv_dma_transfer(0, destination, 16, rom, sizeof(rom), Post, &post,
                            &failures) == 0,
          "valid read succeeds");
    Check(post.calls == 1 && post.last_status == 0, "valid read posts one success completion");
    Check(failures == 0, "valid read does not increment failures");
    Check(destination[0] == 0 && destination[15] == 15, "valid read copies the ROM bytes");

    post.calls = 0;
    std::memset(destination, 0xAA, sizeof(destination));
    Check(sssv_dma_transfer(24, destination, 16, rom, sizeof(rom), Post, &post,
                            &failures) == -1,
          "out-of-range read is rejected");
    Check(post.calls == 1 && post.last_status == -1,
          "rejected read posts exactly one failure completion");
    Check(failures == 1, "rejected read increments the observable failure counter");
    for (size_t i = 0; i < 16; ++i) {
        Check(destination[i] == 0xAA, "rejected read leaves destination untouched");
        if (destination[i] != 0xAA) {
            break;
        }
    }

    post.calls = 0;
    Check(sssv_dma_transfer(0xFFFFFFF0u, destination, 0x20, rom, sizeof(rom), Post, &post,
                            &failures) == -1,
          "offset+length overflow is rejected");
    Check(post.calls == 1, "overflow still posts one completion");

    post.calls = 0;
    Check(sssv_dma_transfer(0, nullptr, 4, rom, sizeof(rom), Post, &post, &failures) == -1,
          "null destination is rejected");
    Check(post.calls == 1, "null destination still posts one completion");

    post.calls = 0;
    Check(sssv_dma_transfer(0, nullptr, 0, rom, sizeof(rom), Post, &post, &failures) == 0,
          "zero-byte read with null destination succeeds");
    Check(post.calls == 1, "zero-byte read posts one completion");

    post.calls = 0;
    Check(sssv_dma_transfer(0, destination, 4, nullptr, 0, Post, &post, &failures) == -1,
          "missing ROM is rejected");
    Check(post.calls == 1, "missing ROM still posts one completion");
    Check(failures == 4, "every rejection is counted");

    std::printf("RESULT: %s checks=%d failures=%d\n", g_failures == 0 ? "PASS" : "FAIL",
                g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
