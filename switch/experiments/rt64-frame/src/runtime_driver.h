// SSSVRecomp-NX 2026-12-11 (T05b) — Runtime renderer fixture results.

#pragma once

#include <cstdint>

namespace sssvnx {
    struct RuntimeRunResult {
        bool context_ok = false;
        bool setup_ok = false;
        bool task_ok = false;
        bool frame_ok = false;
        bool dispatch_ok = false;
        uint32_t checks = 0;
        uint32_t failures = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t red = 0;
        uint32_t green = 0;
        uint32_t blue = 0;
        uint32_t white = 0;
        uint32_t black = 0;
        uint32_t total = 0;
    };

    // Direct adapter mode: Runtime-facing `create_render_context` + `send_dl`
    // on the caller thread. No events/VI thread is started.
    RuntimeRunResult RunRuntimeAdapter(uint32_t runId, uint32_t frameCount, bool textured, bool failInit);

    // Full dispatch mode: `init_events` + `submit_rsp_task` + real SP/DP
    // message queues + VI thread propagation + `join_event_threads`.
    RuntimeRunResult RunRuntimeDispatch(uint32_t runId, bool textured);
}
