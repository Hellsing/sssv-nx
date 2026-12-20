#pragma once
#include <memory>
#include <string>
#include <vector>
#include "GuiWindow.h"

namespace Ship {
class Gui {
  public:
    Gui() = default;
    void InitForTest();
    void AddGuiWindow(std::shared_ptr<GuiWindow> window);
    void RemoveGuiWindow(std::shared_ptr<GuiWindow> window);
    void RemoveGuiWindow(const std::string& name);
    void SetMenu(std::shared_ptr<GuiWindow> menu);
    std::shared_ptr<GuiWindow> GetMenu();
    bool GetMenuOrMenubarVisible();
    void SaveConsoleVariablesNextFrame();
    void StartDraw();
    void EndDraw();
    void BlockGamepadNavigation();
    void UnblockGamepadNavigation();
    bool GamepadNavigationEnabled();

    std::shared_ptr<GuiWindow> menu;
    std::vector<std::shared_ptr<GuiWindow>> windows;
    bool save_pending = false;
};
}
