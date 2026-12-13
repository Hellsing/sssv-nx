// SSSVRecomp-NX 2026-12-11 (T06c) - Horizon RendererContext.
//
// Adapts the pinned upstream RendererContext implementation
// (RecompFrontend/recompui/src/renderer/rt64_render_context.cpp) to Horizon and
// to the native SSSV bootstrap. RecompUI, CellenseresSDK, the launcher, texture
// packs and the T05b fixture accessors are removed. The object is created and
// destroyed on the Runtime graphics thread and never owns RDRAM.
//
// Publication gate: the implementation is adapted from a repository with no
// root licence file. All commits stay local until the owner records a licence
// decision or this file is rewritten clean-room.

#pragma once

#include <cstdint>
#include <memory>

#include "ultramodern/renderer_context.hpp"

namespace RT64 {
    struct Application;
}

namespace plume {
    class RenderBuffer;
}

namespace sssvnx {
    // Diagnostic switch for the next control run: disable the frame-readback
    // buffer and hook entirely so memory pressure from that buffer is removed.
    void SetFrameReadbackEnabled(bool enabled);

    // Runtime patch 0005 control. Enabled is the reference-derived production
    // default; `--perf-screen-skip=off` selects the A/B baseline on the same
    // artifact. It only skips a redundant queued ScreenUpdateAction.
    void SetScreenUpdateSkipEnabled(bool enabled);

    // M04 controlled diagnostic. Default true (the production RT64 default).
    // `--perf-render-to-ram=off` selects the diagnostic that suppresses the
    // synchronous native framebuffer render/copy. It is not a production
    // configuration: the original title/transition/level-load paths read the
    // colour framebuffer from RDRAM.
    void SetRenderToRamEnabled(bool enabled);

    // M04 performance recovery III (2026-12-13). Single-pass candidate: keep
    // renderToRAM, keep the native framebuffer render, present the
    // guest-visible RDRAM framebuffer through RT64's existing viewRDRAM path
    // and disable the secondary full-scene render. Off by default; the mode is
    // fixed before the render threads start and is rejected for any
    // configuration that is not original-scale / no-MSAA / Original-refresh.
    void SetSinglePassEnabled(bool enabled);

    // RT64's desktop idle-work workaround (artificial GPU dispatches that keep
    // the GPU out of low power states). On by default, matching upstream.
    // `--perf-idle-work=off` removes those submissions on the one shared NVK
    // graphics queue.
    void SetIdleWorkEnabled(bool enabled);

    class SwitchRT64Context final : public ultramodern::renderer::RendererContext {
        public:
            SwitchRT64Context(uint8_t *rdram, ultramodern::renderer::WindowHandle windowHandle,
                              bool developerMode);
            ~SwitchRT64Context() override;

            bool valid() override;
            ultramodern::renderer::SetupResult get_setup_result() const override;
            ultramodern::renderer::GraphicsApi get_chosen_api() const override;

            bool update_config(const ultramodern::renderer::GraphicsConfig &old_config,
                               const ultramodern::renderer::GraphicsConfig &new_config) override;

            void enable_instant_present() override;
            void send_dl(const OSTask *task) override;
            void send_dummy_workload(uint32_t fb_address) override;
            void update_screen() override;
            void shutdown() override;
            uint32_t get_display_framerate() const override;
            float get_resolution_scale() const override;

            // Diagnostics only; the Runtime contract never calls these.
            uint32_t task_failures() const { return taskFailures; }

        private:
            std::unique_ptr<RT64::Application> app;
            std::unique_ptr<plume::RenderBuffer> captureBuffer;
            uint8_t *rdram = nullptr;
            uint32_t taskFailures = 0;
            uint32_t activeFallback = 0; // 0=None, 1=F3DEX, 2=S2D, 3=S2DEX
    };
}
