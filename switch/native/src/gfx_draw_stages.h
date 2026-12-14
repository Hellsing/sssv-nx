/*
 * Diagnostic stage mirror for the first native draw.
 *
 * Pinned libultraship-nx 90af8e5
 * src/fast/Fast3dWindow.cpp:213-236 performs six operations in one call:
 * mouse StartFrame, ImGui StartDraw, Interpreter::StartFrame, Interpreter::Run,
 * ImGui EndDraw and Interpreter::EndFrame. A hang anywhere inside that call is
 * indistinguishable from outside. Diagnostic builds invoke the same public
 * operations through RunInstrumentedDrawStages, emitting one marker on entry
 * and one on return for every stage. The production build keeps calling
 * Fast3dWindow::DrawAndRunGraphicsCommands directly.
 *
 * This header has no platform dependencies and is host-tested by
 * switch/native/tests/gfx_draw_stages_test.cpp.
 */

#pragma once

#include <cstdint>

namespace sssv_native {

enum class DrawStage : uint8_t {
    MouseStartEnter = 0,
    MouseStartReturn,
    GuiStartEnter,
    GuiStartReturn,
    InterpreterStartEnter,
    InterpreterStartReturn,
    InterpreterRunEnter,
    InterpreterRunReturn,
    GuiEndEnter,
    GuiEndReturn,
    InterpreterEndEnter,
    InterpreterEndReturn,
    Count,
};

inline const char* DrawStageName(DrawStage stage) {
    switch (stage) {
        case DrawStage::MouseStartEnter:
            return "mouse_start_enter";
        case DrawStage::MouseStartReturn:
            return "mouse_start_return";
        case DrawStage::GuiStartEnter:
            return "gui_start_enter";
        case DrawStage::GuiStartReturn:
            return "gui_start_return";
        case DrawStage::InterpreterStartEnter:
            return "interp_start_enter";
        case DrawStage::InterpreterStartReturn:
            return "interp_start_return";
        case DrawStage::InterpreterRunEnter:
            return "interp_run_enter";
        case DrawStage::InterpreterRunReturn:
            return "interp_run_return";
        case DrawStage::GuiEndEnter:
            return "gui_end_enter";
        case DrawStage::GuiEndReturn:
            return "gui_end_return";
        case DrawStage::InterpreterEndEnter:
            return "interp_end_enter";
        case DrawStage::InterpreterEndReturn:
            return "interp_end_return";
        default:
            return "unknown";
    }
}

template <typename Trace, typename MouseStart, typename GuiStart, typename InterpStart,
          typename InterpRun, typename GuiEnd, typename InterpEnd>
void RunInstrumentedDrawStages(Trace&& trace, MouseStart&& mouse_start,
                               GuiStart&& gui_start, InterpStart&& interp_start,
                               InterpRun&& interp_run, GuiEnd&& gui_end,
                               InterpEnd&& interp_end) {
    trace(DrawStage::MouseStartEnter);
    mouse_start();
    trace(DrawStage::MouseStartReturn);
    trace(DrawStage::GuiStartEnter);
    gui_start();
    trace(DrawStage::GuiStartReturn);
    trace(DrawStage::InterpreterStartEnter);
    interp_start();
    trace(DrawStage::InterpreterStartReturn);
    trace(DrawStage::InterpreterRunEnter);
    interp_run();
    trace(DrawStage::InterpreterRunReturn);
    trace(DrawStage::GuiEndEnter);
    gui_end();
    trace(DrawStage::GuiEndReturn);
    trace(DrawStage::InterpreterEndEnter);
    interp_end();
    trace(DrawStage::InterpreterEndReturn);
}

}  // namespace sssv_native
