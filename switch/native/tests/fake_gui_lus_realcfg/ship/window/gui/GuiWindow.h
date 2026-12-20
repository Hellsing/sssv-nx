#pragma once
#include <stdint.h>
#include <string>
#include <imgui.h>

namespace Ship {
class GuiWindow {
  public:
    GuiWindow(const std::string& consoleVariable, bool isVisible, const std::string& name,
              ImVec2 originalSize, uint32_t windowFlags)
        : mVisible(isVisible), mName(name), mCvar(consoleVariable) {
        (void)originalSize;
        (void)windowFlags;
    }
    virtual ~GuiWindow() = default;
    void Init() {
        if (mInitialized) return;
        mInitialized = true;
        InitElement();
    }
    void Update() { UpdateElement(); }
    virtual void Draw() {
        if (!IsVisible()) return;
        DrawElement();
    }
    bool IsVisible() const { return mVisible; }
    const std::string& GetName() const { return mName; }

  protected:
    virtual void SetVisibility(bool visible) { mVisible = visible; }
    virtual void InitElement() {}
    virtual void UpdateElement() {}
    virtual void DrawElement() {}
    bool mVisible = false;
    bool mInitialized = false;
    std::string mName;
    std::string mCvar;
};
}
