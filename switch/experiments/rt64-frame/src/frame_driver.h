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
    // deterministic fill/triangle frames, captures the presented swapchain
    // image, verifies the regions and tears everything down.
    FrameRunResult RunSyntheticRt64Frame(uint32_t run_id);
}
