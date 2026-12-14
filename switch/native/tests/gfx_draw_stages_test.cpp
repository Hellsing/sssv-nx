/*
 * Host proof for the diagnostic first-draw stage sequence.
 *
 * Pinned libultraship-nx Fast3dWindow::DrawAndRunGraphicsCommands performs
 * mouse setup, ImGui StartDraw, Interpreter::StartFrame, Interpreter::Run,
 * ImGui EndDraw and Interpreter::EndFrame in one call. A hang inside that call
 * cannot be localized from outside. Diagnostic builds mirror the exact public
 * call order through sssv_native::RunInstrumentedDrawStages and emit a marker
 * on entry to and return from each stage. This test pins the stage order and
 * the exact marker names without needing libultraship at host-test time.
 */

#include "../src/gfx_draw_stages.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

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

bool SameList(const std::vector<std::string>& got,
              const std::vector<std::string>& expected) {
    if (got.size() != expected.size()) {
        return false;
    }
    for (size_t i = 0; i < got.size(); ++i) {
        if (got[i] != expected[i]) {
            return false;
        }
    }
    return true;
}

}  // namespace

int main() {
    using sssv_native::DrawStage;
    static const char* const kExpectedNames[] = {
        "mouse_start_enter",
        "mouse_start_return",
        "gui_start_enter",
        "gui_start_return",
        "interp_start_enter",
        "interp_start_return",
        "interp_run_enter",
        "interp_run_return",
        "gui_end_enter",
        "gui_end_return",
        "interp_end_enter",
        "interp_end_return",
    };
    Check(static_cast<int>(DrawStage::Count) == 12, "draw stage count is 12");
    Check(sizeof(kExpectedNames) / sizeof(kExpectedNames[0]) == 12,
          "expected stage name table is complete");
    bool names_ok = true;
    for (int i = 0; i < static_cast<int>(DrawStage::Count); ++i) {
        const char* name = sssv_native::DrawStageName(static_cast<DrawStage>(i));
        if (name == nullptr || std::strcmp(name, kExpectedNames[i]) != 0) {
            names_ok = false;
        }
    }
    Check(names_ok, "every stage has the exact expected name");
    Check(std::strcmp(sssv_native::DrawStageName(static_cast<DrawStage>(99)),
                      "unknown") == 0,
          "out-of-range stage name fails closed to unknown");

    std::vector<std::string> events;
    auto push = [&events](const char* text) { events.emplace_back(text); };
    sssv_native::RunInstrumentedDrawStages(
        [&events, &push](DrawStage stage) {
            push("stage:");
            events.back() += sssv_native::DrawStageName(stage);
        },
        [&push] { push("op:mouse_start"); },
        [&push] { push("op:gui_start"); },
        [&push] { push("op:interp_start"); },
        [&push] { push("op:interp_run"); },
        [&push] { push("op:gui_end"); },
        [&push] { push("op:interp_end"); });

    const std::vector<std::string> expected = {
        "stage:mouse_start_enter", "op:mouse_start", "stage:mouse_start_return",
        "stage:gui_start_enter", "op:gui_start", "stage:gui_start_return",
        "stage:interp_start_enter", "op:interp_start", "stage:interp_start_return",
        "stage:interp_run_enter", "op:interp_run", "stage:interp_run_return",
        "stage:gui_end_enter", "op:gui_end", "stage:gui_end_return",
        "stage:interp_end_enter", "op:interp_end", "stage:interp_end_return",
    };
    Check(SameList(events, expected),
          "stage entry/return markers bracket each operation in pinned order");

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
