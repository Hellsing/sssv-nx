// SSSVRecomp-NX 2026-12-11 (T05b) — deterministic synthetic RT64 workload.
//
// The frame goes through the genuine pinned RT64 application: Application,
// Interpreter, the F3DEX GBI handler, RSP vertex processing, RDP fill/triangle
// workloads, RasterShaderUber, the plume Vulkan backend and the VI renderer.
// The GPU readback copies the presented swapchain image in RT64's own
// RenderHookDraw, after the VI draw and before the PRESENT barrier.

#include "frame_driver.h"

#include "rt64_platform.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "common/rt64_common.h"
#include "gbi/rt64_gbi.h"
#include "gbi/rt64_gbi_f3dex.h"
#include "gbi/rt64_gbi_rdp.h"
#include "hle/rt64_application.h"
#include "hle/rt64_interpreter.h"
#include "hle/rt64_present_queue.h"
#include "hle/rt64_rsp.h"
#include "rhi/rt64_render_hooks.h"
#include "shared/rt64_f3d_defines.h"

extern "C" void sssvnx_log(const char *format, ...);

namespace {
    constexpr uint32_t kRdramSize = 8 * 1024 * 1024;
    constexpr uint32_t kDisplayListAddress = 0x00100000;
    constexpr uint32_t kVertexAddress = 0x00110000;
    constexpr uint32_t kMatrixAddress = 0x00111000;
    constexpr uint32_t kViewportAddress = 0x00112000;
    constexpr uint32_t kFramebufferAddress = 0x00300000;
    constexpr uint32_t kFramebufferWidth = 320;
    constexpr uint32_t kFramebufferHeight = 240;
    constexpr uint32_t kTextureAddress = 0x00200000;
    constexpr uint32_t kTextureSize = 16;

    uint8_t *g_rdram = nullptr;
    uint8_t g_header[0x40] = {};
    uint8_t g_dmem[0x1000] = {};
    uint8_t g_imem[0x1000] = {};
    uint32_t g_mi_intr = 0;
    uint32_t g_dpc_start = 0;
    uint32_t g_dpc_end = 0;
    uint32_t g_dpc_current = 0;
    uint32_t g_dpc_status = 0;
    uint32_t g_dpc_clock = 0;
    uint32_t g_dpc_bufbusy = 0;
    uint32_t g_dpc_pipebusy = 0;
    uint32_t g_dpc_tmem = 0;
    uint32_t g_vi_status = 0;
    uint32_t g_vi_origin = 0;
    uint32_t g_vi_width = 0;
    uint32_t g_vi_intr = 0;
    uint32_t g_vi_v_current = 0;
    uint32_t g_vi_timing = 0;
    uint32_t g_vi_v_sync = 0;
    uint32_t g_vi_h_sync = 0;
    uint32_t g_vi_leap = 0;
    uint32_t g_vi_h_start = 0;
    uint32_t g_vi_v_start = 0;
    uint32_t g_vi_v_burst = 0;
    uint32_t g_vi_x_scale = 0;
    uint32_t g_vi_y_scale = 0;

    struct CaptureState {
        std::atomic<bool> armed{false};
        std::atomic<bool> recorded{false};
        std::atomic<bool> copied{false};
        plume::RenderBuffer *buffer = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;
    };

    CaptureState g_capture;

    // Bounded diagnostic watchdog: reports the current pipeline stage every
    // five seconds so a hardware stall is attributable without GDB.
    std::atomic<const char *> g_stage{"startup"};
    std::atomic<bool> g_watchdogStop{false};
    std::atomic<bool> g_abortRun{false};

    void SetStage(const char *stage) {
        g_stage.store(stage, std::memory_order_release);
    }

    void Watchdog() {
        while (!g_watchdogStop.load(std::memory_order_acquire)) {
            svcSleepThread(5'000'000'000ULL);
            if (!g_watchdogStop.load(std::memory_order_acquire)) {
                sssvnx_log("[i] alive stage=%s", g_stage.load(std::memory_order_acquire));
            }
        }
    }

    struct WatchdogGuard {
        std::thread thread;

        WatchdogGuard() {
            g_watchdogStop.store(false, std::memory_order_release);
            thread = std::thread(Watchdog);
        }

        void Stop() {
            g_watchdogStop.store(true, std::memory_order_release);
            if (thread.joinable()) {
                thread.join();
            }
        }

        ~WatchdogGuard() {
            Stop();
        }
    };

    void CaptureHook(plume::RenderCommandList *commandList, plume::RenderFramebuffer *framebuffer) {
        if (!g_capture.armed.load(std::memory_order_acquire)) {
            return;
        }

        if (g_capture.recorded.exchange(true, std::memory_order_acq_rel)) {
            return;
        }

        if (plume::CaptureFramebufferColor(commandList, framebuffer, g_capture.buffer, g_capture.width, g_capture.height)) {
            g_capture.copied.store(true, std::memory_order_release);
        }
    }

    void CheckInterruptsNoop() {
        // RT64 calls this from State::spInterrupt after each display list.
    }

    // Binds an unattributable RT64 present stall to a bounded failure instead
    // of an infinite wait. Uses the present queue's own public mutex and
    // condition variable, so the read is synchronised with notifyPresentId().
    bool WaitForPresentBounded(RT64::PresentQueue *queue, uint64_t waitId, uint32_t timeoutMs) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        std::unique_lock<std::mutex> lock(queue->presentIdMutex);
        while (queue->presentId < waitId) {
            if (queue->presentIdCondition.wait_until(lock, deadline) == std::cv_status::timeout) {
                return queue->presentId >= waitId;
            }
        }
        return true;
    }

