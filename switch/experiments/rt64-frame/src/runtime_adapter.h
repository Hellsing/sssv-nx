// SSSVRecomp-NX 2026-12-11 (T05b) — Switch Runtime/RendererContext adapter.
//
// This adapts the pinned upstream RendererContext implementation
// (RecompFrontend/recompui/src/renderer/rt64_render_context.cpp) to Horizon.
// It deliberately omits RecompUI, CellenseresSDK, texture-pack and launcher
// integration: those are SSSV frontend concerns, not Runtime renderer contract.
//
// The adapter is owned and destroyed by the Runtime graphics thread in full
// dispatch, or by the fixture in adapter mode. It never owns RDRAM.

#pragma once

#include <cstdint>
#include <memory>

#include "ultramodern/renderer_context.hpp"

namespace RT64 {
    struct Application;
}

namespace sssvnx {
    struct RuntimeAdapterOptions {
        // Failure-path test: request an unsupported API and verify the adapter
        // reports invalid() and destroys without touching a device.
        bool forceUnsupportedApi = false;
    };

    class SwitchRT64Context final : public ultramodern::renderer::RendererContext {
        public:
            SwitchRT64Context(uint8_t *rdram, ultramodern::renderer::WindowHandle windowHandle,
                              bool developerMode, const RuntimeAdapterOptions &options);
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

            // T05b fixture accessors. They are only used by the synthetic
            // driver; the production Runtime path never calls them.
            RT64::Application *FixtureApplication();
            uint32_t FixtureCheckInterruptCalls() const;
            uint32_t FixtureTaskFailures() const;
            uint64_t FixtureCreationThreadId() const;

        private:
            std::unique_ptr<RT64::Application> app;
            uint8_t *rdram = nullptr;
            bool requestedUnsupportedApi = false;
            uint32_t fixtureTaskFailures = 0;
            uint64_t creationThreadId = 0;
    };
}
