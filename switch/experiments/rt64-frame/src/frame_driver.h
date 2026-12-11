#pragma once

#include <cstdint>

namespace sssvnx {
    struct FrameRunResult {
        bool setup_ok = false;
        bool gbi_ok = false;
        bool frames_ok = false;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t checks = 0;
        uint32_t failures = 0;
        uint32_t red_pixels = 0;
        uint32_t white_pixels = 0;
        uint32_t black_pixels = 0;
    };

    // Builds the genuine RT64 Application, installs the F3DEX GBI, renders the
    // requested number of deterministic fill/triangle frames (1..100), captures
    // each presented swapchain image, verifies the regions and tears everything
    // down. Frame 0 is a fill only; frame 1 centres the triangle; later frames
    // move it deterministically so ring-buffer reuse and content changes are
    // both observable.
    FrameRunResult RunSyntheticRt64Frame(uint32_t run_id, uint32_t frame_count, bool textured);
}