    struct DisplayListBuilder {
        std::vector<RT64::DisplayList> words;

        void push(uint32_t w0, uint32_t w1) {
            RT64::DisplayList command;
            command.w0 = w0;
            command.w1 = w1;
            words.push_back(command);
        }
    };

    void commandSetColorImage(DisplayListBuilder &builder, uint32_t address) {
        const uint32_t w0 = 0xFF000000U | (uint32_t(G_IM_FMT_RGBA) << 21) | (uint32_t(G_IM_SIZ_32b) << 19) | (kFramebufferWidth - 1);
        builder.push(w0, address);
    }

    void commandSetScissor(DisplayListBuilder &builder) {
        builder.push(0xED000000U | (0U << 12) | 0U, ((kFramebufferWidth * 4) << 12) | (kFramebufferHeight * 4));
    }

    void commandSetOtherModeH(DisplayListBuilder &builder, uint32_t size, uint32_t offset, uint32_t data) {
        builder.push(0xBA000000U | (size & 0xFFU) | ((offset & 0xFFU) << 8), data);
    }

    void commandSetFillColor(DisplayListBuilder &builder, uint32_t rgba) {
        builder.push(0xF7000000U, rgba);
    }

    void commandFillRect(DisplayListBuilder &builder, uint32_t ulx, uint32_t uly, uint32_t lrx, uint32_t lry) {
        builder.push(0xF6000000U | ((lrx & 0xFFFU) << 12) | (lry & 0xFFFU), ((ulx & 0xFFFU) << 12) | (uly & 0xFFFU));
    }

    void commandMatrix(DisplayListBuilder &builder, uint32_t address, uint8_t params) {
        builder.push(0x01000000U | (uint32_t(params) << 16), address);
    }

    void commandViewport(DisplayListBuilder &builder, uint32_t address) {
        builder.push(0x03000000U | (0x80U << 16), address);
    }

    void commandVertices(DisplayListBuilder &builder, uint32_t address, uint32_t count, uint32_t destination) {
        // F3DEX G_VTX: 6-bit count at bit 10, 7-bit destination at bit 17.
        builder.push(0x04000000U | ((count & 0x3FU) << 10) | ((destination & 0x7FU) << 17), address);
    }

    void commandTriangle(DisplayListBuilder &builder, uint32_t a, uint32_t b, uint32_t c) {
        // F3DEX G_TRI1: 7-bit vertex-cache indices at bits 17, 9 and 1.
        builder.push(0xBF000000U, ((a * 2) << 16) | ((b * 2) << 8) | (c * 2));
    }

    void commandCombineShade(DisplayListBuilder &builder) {
        // 1-cycle (A - B) * C + D with A=D=SHADE, B=ZERO, C=ZERO.
        // Raw RDP selectors (not the enum values): C_SHADE=4, C_ZERO=8/10,
        // A_SHADE=4, A_ZERO=7. RT64 runs cycle 1 for 1-cycle mode.
        builder.push(0xFC00008AU, 0x089C013CU);
    }

    void commandSetTextureImage(DisplayListBuilder &builder, uint8_t fmt, uint8_t siz, uint16_t width, uint32_t address) {
        builder.push(0xFD000000U | (uint32_t(fmt) << 21) | (uint32_t(siz) << 19) | (uint32_t(width - 1) & 0xFFFU), address);
    }

    void commandSetTile(DisplayListBuilder &builder, uint8_t tile, uint8_t fmt, uint8_t siz, uint16_t line, uint16_t tmem, uint8_t palette) {
        const uint32_t w0 = 0xF5000000U | (uint32_t(fmt) << 21) | (uint32_t(siz) << 19) | (uint32_t(line & 0x1FFU) << 9) | (uint32_t(tmem) & 0x1FFU);
        const uint32_t w1 = (uint32_t(tile) << 24) | (uint32_t(palette) << 20);
        builder.push(w0, w1);
    }

    void commandSetTileSize(DisplayListBuilder &builder, uint8_t tile, uint16_t uls, uint16_t ult, uint16_t lrs, uint16_t lrt) {
        const uint32_t w0 = 0xF2000000U | (uint32_t(uls & 0xFFFU) << 12) | uint32_t(ult & 0xFFFU);
        const uint32_t w1 = (uint32_t(tile) << 24) | (uint32_t(lrs & 0xFFFU) << 12) | uint32_t(lrt & 0xFFFU);
        builder.push(w0, w1);
    }

    void commandLoadBlock(DisplayListBuilder &builder, uint8_t tile, uint16_t uls, uint16_t ult, uint16_t lrs, uint16_t dxt) {
        const uint32_t w0 = 0xF3000000U | (uint32_t(uls & 0xFFFU) << 12) | uint32_t(ult & 0xFFFU);
        const uint32_t w1 = (uint32_t(tile) << 24) | (uint32_t(lrs & 0xFFFU) << 12) | uint32_t(dxt & 0xFFFU);
        builder.push(w0, w1);
    }

    void commandTexture(DisplayListBuilder &builder, uint8_t on, uint8_t tile, uint8_t level, uint16_t sc, uint16_t tc) {
        // F3DEX (not F3DEX2) uses 0xBB for G_TEXTURE; 0xD7 is the F3DEX2 opcode.
        const uint32_t w0 = 0xBB000000U | (uint32_t(level & 0x7U) << 11) | (uint32_t(tile & 0x7U) << 8) | uint32_t(on);
        const uint32_t w1 = (uint32_t(sc) << 16) | uint32_t(tc);
        builder.push(w0, w1);
    }

