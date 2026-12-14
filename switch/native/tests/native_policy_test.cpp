#include "../src/native_policy.h"
#include "../src/sssvnx_rom.h"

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
}  // namespace

int main() {
    /* Shared ROM path configuration. */
    Check(std::strcmp(SSSVNX_ROM_DEFAULT_PATH,
                      "sdmc:/switch/sssvnx-game/rom.z64") == 0,
          "default ROM path is the established upload destination");
    Check(std::strlen(SSSVNX_ROM_DEFAULT_PATH) < SSSVNX_ROM_PATH_MAX,
          "default ROM path fits the shared buffer bound");

    /* Bounded path copy: reject invalid input without modifying dst. */
    char dst[16];
    std::memset(dst, 'Z', sizeof(dst));
    Check(sssv_copy_bounded_path(NULL, sizeof(dst), "x") == -1,
          "null destination rejected");
    Check(sssv_copy_bounded_path(dst, 0, "x") == -1,
          "zero capacity rejected");
    Check(sssv_copy_bounded_path(dst, sizeof(dst), NULL) == -1,
          "null source rejected");
    Check(sssv_copy_bounded_path(dst, sizeof(dst), "") == -1,
          "empty path rejected");
    Check(dst[0] == 'Z', "rejected copy leaves destination unchanged");

    std::memset(dst, 'Z', sizeof(dst));
    Check(sssv_copy_bounded_path(dst, sizeof(dst), "sdmc:/x") == 0,
          "valid path accepted");
    Check(std::strcmp(dst, "sdmc:/x") == 0, "valid path copied exactly");

    /* Exact capacity: 15 characters + NUL fits a 16-byte buffer. */
    const char* exact = "123456789012345";
    Check(std::strlen(exact) == sizeof(dst) - 1, "fixture is exact capacity");
    Check(sssv_copy_bounded_path(dst, sizeof(dst), exact) == 0,
          "exact-capacity path accepted");
    Check(std::strcmp(dst, exact) == 0, "exact-capacity path copied");

    /* One byte over capacity must be rejected, never silently truncated. */
    std::memset(dst, 'Z', sizeof(dst));
    const char* overlong = "1234567890123456";
    Check(std::strlen(overlong) >= sizeof(dst), "fixture exceeds capacity");
    Check(sssv_copy_bounded_path(dst, sizeof(dst), overlong) == -1,
          "overlong path rejected");
    Check(dst[0] == 'Z' && dst[1] == 'Z',
          "overlong rejection leaves destination unchanged");

    char rom_path[SSSVNX_ROM_PATH_MAX];
    Check(sssv_copy_bounded_path(rom_path, sizeof(rom_path),
                                 SSSVNX_ROM_DEFAULT_PATH) == 0,
          "default ROM path fits the shared copy helper");
    Check(std::strcmp(rom_path, SSSVNX_ROM_DEFAULT_PATH) == 0,
          "default ROM path copies intact");

    /* Horizon priority mapping: nx-hbloader permits 0x1C..0x3B. */
    for (int p = 0; p <= 255; ++p) {
        const int mapped = sssv_map_n64_priority(p);
        if (mapped < SSSVNX_HORIZON_PRIORITY_MIN ||
            mapped > SSSVNX_HORIZON_PRIORITY_MAX) {
            ++g_failures;
            std::printf("FAIL: N64 priority %d mapped outside allowed mask: 0x%x\n",
                        p, mapped);
            break;
        }
        ++g_checks;
    }
    for (int p = 0; p < 255; ++p) {
        if (sssv_map_n64_priority(p + 1) > sssv_map_n64_priority(p)) {
            ++g_failures;
            std::printf("FAIL: priority order inverted at %d\n", p);
            break;
        }
        ++g_checks;
    }
    Check(sssv_map_n64_priority(0) == SSSVNX_HORIZON_PRIORITY_MAX,
          "N64 idle maps to lowest scheduling priority 0x3B");
    Check(sssv_map_n64_priority(255) == SSSVNX_HORIZON_PRIORITY_MIN,
          "N64 highest maps to highest permitted scheduling priority 0x1C");
    Check(sssv_map_n64_priority(-1) == sssv_map_n64_priority(0),
          "negative priority clamps to idle");
    Check(sssv_map_n64_priority(256) == sssv_map_n64_priority(255),
          "priority above 255 clamps to maximum");
    Check(sssv_map_n64_priority(20) < sssv_map_n64_priority(10),
          "scheduler priority 20 outranks thread priority 10");
    Check(sssv_map_n64_priority(10) < sssv_map_n64_priority(8),
          "thread priority 10 outranks thread priority 8");
    Check(sssv_map_n64_priority(8) < sssv_map_n64_priority(0),
          "thread priority 8 outranks idle priority 0");
    Check(sssv_map_n64_priority(10) != 0x3E,
          "game thread priority no longer maps to rejected 0x3E");
    Check(sssv_map_n64_priority(8) >= 0x2C &&
              sssv_map_n64_priority(10) >= 0x2C &&
              sssv_map_n64_priority(9) >= 0x2C,
          "boot/worker threads do not outrank the main pump thread");

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
