/*
 * The original loader maps overlay ID 1 to the menu/attract entry and ID 0 to
 * the gameplay entry. thread7 used to call the overlay1 symbol unconditionally;
 * this test pins the explicit mapping.
 */

#include "../src/overlay_dispatch.h"

#include <cstdio>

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
    Check(sssv_overlay_entry_for_id(1) == 1, "menu overlay 1 dispatches overlay 1");
    Check(sssv_overlay_entry_for_id(0) == 2, "gameplay overlay 0 dispatches overlay 2");
    Check(sssv_overlay_entry_for_id(1) == 1, "1 -> 0 -> 1 keeps the mapping stable");
    Check(sssv_overlay_entry_for_id(0) == 2, "0 after 1 still dispatches overlay 2");

    std::printf("RESULT: %s checks=%d failures=%d\n", g_failures == 0 ? "PASS" : "FAIL",
                g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
