// SSSVRecomp-NX 2026-12-11 (T06c) - Switch ApplicationWindow implementation.
//
// Re-homed unchanged from the T05b experiment
// (switch/experiments/rt64-frame/src/switch_window.cpp) so the production
// target does not depend on switch/experiments/.
//
// The pinned RT64 window layer is SDL2. Horizon has no window manager, so this
// replaces the body of hle/rt64_application_window.cpp: the renderer owns the
// default NWindow, and Vulkan's VK_NN_vi_surface is the only display owner.
// No sentinel handles and no fake device state.

#include "hle/rt64_application_window.h"

#include <switch.h>

namespace RT64 {
    ApplicationWindow *ApplicationWindow::HookedApplicationWindow = nullptr;

    ApplicationWindow::ApplicationWindow() = default;

    ApplicationWindow::~ApplicationWindow() = default;

    void ApplicationWindow::setup(RenderWindow window, Listener *listener, uint32_t threadId) {
        (void)threadId;
        this->windowHandle = (window != nullptr) ? window : nwindowGetDefault();
        this->listener = listener;
        this->refreshRate = 60;
        this->fullScreen = true;
    }

    void ApplicationWindow::setup(const char *windowTitle, Listener *listener) {
        // The title overload is what Application::setup uses when the core has
        // no window handle. On Horizon the only meaningful handle is the
        // default NWindow, so install it explicitly.
        (void)windowTitle;
        setup(nwindowGetDefault(), listener, 0);
    }

    void ApplicationWindow::setFullScreen(bool newFullScreen) {
        fullScreen = newFullScreen;
    }

    void ApplicationWindow::makeResizable() {
        // A native NWindow is always full-screen on the VI surface.
    }

    void ApplicationWindow::detectRefreshRate() {
        // The VI surface is FIFO at the panel rate. T05b records 60 Hz as the
        // deterministic synthetic target; the hardware test logs the picked
        // swapchain format and rate separately.
        refreshRate = 60;
    }

    uint32_t ApplicationWindow::getRefreshRate() const {
        return refreshRate;
    }

    bool ApplicationWindow::detectWindowMoved() {
        return false;
    }

    void ApplicationWindow::sdlCheckFilterInstallation() {
        // No SDL event filter exists on Switch.
    }

    int ApplicationWindow::sdlEventFilter(void *userdata, SDL_Event *event) {
        (void)userdata;
        (void)event;
        return 0;
    }
}