    void commandSetPrimColor(DisplayListBuilder &builder, uint32_t rgba) {
        builder.push(0xFA000000U, rgba);
    }

    void commandCombineTexture(DisplayListBuilder &builder) {
        // One-cycle texture pass derived from the known shade combine:
        // A = D = TEXEL0, B = 0, C = primitive alpha (set to zero), so the
        // result is (TEXEL0 - 0) * 0 + TEXEL0 = TEXEL0. Alpha is TEXEL0 alpha.
        builder.push(0xFC00102AU, 0x089C0079U);
    }

    void writeTexture(uint8_t *rdram) {
        // 16x16 RGBA16 with four 8x8 colour regions: red, green / blue, white.
        // This is synthetic data authored here, not ROM-derived.
        const uint16_t red = 0xF801;
        const uint16_t green = 0x07C1;
        const uint16_t blue = 0x003F;
        const uint16_t white = 0xFFFF;
        uint16_t *texture = reinterpret_cast<uint16_t *>(rdram + kTextureAddress);
        for (uint32_t y = 0; y < kTextureSize; y++) {
            for (uint32_t x = 0; x < kTextureSize; x++) {
                const bool right = (x >= kTextureSize / 2);
                const bool bottom = (y >= kTextureSize / 2);
                texture[y * kTextureSize + x] = right ? (bottom ? white : green) : (bottom ? blue : red);
            }
        }
    }

    void writeTexturedVertex(uint8_t *rdram, uint32_t address, uint32_t index, int16_t x, int16_t y, int16_t s, int16_t t) {
        RT64::RSP::Vertex vertex = {};
        vertex.x = x;
        vertex.y = y;
        vertex.z = 0;
        vertex.flag = 0;
        vertex.s = s;
        vertex.t = t;
        vertex.color.r = 255;
        vertex.color.g = 255;
        vertex.color.b = 255;
        vertex.color.a = 255;
        std::memcpy(rdram + address + index * sizeof(RT64::RSP::Vertex), &vertex, sizeof(vertex));
    }

    void commandFullSync(DisplayListBuilder &builder) {
        builder.push(0xE9000000U, 0);
    }

    void commandEndDisplayList(DisplayListBuilder &builder) {
        builder.push(0xB8000000U, 0);
    }

    void writeFixedMatrix(uint8_t *rdram, uint32_t address, const float values[4][4]) {
        RT64::FixedMatrix matrix = {};
        for (uint32_t i = 0; i < 4; i++) {
            for (uint32_t j = 0; j < 4; j++) {
                const int32_t fixed = int32_t(values[i][j] * 65536.0f);
                // FixedMatrix::toFloat(i, j) reads column j ^ 1 (the N64's
                // paired-column ordering). Store each column in its read slot.
                const uint32_t slot = j ^ 1U;
                matrix.integer[i][slot] = int16_t(fixed >> 16);
                matrix.frac[i][slot] = uint16_t(fixed & 0xFFFF);
            }
        }
        std::memcpy(rdram + address, &matrix, sizeof(matrix));
    }

    void writeViewport(uint8_t *rdram, uint32_t address) {
        Vp_t viewport = {};
        viewport.vscale[0] = int16_t(120 * 4);
        viewport.vscale[1] = int16_t(160 * 4);
        viewport.vscale[2] = 0;
        viewport.vscale[3] = 511;
        viewport.vtrans[0] = int16_t(120 * 4);
        viewport.vtrans[1] = int16_t(160 * 4);
        viewport.vtrans[2] = 0;
        viewport.vtrans[3] = 0;
        std::memcpy(rdram + address, &viewport, sizeof(viewport));
    }

    void writeVertex(uint8_t *rdram, uint32_t address, uint32_t index, int16_t x, int16_t y) {
        RT64::RSP::Vertex vertex = {};
        vertex.x = x;
        vertex.y = y;
        vertex.z = 0;
        vertex.flag = 0;
        vertex.s = 0;
        vertex.t = 0;
        vertex.color.r = 255;
        vertex.color.g = 255;
        vertex.color.b = 255;
        vertex.color.a = 255;
        std::memcpy(rdram + address + index * sizeof(RT64::RSP::Vertex), &vertex, sizeof(vertex));
    }

