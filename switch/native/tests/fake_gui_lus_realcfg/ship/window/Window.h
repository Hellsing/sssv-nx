#pragma once
#include <memory>
namespace Ship {
class Config;
class Gui;
class Window {
  public:
    virtual ~Window() = default;
    virtual std::shared_ptr<Gui> GetGui() = 0;
};
}  // namespace Ship
