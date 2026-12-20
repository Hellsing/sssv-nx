#pragma once
#include <memory>
#include "ship/window/gui/Gui.h"

namespace Ship {
class MouseStateManager {
  public:
    void StartFrame() { ++frames; }
    int frames = 0;
};

class Window {
  public:
    virtual ~Window() = default;
    virtual std::shared_ptr<Gui> GetGui() = 0;
};
}

namespace Fast {
class Fast3dWindow : public Ship::Window {
  public:
    Fast3dWindow() : gui(std::make_shared<Ship::Gui>()), mouse(std::make_shared<Ship::MouseStateManager>()) {}
    std::shared_ptr<Ship::Gui> GetGui() override { return gui; }
    std::shared_ptr<Ship::MouseStateManager> GetMouseStateManager() { return mouse; }
    void HandleEvents() { ++handle_events; }
    bool IsRunning() const { return running; }
    void StartFrame() {}
    void RunGuiOnly() {}
    void EndFrame() {}

    std::shared_ptr<Ship::Gui> gui;
    std::shared_ptr<Ship::MouseStateManager> mouse;
    bool running = true;
    int handle_events = 0;
};
}