    uint64_t buildDisplayList(uint8_t *rdram, uint32_t triangleLeft, bool withTriangle) {
        DisplayListBuilder builder;

        commandSetColorImage(builder, kFramebufferAddress);
        commandSetScissor(builder);
        // Fill cycle: RT64 renders the rectangle as a FillRect clear using the
        // fill colour (rt64_framebuffer_renderer.cpp:1518-1531).
        commandSetOtherModeH(builder, 2, 20, 3U << 20);
        commandSetFillColor(builder, 0xFF0000FFU);
        commandFillRect(builder, 0, 0, kFramebufferWidth * 4, kFramebufferHeight * 4);
        // Restore 1-cycle for the geometry pass.
        commandSetOtherModeH(builder, 2, 20, 0U);

        if (withTriangle) {
            const float projection[4][4] = {
                { 1.0f / 160.0f, 0.0f, 0.0f, 0.0f },
                { 0.0f, -1.0f / 120.0f, 0.0f, 0.0f },
                { 0.0f, 0.0f, 1.0f, 0.0f },
                { -1.0f, 1.0f, 0.0f, 1.0f },
            };
            const float modelView[4][4] = {
                { 1.0f, 0.0f, 0.0f, 0.0f },
                { 0.0f, 1.0f, 0.0f, 0.0f },
                { 0.0f, 0.0f, 1.0f, 0.0f },
                { 0.0f, 0.0f, 0.0f, 1.0f },
            };

            writeFixedMatrix(rdram, kMatrixAddress, projection);
            writeFixedMatrix(rdram, kMatrixAddress + sizeof(RT64::FixedMatrix), modelView);
            writeViewport(rdram, kViewportAddress);

            const int16_t left = int16_t(triangleLeft);
            writeVertex(rdram, kVertexAddress, 0, left, 80);
            writeVertex(rdram, kVertexAddress, 1, int16_t(left + 160), 80);
            writeVertex(rdram, kVertexAddress, 2, int16_t(left + 80), 200);

            commandMatrix(builder, kMatrixAddress, 0x03);
            commandMatrix(builder, kMatrixAddress + sizeof(RT64::FixedMatrix), 0x02);
            commandViewport(builder, kViewportAddress);
            commandCombineShade(builder);
            commandVertices(builder, kVertexAddress, 3, 0);
            commandTriangle(builder, 0, 1, 2);
        }

        commandFullSync(builder);
        commandEndDisplayList(builder);

        const size_t bytes = builder.words.size() * sizeof(RT64::DisplayList);
        std::memcpy(rdram + kDisplayListAddress, builder.words.data(), bytes);
        return bytes;
    }

    uint64_t buildTexturedDisplayList(uint8_t *rdram) {
        DisplayListBuilder builder;

        commandSetColorImage(builder, kFramebufferAddress);
        commandSetScissor(builder);
        commandSetOtherModeH(builder, 2, 20, 3U << 20);
        commandSetFillColor(builder, 0x000000FFU);
        commandFillRect(builder, 0, 0, kFramebufferWidth * 4, kFramebufferHeight * 4);
        commandSetOtherModeH(builder, 2, 20, 0U);

        const float projection[4][4] = {
            { 1.0f / 160.0f, 0.0f, 0.0f, 0.0f },
            { 0.0f, -1.0f / 120.0f, 0.0f, 0.0f },
            { 0.0f, 0.0f, 1.0f, 0.0f },
            { -1.0f, 1.0f, 0.0f, 1.0f },
        };
        const float modelView[4][4] = {
            { 1.0f, 0.0f, 0.0f, 0.0f },
            { 0.0f, 1.0f, 0.0f, 0.0f },
            { 0.0f, 0.0f, 1.0f, 0.0f },
            { 0.0f, 0.0f, 0.0f, 1.0f },
        };
        writeFixedMatrix(rdram, kMatrixAddress, projection);
        writeFixedMatrix(rdram, kMatrixAddress + sizeof(RT64::FixedMatrix), modelView);
        writeViewport(rdram, kViewportAddress);

        writeTexture(rdram);
        // 16x16 RGBA16. line = 4 (32 bytes per row / 8); the block load covers
        // 256 texels, i.e. 64 TMEM words.
        commandSetTextureImage(builder, uint8_t(G_IM_FMT_RGBA), uint8_t(G_IM_SIZ_16b), kTextureSize, kTextureAddress);
        commandSetTile(builder, 0, uint8_t(G_IM_FMT_RGBA), uint8_t(G_IM_SIZ_16b), 4, 0, 0);
        // LOADBLOCK lrs is a texel count minus one: 256 texels -> 255. The RDP
        // load command overwrites the tile's lrs/lrt, so SETTILESIZE must come
        // after it to describe the sampling rectangle (quarter-texel units:
        // 16 texels -> 60).
        commandLoadBlock(builder, 0, 0, 0, kTextureSize * kTextureSize - 1, 0);
        commandSetTileSize(builder, 0, 0, 0, (kTextureSize - 1) * 4, (kTextureSize - 1) * 4);
        commandTexture(builder, 1, 0, 0, 0xFFFF, 0xFFFF);
        commandSetPrimColor(builder, 0x00000000U);
        commandCombineTexture(builder);

        const int16_t left = 80;
        const int16_t top = 80;
        const int16_t right = 240;
        const int16_t bottom = 200;
        const int16_t sMax = int16_t(kTextureSize * 32);
        const int16_t tMax = int16_t(kTextureSize * 32);
        writeTexturedVertex(rdram, kVertexAddress, 0, left, top, 0, 0);
        writeTexturedVertex(rdram, kVertexAddress, 1, right, top, sMax, 0);
        writeTexturedVertex(rdram, kVertexAddress, 2, right, bottom, sMax, tMax);
        writeTexturedVertex(rdram, kVertexAddress, 3, left, bottom, 0, tMax);

        // Explicitly clear geometry mode so both quad triangles are drawn
        // regardless of the default culling state.
        builder.push(0xB7000000U, 0U);
        commandMatrix(builder, kMatrixAddress, 0x03);
        commandMatrix(builder, kMatrixAddress + sizeof(RT64::FixedMatrix), 0x02);
        commandViewport(builder, kViewportAddress);
        commandVertices(builder, kVertexAddress, 4, 0);
        commandTriangle(builder, 0, 1, 2);
        commandTriangle(builder, 0, 2, 3);

        commandFullSync(builder);
        commandEndDisplayList(builder);

        const size_t bytes = builder.words.size() * sizeof(RT64::DisplayList);
        std::memcpy(rdram + kDisplayListAddress, builder.words.data(), bytes);
        return bytes;
    }

    void configureVi() {
        const uint32_t rowBytes = kFramebufferWidth * 4;
        g_vi_status = VI_STATUS_TYPE_32_BIT;
        g_vi_origin = kFramebufferAddress + rowBytes;
        g_vi_width = kFramebufferWidth;
        g_vi_intr = 0;
        g_vi_v_current = 0;
        g_vi_timing = 0;
        g_vi_v_sync = 0x20D;
        g_vi_h_sync = 0x0C15;
        g_vi_leap = 0;
        g_vi_h_start = (108U << 16) | 748U;
        g_vi_v_start = (0U << 16) | 480U;
        g_vi_v_burst = 0;
        g_vi_x_scale = 0x800;
        g_vi_y_scale = 0x400;
    }

    bool installF3dexRdp(RT64::Application *app) {
        RT64::GBI &gbi = app->interpreter->gbiManager.gbiCache[uint32_t(RT64::GBIUCode::F3DEX)];
        if (gbi.ucode == RT64::GBIUCode::Unknown) {
            gbi.ucode = RT64::GBIUCode::F3DEX;
            RT64::GBI_RDP::setup(&gbi, true);
            RT64::GBI_F3DEX::setup(&gbi);
        }

        app->interpreter->hleGBI = &gbi;
        app->state->rsp->setGBI(&gbi);
        if (gbi.resetFromTask != nullptr) {
            gbi.resetFromTask(app->state.get());
        }

        return app->interpreter->hleGBI != nullptr;
    }

    struct PixelStats {
        uint32_t red = 0;
        uint32_t green = 0;
        uint32_t blue = 0;
        uint32_t white = 0;
        uint32_t black = 0;
        uint32_t total = 0;
        uint64_t redSumX = 0;
        uint64_t redSumY = 0;
        uint64_t greenSumX = 0;
        uint64_t greenSumY = 0;
        uint64_t blueSumX = 0;
        uint64_t blueSumY = 0;
        uint32_t redMinX = UINT32_MAX;
        uint32_t redMaxX = 0;
        uint32_t redMinY = UINT32_MAX;
        uint32_t redMaxY = 0;
        uint32_t whiteMinX = UINT32_MAX;
        uint32_t whiteMaxX = 0;
        uint32_t whiteMinY = UINT32_MAX;
        uint32_t whiteMaxY = 0;
    };

    bool isRed(uint8_t r, uint8_t g, uint8_t b) {
        return (r >= 160) && (int(r) >= int(g) * 2) && (int(r) >= int(b) * 2);
    }

    bool isGreen(uint8_t r, uint8_t g, uint8_t b) {
        return (g >= 160) && (int(g) >= int(r) * 2) && (int(g) >= int(b) * 2);
    }

    bool isBlue(uint8_t r, uint8_t g, uint8_t b) {
        return (b >= 160) && (int(b) >= int(r) * 2) && (int(b) >= int(g) * 2);
    }

    bool isWhite(uint8_t r, uint8_t g, uint8_t b) {
        const int maximum = std::max({ int(r), int(g), int(b) });
        const int minimum = std::min({ int(r), int(g), int(b) });
        return (minimum >= 160) && ((maximum - minimum) <= 60);
    }

    bool isBlack(uint8_t r, uint8_t g, uint8_t b) {
        return (r <= 40) && (g <= 40) && (b <= 40);
    }

    PixelStats classify(const std::vector<uint8_t> &pixels, uint32_t width, uint32_t height) {
        PixelStats stats;
        stats.total = width * height;
        for (uint32_t y = 0; y < height; y += 2) {
            for (uint32_t x = 0; x < width; x += 2) {
                const size_t offset = (size_t(y) * width + x) * 4;
                const uint8_t r = pixels[offset + 0];
                const uint8_t g = pixels[offset + 1];
                const uint8_t b = pixels[offset + 2];
                if (isRed(r, g, b)) {
                    stats.red++;
                    stats.redSumX += x;
                    stats.redSumY += y;
                    stats.redMinX = std::min(stats.redMinX, x);
                    stats.redMaxX = std::max(stats.redMaxX, x);
                    stats.redMinY = std::min(stats.redMinY, y);
                    stats.redMaxY = std::max(stats.redMaxY, y);
                }
                else if (isGreen(r, g, b)) {
                    stats.green++;
                    stats.greenSumX += x;
                    stats.greenSumY += y;
                }
                else if (isBlue(r, g, b)) {
                    stats.blue++;
                    stats.blueSumX += x;
                    stats.blueSumY += y;
                }
                else if (isWhite(r, g, b)) {
                    stats.white++;
                    stats.whiteMinX = std::min(stats.whiteMinX, x);
                    stats.whiteMaxX = std::max(stats.whiteMaxX, x);
                    stats.whiteMinY = std::min(stats.whiteMinY, y);
                    stats.whiteMaxY = std::max(stats.whiteMaxY, y);
                }
                else if (isBlack(r, g, b)) {
                    stats.black++;
                }
            }
        }
        // The scan steps by two in both axes.
        stats.total /= 4;
        return stats;
    }

    void logCheck(sssvnx::FrameRunResult &result, bool condition, const char *format, ...) {
        char message[512];
        va_list args;
        va_start(args, format);
        std::vsnprintf(message, sizeof(message), format, args);
        va_end(args);
        sssvnx_log("%s: %s", condition ? "PASS" : "FAIL", message);
        result.checks++;
        if (!condition) {
            result.failures++;
        }
    }
}

namespace sssvnx {
    FrameRunResult RunSyntheticRt64Frame(uint32_t run_id, uint32_t frame_count, bool textured) {
        FrameRunResult result;
        g_abortRun.store(false, std::memory_order_release);

        g_rdram = static_cast<uint8_t *>(std::aligned_alloc(16, kRdramSize));
        if (g_rdram == nullptr) {
            sssvnx_log("FAIL: RDRAM allocation");
            result.failures++;
            return result;
        }
        std::memset(g_rdram, 0, kRdramSize);

        configureVi();

        g_watchdogStop.store(false, std::memory_order_release);
        WatchdogGuard watchdog;
        RT64::Application::Core core = {};
        core.window = nwindowGetDefault();
        core.HEADER = g_header;
        core.RDRAM = g_rdram;
        core.DMEM = g_dmem;
        core.IMEM = g_imem;
        core.MI_INTR_REG = &g_mi_intr;
        core.DPC_START_REG = &g_dpc_start;
        core.DPC_END_REG = &g_dpc_end;
        core.DPC_CURRENT_REG = &g_dpc_current;
        core.DPC_STATUS_REG = &g_dpc_status;
        core.DPC_CLOCK_REG = &g_dpc_clock;
        core.DPC_BUFBUSY_REG = &g_dpc_bufbusy;
        core.DPC_PIPEBUSY_REG = &g_dpc_pipebusy;
        core.DPC_TMEM_REG = &g_dpc_tmem;
        core.VI_STATUS_REG = &g_vi_status;
        core.VI_ORIGIN_REG = &g_vi_origin;
        core.VI_WIDTH_REG = &g_vi_width;
        core.VI_INTR_REG = &g_vi_intr;
        core.VI_V_CURRENT_LINE_REG = &g_vi_v_current;
        core.VI_TIMING_REG = &g_vi_timing;
        core.VI_V_SYNC_REG = &g_vi_v_sync;
        core.VI_H_SYNC_REG = &g_vi_h_sync;
        core.VI_LEAP_REG = &g_vi_leap;
        core.VI_H_START_REG = &g_vi_h_start;
        core.VI_V_START_REG = &g_vi_v_start;
        core.VI_V_BURST_REG = &g_vi_v_burst;
        core.VI_X_SCALE_REG = &g_vi_x_scale;
        core.VI_Y_SCALE_REG = &g_vi_y_scale;
        core.checkInterrupts = CheckInterruptsNoop;

        RT64::ApplicationConfiguration appConfig;
        appConfig.detectDataPath = false;
        appConfig.dataPath = "sdmc:/sssvnx-t05b";
        appConfig.useConfigurationFile = false;

        sssvnx_log("run=%08X creating RT64::Application", run_id);
        auto app = std::make_unique<RT64::Application>(core, appConfig);
        app->userConfig.graphicsAPI = RT64::UserConfiguration::GraphicsAPI::Vulkan;
        app->userConfig.developerMode = false;
        app->userConfig.antialiasing = RT64::UserConfiguration::Antialiasing::None;
        app->userConfig.internalColorFormat = RT64::UserConfiguration::InternalColorFormat::Standard;
        app->userConfig.displayBuffering = RT64::UserConfiguration::DisplayBuffering::Triple;
        app->userConfig.filtering = RT64::UserConfiguration::Filtering::Nearest;
        app->userConfig.resolution = RT64::UserConfiguration::Resolution::Original;

        SetStage("application.setup");
        const RT64::Application::SetupResult setupResult = app->setup(0);
        result.setup_ok = (setupResult == RT64::Application::SetupResult::Success) && (app->device != nullptr) && (app->swapChain != nullptr);
        logCheck(result, result.setup_ok, "RT64 Application::setup (result=%d)", int(setupResult));
        if (!result.setup_ok) {
            app->end();
            app.reset();
            std::free(g_rdram);
            g_rdram = nullptr;
            return result;
        }

        // The desktop swapchain is created lazily by the present thread. T05b
        // needs the presented extent before the first frame for the readback
        // buffer and the VI oracle, so create it once here.
        SetStage("swapchain.resize");
        if (app->swapChain->needsResize()) {
            logCheck(result, app->swapChain->resize(), "swapchain resize (VI surface)");
        }

        result.width = app->swapChain->getWidth();
        result.height = app->swapChain->getHeight();
        logCheck(result, (result.width > 0) && (result.height > 0), "swapchain %ux%u", result.width, result.height);
        logCheck(result, !app->swapChain->isEmpty(), "swapchain is not empty");
        if ((result.width == 0) || (result.height == 0) || app->swapChain->isEmpty()) {
            app->end();
            app.reset();
            std::free(g_rdram);
            g_rdram = nullptr;
            return result;
        }

        app->sharedQueueResources->setSwapChainSize(result.width, result.height);

        SetStage("installGBI");
        result.gbi_ok = installF3dexRdp(app.get());
        logCheck(result, result.gbi_ok, "F3DEX GBI installed (cache slot, no ucode hash)");

        configureVi();

        const uint64_t bytes = buildDisplayList(g_rdram, 80, true);
        logCheck(result, bytes > 0, "display list built (%llu bytes)", static_cast<unsigned long long>(bytes));

        SetStage("readback.create");
        g_capture.width = result.width;
        g_capture.height = result.height;
        std::unique_ptr<plume::RenderBuffer> readbackBuffer = app->device->createBuffer(plume::RenderBufferDesc::ReadbackBuffer(uint64_t(result.width) * result.height * 4));
        g_capture.buffer = readbackBuffer.get();
        logCheck(result, g_capture.buffer != nullptr, "readback buffer created (%u bytes)", result.width * result.height * 4);
        RT64::SetRenderHooks(nullptr, CaptureHook, nullptr);

        std::vector<uint8_t> pixels;

        auto renderFrame = [&](uint32_t frameIndex, uint32_t triangleLeft, bool withTriangle, const char *label, bool textured = false) {
            if (textured) {
                buildTexturedDisplayList(g_rdram);
            }
            else {
                buildDisplayList(g_rdram, triangleLeft, withTriangle);
            }
            SetStage("rsp.reset");
            app->state->rsp->reset();
            if (app->interpreter->hleGBI != nullptr) {
                app->state->rsp->setGBI(app->interpreter->hleGBI);
            }

            g_capture.recorded.store(false);
            g_capture.copied.store(false);
            g_capture.armed.store(true, std::memory_order_release);

            sssvnx_log("[i] %s: processDisplayLists begin", label);
            SetStage("processDisplayLists");
            app->processDisplayLists(g_rdram, kDisplayListAddress, 0, true);
            sssvnx_log("[i] %s: processDisplayLists end", label);
            if (textured) {
                const RT64::RSP::TextureState &ts = app->state->rsp->textureState;
                sssvnx_log("[i] texstate on=%u tile=%u sc=%u tc=%u", ts.on, ts.tile, ts.sc, ts.tc);
                for (uint32_t i = 0; i < 4; i++) {
                    const RT64::RSP::Vertex &v = app->state->rsp->vertices[i];
                    sssvnx_log("[i] texvtx%u s=%d t=%d", i, v.s, v.t);
                }
            }

            sssvnx_log("[i] %s: updateScreen begin", label);
            SetStage("updateScreen");
            // A VI register change makes RT64's present heuristic observe a new
            // screen; the renderer ignores vCurrentLine when not interlaced.
            g_vi_v_current = frameIndex;
            app->updateScreen();
            sssvnx_log("[i] %s: updateScreen end", label);

            sssvnx_log("[i] %s: waitForPresentId begin", label);
            SetStage("waitForPresentId");
            const uint64_t waitId = app->state->presentId;
            if (!WaitForPresentBounded(app->presentQueue.get(), waitId, 15000)) {
                logCheck(result, false, "%s present id %llu not notified within 15 s", label, static_cast<unsigned long long>(waitId));
                g_abortRun.store(true, std::memory_order_release);
                return PixelStats{};
            }
            app->presentQueue->waitForIdle();
            sssvnx_log("[i] %s: waitForPresentId end", label);

            g_capture.armed.store(false, std::memory_order_release);

            if (!g_capture.copied.load(std::memory_order_acquire)) {
                sssvnx_log("FAIL: %s readback was not recorded", label);
                result.failures++;
                result.checks++;
                return PixelStats{};
            }

            pixels.assign(size_t(result.width) * result.height * 4, 0);
            void *mapped = g_capture.buffer->map();
            if (mapped == nullptr) {
                sssvnx_log("FAIL: %s readback map", label);
                result.failures++;
                result.checks++;
                return PixelStats{};
            }
            std::memcpy(pixels.data(), mapped, pixels.size());
            g_capture.buffer->unmap();

            return classify(pixels, result.width, result.height);
        };

        // A present that never notifies is a bounded, attributable failure. The
        // RT64 teardown joins the stuck present thread, so exiting the process
        // directly keeps the harness bounded; the log is already flushed.
        auto abortIfNeeded = [&]() {
            if (!g_abortRun.load(std::memory_order_acquire)) {
                return;
            }
            result.frames_ok = false;
            sssvnx_log("RESULT: FAIL checks=%u failures=%u", result.checks, result.failures);
            sssvnx_log("ABORT: bounded present wait expired; skipping teardown so the harness stays bounded");
            std::fflush(stdout);
            std::fflush(stderr);
            svcExitProcess();
        };

        if (textured) {
            // One genuine textured draw through the F3DEX display list, the
            // pinned RSP/RDP, TextureCache/TextureDecodeCS, the raster pipeline
            // and VI presentation. The four 8x8 regions are synthetic.
            PixelStats tex = renderFrame(0, 0, false, "frame0-textured", true);
            abortIfNeeded();
            result.red_pixels = tex.red;
            result.white_pixels = tex.white;
            result.black_pixels = tex.black;
            logCheck(result, tex.red > (tex.total / 100), "textured red region=%u/%u", tex.red, tex.total);
            logCheck(result, tex.green > (tex.total / 100), "textured green region=%u/%u", tex.green, tex.total);
            logCheck(result, tex.blue > (tex.total / 100), "textured blue region=%u/%u", tex.blue, tex.total);
            logCheck(result, tex.white > (tex.total / 100), "textured white region=%u/%u", tex.white, tex.total);
            if (tex.red > 0) {
                sssvnx_log("[i] textured red bbox x=%u..%u y=%u..%u", tex.redMinX, tex.redMaxX, tex.redMinY, tex.redMaxY);
            }
            if (pixels.size() >= size_t(result.width) * result.height * 4) {
                for (uint32_t gy = 1; gy <= 3; gy++) {
                    for (uint32_t gx = 1; gx <= 5; gx++) {
                        const uint32_t sx = (result.width * gx) / 6;
                        const uint32_t sy = (result.height * gy) / 4;
                        const size_t o = (size_t(sy) * result.width + sx) * 4;
                        sssvnx_log("[i] tex sample %u,%u = %u,%u,%u,%u", sx, sy, pixels[o], pixels[o + 1], pixels[o + 2], pixels[o + 3]);
                    }
                }
            }
            if ((tex.red > 0) && (tex.green > 0) && (tex.blue > 0)) {
                const uint32_t redCx = uint32_t(tex.redSumX / tex.red);
                const uint32_t redCy = uint32_t(tex.redSumY / tex.red);
                const uint32_t greenCx = uint32_t(tex.greenSumX / tex.green);
                const uint32_t blueCy = uint32_t(tex.blueSumY / tex.blue);
                logCheck(result, redCx < greenCx, "texture orientation: red left of green (%u < %u)", redCx, greenCx);
                logCheck(result, blueCy > redCy, "texture orientation: blue below red (%u > %u)", blueCy, redCy);
            }
        }
        else {

        // Frame 0: fill only. Proves present + readback + VI geometry.
        PixelStats fill = renderFrame(0, 0, false, "frame0-fill");
        abortIfNeeded();
        result.red_pixels = fill.red;
        result.white_pixels = fill.white;
        result.black_pixels = fill.black;
        logCheck(result, fill.red > (fill.total / 10), "frame0 fill red pixels=%u/%u", fill.red, fill.total);
        logCheck(result, fill.white < (fill.total / 100), "frame0 has no white geometry (white=%u)", fill.white);
        logCheck(result, fill.black < (fill.total / 2), "frame0 not mostly black (black=%u/%u)", fill.black, fill.total);
        if (pixels.size() >= 4) {
            const size_t centerOffset = (size_t(result.height / 2) * result.width + result.width / 2) * 4;
            sssvnx_log("[i] frame0 pixels: [0]=%u,%u,%u,%u center=%u,%u,%u,%u",
                pixels[0], pixels[1], pixels[2], pixels[3],
                pixels[centerOffset + 0], pixels[centerOffset + 1], pixels[centerOffset + 2], pixels[centerOffset + 3]);
        }

        // Frame 1: fill + centred triangle.
        if (frame_count >= 2) {
            PixelStats centered = renderFrame(1, 80, true, "frame1-triangle");
            abortIfNeeded();
            result.red_pixels = centered.red;
            result.white_pixels = centered.white;
            result.black_pixels = centered.black;
            logCheck(result, centered.red > (centered.total / 10), "frame1 red background=%u/%u", centered.red, centered.total);
            logCheck(result, centered.white > (centered.total / 100), "frame1 white triangle=%u/%u", centered.white, centered.total);
            if (centered.white > 0) {
                const uint32_t centerX = (centered.whiteMinX + centered.whiteMaxX) / 2;
                const uint32_t centerY = (centered.whiteMinY + centered.whiteMaxY) / 2;
                const uint32_t dx = (centerX > result.width / 2) ? (centerX - result.width / 2) : (result.width / 2 - centerX);
                const uint32_t dy = (centerY > result.height / 2) ? (centerY - result.height / 2) : (result.height / 2 - centerY);
                logCheck(result, (dx < result.width / 6) && (dy < result.height / 4), "frame1 triangle centred (%u,%u)", centerX, centerY);
            }
        }

        // Frames 2..N-1: deterministic horizontal movement. Each frame is a
        // complete present/readback cycle with different content, so swapchain
        // ring reuse and content tracking are both observable. The triangle
        // stays fully inside the viewport (world x 20..159, right edge <= 319).
        // The affine screen mapping is derived from the known frame-1 pair:
        // world x 80 -> screen centre 639, and the measured slope is 3, giving
        // screen = 3 * world + 399. A 40 px tolerance covers classification.
        for (uint32_t frame = 2; frame < frame_count; frame++) {
            char label[32];
            std::snprintf(label, sizeof(label), "frame%u-shifted", frame);
            const uint32_t left = 20 + ((frame * 37) % 120);
            PixelStats shifted = renderFrame(frame, left, true, label);
            abortIfNeeded();
            result.red_pixels = shifted.red;
            result.white_pixels = shifted.white;
            result.black_pixels = shifted.black;
            logCheck(result, shifted.white > (shifted.total / 100), "%s white triangle=%u/%u", label, shifted.white, shifted.total);
            logCheck(result, (shifted.white > (shifted.total / 20)) && (shifted.white < (shifted.total / 6)),
                "%s full triangle visible=%u/%u", label, shifted.white, shifted.total);
            if (shifted.white > 0) {
                const uint32_t centerX = (shifted.whiteMinX + shifted.whiteMaxX) / 2;
                const uint32_t expectedX = (left * 3) + 399;
                const uint32_t dx = (centerX > expectedX) ? (centerX - expectedX) : (expectedX - centerX);
                logCheck(result, dx < 40, "%s follows deterministic content (centre=%u expected~%u)", label, centerX, expectedX);
            }
        }

        } // !textured

        result.frames_ok = (result.failures == 0);
        sssvnx_log("RESULT: %s checks=%u failures=%u", result.frames_ok ? "PASS" : "FAIL", result.checks, result.failures);

        watchdog.Stop();
        SetStage("teardown");
        RT64::SetRenderHooks(nullptr, nullptr, nullptr);
        readbackBuffer.reset();
        g_capture.buffer = nullptr;
        app->end();
        app.reset();

        g_capture.armed.store(false);
        std::free(g_rdram);
        g_rdram = nullptr;
        return result;
    }
}
