/*
 * Host ImGui execution harness for the real SSSV-NX configuration menu
 * (production sssv_gui.cpp) using the actual pinned ImGui library sources.
 *
 * Fake libultraship headers/classes provide only the platform seams (Context,
 * CVars, ControlDeck, Window/Gui); the menu windows, widgets, navigation and
 * persistence logic under test are the production code.
 *
 * Modes:
 *   (default)         functional suite (menu/navigation/modals/settings/startup)
 *   --layout          responsive layout matrix suite at current scaling profile
 *   --switch-scale    reproduce the SDK Switch initialization:
 *                       ImGui::GetStyle().ScaleAllSizes(2.0f);
 *                       io.FontGlobalScale = 2.0f;
 */
#include "ship/Context.h"
#include "ship/controller/controldeck/ControlDeck.h"
#include "ship/window/gui/Gui.h"
#include "fast/Fast3dWindow.h"
#include "sssv_gui.h"
#include "sssvnx_paths.h"
#include "sssvnx_mods.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

int g_checks = 0;
int g_failures = 0;
int g_pump_calls = 0;
bool g_switch_scale = false;
bool g_layout_suite = false;
float g_delta_time = 1.0f / 60.0f;

void Check(bool condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}

void CheckF(bool condition, const char* fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    Check(condition, buf);
}

Ship::Context g_context;
std::shared_ptr<Ship::ConsoleVariable> g_cvars;
std::shared_ptr<Fast::Fast3dWindow> g_window;
std::shared_ptr<LUS::ControlDeck> g_deck;
std::shared_ptr<Ship::Config> g_config;
uint64_t g_frame = 0;

void Tick() {
    ++g_frame;
    sssv_gui_tick();
}

void KeyDown(ImGuiKey key) {
    ImGui::GetIO().AddKeyEvent(key, true);
}
void KeyUp(ImGuiKey key) {
    ImGui::GetIO().AddKeyEvent(key, false);
}
void Tap(ImGuiKey key, int frames = 2) {
    KeyDown(key);
    Tick();
    KeyUp(key);
    for (int i = 1; i < frames; ++i) Tick();
}
void NeutralFrames(int n = 2) {
    for (int i = 0; i < n; ++i) Tick();
}
bool PopupOpen() {
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    return ctx != nullptr && ctx->OpenPopupStack.Size > 0;
}

void ResetCvars(bool with_defaults = true) {
    g_cvars->values.clear();
    if (with_defaults) {
        g_cvars->values["sssv.settings.version"] = 2;
        g_cvars->values["sssv.audio.master"] = 100;
        g_cvars->values["sssv.audio.music"] = 100;
        g_cvars->values["sssv.audio.sfx"] = 100;
        g_cvars->values["sssv.audio.muted"] = 0;
        g_cvars->values["sssv.graphics.showFps"] = 0;
        g_cvars->values["sssv.graphics.renderMode"] = 0;
        g_cvars->values["sssv.controls.deadzone"] = 20;
        g_cvars->values["sssv.interface.menuScale"] = 100;
        g_cvars->values["sssv.interface.menuOpacity"] = 92;
        g_cvars->values["sssv.interface.showDiagnostics"] = 0;
        g_cvars->values["sssv.gameData.rebuildNextStartup"] = 0;
        g_cvars->values["gControlNav"] = 1;
        g_cvars->values["gLowResMode"] = 0;
    }
    g_cvars->save_calls = 0;
}

/* ---- Geometry / draw-data inspection helpers ---- */

ImGuiWindow* ActiveWindowContaining(const char* needle) {
    ImGuiContext* g = ImGui::GetCurrentContext();
    if (g == nullptr) return nullptr;
    for (int i = 0; i < g->Windows.Size; ++i) {
        ImGuiWindow* w = g->Windows[i];
        if (w != nullptr && w->Active && std::strstr(w->Name, needle) != nullptr) return w;
    }
    return nullptr;
}

ImGuiWindow* ContentChildWindow() {
    return ActiveWindowContaining("/##content_");
}
ImGuiWindow* SidebarChildWindow() {
    return ActiveWindowContaining("/##sidebar_");
}
ImGuiWindow* MenuWindow() {
    return ImGui::FindWindowByName("SSSV Control Panel###sssv_menu");
}
ImGuiWindow* ModalWindow() {
    return ActiveWindowContaining("Confirm##sssv_confirm");
}

struct Bounds {
    bool valid = false;
    float minx = 0.0f, miny = 0.0f, maxx = 0.0f, maxy = 0.0f;
    float Width() const { return maxx - minx; }
    float Height() const { return maxy - miny; }
    float CenterX() const { return (minx + maxx) * 0.5f; }
    float CenterY() const { return (miny + maxy) * 0.5f; }
};

void Expand(Bounds& b, float x, float y) {
    if (!b.valid) {
        b.valid = true;
        b.minx = b.maxx = x;
        b.miny = b.maxy = y;
        return;
    }
    if (x < b.minx) b.minx = x;
    if (x > b.maxx) b.maxx = x;
    if (y < b.miny) b.miny = y;
    if (y > b.maxy) b.maxy = y;
}

std::vector<Bounds> FindColorClusters(ImDrawList* list, ImU32 color) {
    std::vector<Bounds> clusters;
    if (list == nullptr) return clusters;
    Bounds current;
    bool in_run = false;
    auto flush = [&]() {
        if (in_run && current.valid && current.Width() > 2.0f && current.Height() > 2.0f) {
            clusters.push_back(current);
        }
        current = Bounds{};
        in_run = false;
    };
    for (int v = 0; v < list->VtxBuffer.Size; ++v) {
        const ImDrawVert& vert = list->VtxBuffer.Data[v];
        if (vert.col == color) {
            in_run = true;
            Expand(current, vert.pos.x, vert.pos.y);
        } else {
            flush();
        }
    }
    flush();
    return clusters;
}

bool FocusMatchesButton(const Bounds& focus, const Bounds& button, float tol = 12.0f) {
    if (!focus.valid || !button.valid) return false;
    return std::fabs(focus.CenterX() - button.CenterX()) <= tol &&
           std::fabs(focus.CenterY() - button.CenterY()) <= tol &&
           std::fabs(focus.Width() - button.Width()) <= tol * 2.0f;
}

/* Inspect modal popup buttons via rendered draw data. Returns Cancel (left)
   and Confirm (right) rectangles and the focus outline rectangle. */
bool InspectModalRects(Bounds* cancel, Bounds* confirm, Bounds* focus) {
    ImDrawData* dd = ImGui::GetDrawData();
    if (dd == nullptr) return false;
    const ImU32 focus_color = IM_COL32(255, 205, 80, 255);
    const ImU32 button_color = ImGui::GetColorU32(ImGuiCol_Button);
    bool found = false;
    Bounds best_focus;
    std::vector<Bounds> best_clusters;
    for (int i = 0; i < dd->CmdListsCount; ++i) {
        ImDrawList* list = dd->CmdLists[i];
        if (list == nullptr) continue;
        Bounds fb;
        int fcount = 0;
        for (int v = 0; v < list->VtxBuffer.Size; ++v) {
            const ImDrawVert& vert = list->VtxBuffer.Data[v];
            if (vert.col == focus_color) {
                Expand(fb, vert.pos.x, vert.pos.y);
                ++fcount;
            }
        }
        if (fcount == 0 || !fb.valid) continue;
        std::vector<Bounds> clusters = FindColorClusters(list, button_color);
        /* The modal window has two buttons; the menu behind it may also have
           a focused-item outline in a different draw list. */
        if (clusters.size() < 2) continue;
        if (!found || clusters.size() > best_clusters.size()) {
            found = true;
            best_focus = fb;
            best_clusters = clusters;
        }
    }
    if (!found) return false;
    std::sort(best_clusters.begin(), best_clusters.end(),
              [](const Bounds& a, const Bounds& b) {
                  if (a.minx != b.minx) return a.minx < b.minx;
                  return a.miny < b.miny;
              });
    if (cancel != nullptr) *cancel = best_clusters.front();
    if (confirm != nullptr) *confirm = best_clusters.back();
    if (focus != nullptr) *focus = best_focus;
    return true;
}

/* ---- Layout checks ---- */

bool RectFitsDisplay(float x0, float y0, float x1, float y1, float dw, float dh) {
    return x0 >= -0.6f && y0 >= -0.6f && x1 <= dw + 0.6f && y1 <= dh + 0.6f;
}

void CheckMenuLayout(const char* tag) {
    const ImGuiIO& io = ImGui::GetIO();
    ImGuiWindow* menu = MenuWindow();
    ImGuiWindow* sidebar = SidebarChildWindow();
    ImGuiWindow* content = ContentChildWindow();
    CheckF(menu != nullptr && menu->Active, "%s: menu window active", tag);
    if (menu == nullptr || !menu->Active) return;
    CheckF(RectFitsDisplay(menu->Pos.x, menu->Pos.y, menu->Pos.x + menu->Size.x,
                           menu->Pos.y + menu->Size.y, io.DisplaySize.x, io.DisplaySize.y),
           "%s: menu inside display (pos %.1f,%.1f size %.1f,%.1f display %.0fx%.0f)", tag,
           menu->Pos.x, menu->Pos.y, menu->Size.x, menu->Size.y,
           io.DisplaySize.x, io.DisplaySize.y);
    CheckF(menu->ScrollMax.x <= 0.5f, "%s: menu horizontal ScrollMax %.1f", tag,
           menu->ScrollMax.x);
    CheckF(menu->ScrollMax.y <= 0.5f, "%s: menu vertical ScrollMax %.1f", tag,
           menu->ScrollMax.y);
    CheckF(sidebar != nullptr, "%s: sidebar child active", tag);
    if (sidebar != nullptr) {
        CheckF(sidebar->ScrollMax.x <= 0.5f, "%s: sidebar horizontal ScrollMax %.1f", tag,
               sidebar->ScrollMax.x);
        CheckF(sidebar->ContentSize.x <= sidebar->WorkRect.GetWidth() + 0.5f,
               "%s: sidebar content %.1f fits work %.1f", tag,
               sidebar->ContentSize.x, sidebar->WorkRect.GetWidth());
    }
    CheckF(content != nullptr, "%s: content child active", tag);
    if (content != nullptr) {
        CheckF(content->ScrollMax.x <= 0.5f, "%s: content horizontal ScrollMax %.1f", tag,
               content->ScrollMax.x);
        CheckF(content->ContentSize.x <= content->WorkRect.GetWidth() + 0.5f,
               "%s: content width %.1f fits work %.1f", tag,
               content->ContentSize.x, content->WorkRect.GetWidth());
    }
}

void CheckModalLayout(const char* tag) {
    const ImGuiIO& io = ImGui::GetIO();
    ImGuiWindow* modal = ModalWindow();
    CheckF(modal != nullptr, "%s: modal window active", tag);
    if (modal == nullptr) return;
    CheckF(RectFitsDisplay(modal->Pos.x, modal->Pos.y, modal->Pos.x + modal->Size.x,
                           modal->Pos.y + modal->Size.y, io.DisplaySize.x, io.DisplaySize.y),
           "%s: modal inside display (pos %.1f,%.1f size %.1f,%.1f)", tag,
           modal->Pos.x, modal->Pos.y, modal->Size.x, modal->Size.y);
    CheckF(modal->ScrollMax.x <= 0.5f, "%s: modal horizontal ScrollMax %.1f", tag,
           modal->ScrollMax.x);
    /* Sub-pixel auto-fit rounding (fractional scaled font/title height) is
       tolerated; the modal must not require vertical scrolling at these
       viewport sizes. */
    CheckF(modal->ScrollMax.y <= 1.0f, "%s: modal vertical ScrollMax %.1f", tag,
           modal->ScrollMax.y);
    CheckF(modal->ContentSize.x <= modal->WorkRect.GetWidth() + 0.5f,
           "%s: modal content %.1f fits work %.1f", tag,
           modal->ContentSize.x, modal->WorkRect.GetWidth());
    Bounds cancel, confirm, focus;
    bool rects = InspectModalRects(&cancel, &confirm, &focus);
    CheckF(rects, "%s: modal rendered rects found", tag);
    if (rects) {
        CheckF(cancel.minx < confirm.minx, "%s: Cancel left of Confirm", tag);
        CheckF(FocusMatchesButton(focus, cancel),
               "%s: initial focus outline on Cancel (focus %.1f,%.1f %.1fx%.1f cancel %.1f,%.1f %.1fx%.1f)",
               tag, focus.minx, focus.miny, focus.Width(), focus.Height(),
               cancel.minx, cancel.miny, cancel.Width(), cancel.Height());
        CheckF(RectFitsDisplay(cancel.minx, cancel.miny, cancel.maxx, cancel.maxy,
                               io.DisplaySize.x, io.DisplaySize.y),
               "%s: Cancel button inside display", tag);
        CheckF(RectFitsDisplay(confirm.minx, confirm.miny, confirm.maxx, confirm.maxy,
                               io.DisplaySize.x, io.DisplaySize.y),
               "%s: Confirm button inside display", tag);
        CheckF(cancel.minx >= modal->Pos.x - 0.6f && cancel.maxx <= modal->Pos.x + modal->Size.x + 0.6f &&
                   confirm.minx >= modal->Pos.x - 0.6f &&
                   confirm.maxx <= modal->Pos.x + modal->Size.x + 0.6f,
               "%s: modal buttons inside modal window", tag);
    }
}

/* ---- Test state setup helpers ---- */

void SetLongGameData() {
    sssv_gui_set_game_data(
        "sdmc:/switch/sssv-game/very long directory path with spaces and "
        "extended segments/My Arbitrary ROM Filename Without Extension "
        "(USA) (Rev 1.0) (Very Long Name).z64",
        "B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473",
        "z64", "sdmc:/switch/sssv-game/cache/sssv-assets.o2r", 2, 3479,
        3481, 4455667, 1748139, 1, 0, 0);
}

struct MenuDriver {
    int category = 0;
    bool visible = false;

    void Open() {
        if (!sssv_gui_menu_visible()) {
            sssv_gui_request_toggle();
            NeutralFrames(2);
        }
        visible = sssv_gui_menu_visible() != 0;
    }
    void Close() {
        if (sssv_gui_menu_visible()) {
            sssv_gui_request_toggle();
            NeutralFrames(2);
        }
        visible = sssv_gui_menu_visible() != 0;
    }
    void ToCategory(int target) {
        while (category != target) {
            Tap(ImGuiKey_GamepadDpadDown);
            category = (category + 1) % 8;
        }
        NeutralFrames(1);
    }
    void EnterContent() {
        Tap(ImGuiKey_GamepadDpadRight);
        NeutralFrames(1);
    }
    void BackToSidebar() {
        Tap(ImGuiKey_GamepadFaceRight);
        NeutralFrames(1);
    }
};

}  // namespace

/* ---- Fake libultraship/SSSV platform seams ---- */
namespace Ship {
int32_t ConsoleVariable::GetInteger(const char* name, int32_t defaultValue) {
    auto it = values.find(name != nullptr ? name : "");
    return it != values.end() ? it->second : defaultValue;
}
void ConsoleVariable::SetInteger(const char* name, int32_t value) {
    values[name != nullptr ? name : ""] = value;
}
void ConsoleVariable::RegisterInteger(const char* name, int32_t defaultValue) {
    if (values.find(name) == values.end()) values[name] = defaultValue;
}
void ConsoleVariable::Save() {
    ++save_calls;
}

Context* Context::GetRawInstance() { return &g_context; }
std::shared_ptr<ConsoleVariable> Context::GetConsoleVariables() { return g_cvars; }
std::shared_ptr<Fast::Fast3dWindow> Context::GetWindow() { return g_window; }
std::shared_ptr<LUS::ControlDeck> Context::GetControlDeck() { return g_deck; }
std::shared_ptr<Config> Context::GetConfig() { return g_config; }

void Gui::InitForTest() {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(1280.0f, 720.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    /* Non-null sentinels: production ssvv_gui_init must clear both so the
       runtime checks cannot pass tautologically. */
    io.IniFilename = "harness.ini";
    io.LogFilename = "harness.log";
    /* Factory order matches the SDK: add the default font (FontAwesome is
       merged on-device but has no layout effect on the text-only menu), then
       apply the Switch 2x style + font scaling conditionally. */
    io.Fonts->AddFontDefault();
    unsigned char* pixels = nullptr;
    int width = 0, height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    io.Fonts->SetTexID((ImTextureID)(intptr_t)1);
    if (g_switch_scale) {
        ImGui::GetStyle().ScaleAllSizes(2.0f);
        io.FontGlobalScale = 2.0f;
    }
}
void Gui::AddGuiWindow(std::shared_ptr<GuiWindow> window) {
    windows.push_back(window);
    window->Init();
}
void Gui::RemoveGuiWindow(std::shared_ptr<GuiWindow> window) {
    for (auto it = windows.begin(); it != windows.end(); ++it) {
        if (*it == window) {
            windows.erase(it);
            return;
        }
    }
}
void Gui::RemoveGuiWindow(const std::string& name) {
    for (auto it = windows.begin(); it != windows.end(); ++it) {
        if ((*it)->GetName() == name) {
            windows.erase(it);
            return;
        }
    }
}
void Gui::SetMenu(std::shared_ptr<GuiWindow> m) {
    menu = m;
    if (menu) menu->Init();
}
std::shared_ptr<GuiWindow> Gui::GetMenu() { return menu; }
bool Gui::GetMenuOrMenubarVisible() { return menu && menu->IsVisible(); }
void Gui::SaveConsoleVariablesNextFrame() { save_pending = true; }
void Gui::BlockGamepadNavigation() {
    ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NavEnableGamepad;
}
void Gui::UnblockGamepadNavigation() {
    if (GetMenuOrMenubarVisible())
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
}
bool Gui::GamepadNavigationEnabled() {
    return (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_NavEnableGamepad) != 0;
}
void Gui::StartDraw() {
    ImGuiIO& io = ImGui::GetIO();
    const bool navWanted = GetMenuOrMenubarVisible() ||
                           (ImGui::GetCurrentContext() != nullptr &&
                            ImGui::GetCurrentContext()->OpenPopupStack.Size > 0);
    if (navWanted) {
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    } else {
        io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableGamepad;
    }
    io.DeltaTime = g_delta_time;
    ImGui::NewFrame();
    if (menu) {
        menu->Update();
        menu->Draw();
    }
    for (auto& window : windows) {
        window->Update();
        window->Draw();
    }
}
void Gui::EndDraw() {
    ImGui::Render();
    if (save_pending) {
        if (g_cvars) g_cvars->Save();
        save_pending = false;
    }
}
}  // namespace Ship

extern "C" int sssv_native_input_preinit(void) { return 0; }
extern "C" void sssv_native_input_pump(void) { ++g_pump_calls; }

/* ---- Functional suite (existing checks + startup focus/modal/spatial) ---- */

static void RunFunctionalSuite() {
    g_cvars = std::make_shared<Ship::ConsoleVariable>();
    g_window = std::make_shared<Fast::Fast3dWindow>();
    g_deck = std::make_shared<LUS::ControlDeck>();
    g_config = std::make_shared<Ship::Config>();
    g_window->GetGui()->InitForTest();

    /* v1 -> v2 migration: unchanged Session 56 default deadzone 25 becomes 20,
       an explicit non-default value is preserved. */
    ResetCvars(false);
    g_cvars->values["sssv.settings.version"] = 1;
    g_cvars->values["sssv.controls.deadzone"] = 25;
    sssv_gui_apply_audio_settings();
    Check(g_cvars->GetInteger("sssv.settings.version", 0) == 2 &&
              g_cvars->GetInteger("sssv.controls.deadzone", 0) == 20 &&
              g_cvars->save_calls == 1,
          "v1 default deadzone 25 migrates to v2/SDK default 20 with one save");
    ResetCvars(false);
    g_cvars->values["sssv.settings.version"] = 1;
    g_cvars->values["sssv.controls.deadzone"] = 33;
    sssv_gui_apply_audio_settings();
    Check(g_cvars->GetInteger("sssv.settings.version", 0) == 2 &&
              g_cvars->GetInteger("sssv.controls.deadzone", 0) == 33,
          "v1 explicit deadzone value preserved across v2 migration");

    ResetCvars();
    g_deck->ports[0]->left->deadzone = 20;
    g_deck->ports[0]->right->deadzone = 20;
    Check(sssv_gui_init() == 0, "sssv_gui_init succeeds");
    Check(ImGui::GetIO().IniFilename == nullptr &&
              ImGui::GetIO().LogFilename == nullptr,
          "ImGui ini/log writes disabled to protect user filenames");
    sssv_gui_begin_gameplay();
    Check(sssv_gui_menu_visible() == 0,
          "menu is hidden by default after gameplay begins");
    Check(sssv_gui_game_input_allowed() == 1,
          "game input allowed after gameplay begins with menu hidden");
    NeutralFrames(3);
    Check(ImGui::FindWindowByName("SSSV Control Panel###sssv_menu") == nullptr,
          "hidden menu creates no ImGui window");
    Check(g_cvars->save_calls == 0,
          "no startup/repair save when config version/values are valid");

    /* Open via R3 handler; render at 1280x720; initial focus is sidebar. */
    Check(sssv_gui_request_toggle() == 1, "R3 toggle opens menu");
    Check(sssv_gui_menu_visible() == 1, "menu visible after toggle");
    Check(sssv_gui_game_input_allowed() == 0,
          "game input blocked while menu visible");
    Tick();
    ImGuiWindow* menu_window =
        ImGui::FindWindowByName("SSSV Control Panel###sssv_menu");
    Check(menu_window != nullptr, "menu window renders in actual ImGui frame");
    Check(menu_window->Size.x <= 1240.1f && menu_window->Size.x >= 640.0f &&
              menu_window->Size.y <= 680.1f && menu_window->Size.y >= 440.0f,
          "menu window fits 1280x720 viewport");
    Check(g_cvars->save_calls == 0, "no SD save during initial menu frame");

    /* Sidebar -> content with Right/A; D-pad adjusts Master slider. */
    Tap(ImGuiKey_GamepadDpadRight);
    Tap(ImGuiKey_GamepadDpadLeft); /* Master 100 -> 99 */
    NeutralFrames(1);
    Check(g_cvars->GetInteger("sssv.audio.master", 100) == 99,
          "sidebar-right then left adjusts Master volume in content");
    Check(g_cvars->save_calls == 1,
          "slider commit saves exactly once after key release");
    NeutralFrames(5);
    Check(g_cvars->save_calls == 1,
          "no per-frame SD writes while menu idle");

    /* Move down to Music slider and adjust it; focus remains in content. */
    Tap(ImGuiKey_GamepadDpadDown);
    Tap(ImGuiKey_GamepadDpadLeft);
    NeutralFrames(1);
    Check(g_cvars->GetInteger("sssv.audio.music", 100) == 99 &&
              g_cvars->GetInteger("sssv.audio.master", 100) == 99,
          "content down navigation selects Music and adjusts it");
    Check(g_cvars->save_calls == 2,
          "second slider commit saves once");

    /* B from content returns to sidebar; B from sidebar closes menu. */
    Tap(ImGuiKey_GamepadFaceRight);
    Check(sssv_gui_menu_visible() == 1,
          "B from content returns to sidebar without closing menu");
    Tap(ImGuiKey_GamepadFaceRight);
    Check(sssv_gui_menu_visible() == 0, "B from sidebar closes menu");

    /* Reopen, navigate sidebar AUDIO -> CONTROLS, adjust deadzone via SDK. */
    Check(sssv_gui_request_toggle() == 1, "reopen menu");
    Tick();
    Tap(ImGuiKey_GamepadDpadDown); /* GRAPHICS */
    Tap(ImGuiKey_GamepadDpadDown); /* CONTROLS */
    Tap(ImGuiKey_GamepadDpadRight); /* content index 0 deadzone slider */
    Tap(ImGuiKey_GamepadDpadLeft); /* deadzone 20 -> 19 */
    NeutralFrames(1);
    Check(g_cvars->GetInteger("sssv.controls.deadzone", 20) == 19,
          "CONTROLS deadzone slider adjusts cvar");
    bool all_sticks_19 = true;
    for (int i = 0; i < 4; ++i) {
        if (g_deck->ports[i]->left->GetDeadzonePercentage() != 19 ||
            g_deck->ports[i]->right->GetDeadzonePercentage() != 19) {
            all_sticks_19 = false;
        }
    }
    Check(all_sticks_19, "GUI deadzone updates all actual SDK stick objects");

    /* Confirmation dialog: default focus Cancel; A cancels; B cancels. */
    Tap(ImGuiKey_GamepadDpadDown); /* Restore control defaults button */
    Tap(ImGuiKey_GamepadFaceDown);
    Tick();
    Check(PopupOpen(), "confirmation dialog opens from Restore controls");
    Check(sssv_gui_game_input_allowed() == 0,
          "game input blocked while confirmation modal is open");
    /* Spatial modal verification: Cancel must be rendered on the left and
       focused initially; Right moves the outline to Confirm on the right. */
    {
        Bounds cancel, confirm, focus;
        bool rects = InspectModalRects(&cancel, &confirm, &focus);
        Check(rects, "modal button rectangles observable in rendered frame");
        if (rects) {
            Check(cancel.minx < confirm.minx,
                  "modal draws Cancel to the left of Confirm");
            Check(FocusMatchesButton(focus, cancel),
                  "modal initial focus outline matches rendered Cancel button");
        }
        Tap(ImGuiKey_GamepadDpadRight);
        Bounds cancel2, confirm2, focus2;
        bool rects2 = InspectModalRects(&cancel2, &confirm2, &focus2);
        Check(rects2 && FocusMatchesButton(focus2, confirm2),
              "D-pad Right moves focus outline to rendered Confirm button");
        Tap(ImGuiKey_GamepadDpadLeft);
        Bounds cancel3, confirm3, focus3;
        bool rects3 = InspectModalRects(&cancel3, &confirm3, &focus3);
        Check(rects3 && FocusMatchesButton(focus3, cancel3),
              "D-pad Left moves focus outline back to rendered Cancel button");
    }
    Tap(ImGuiKey_GamepadFaceDown);
    NeutralFrames(1);
    Check(!PopupOpen(), "A on default Cancel closes dialog");
    Check(g_cvars->GetInteger("sssv.controls.deadzone", 20) == 19 &&
              g_deck->ports[0]->left->GetDeadzonePercentage() == 19,
          "A on default Cancel does not restore controls");

    Tap(ImGuiKey_GamepadFaceDown);
    Tick();
    Check(PopupOpen(), "confirmation dialog reopens");
    Tap(ImGuiKey_GamepadFaceRight);
    NeutralFrames(1);
    Check(!PopupOpen() && sssv_gui_menu_visible() == 1,
          "B cancels dialog and keeps menu open");
    Check(g_cvars->GetInteger("sssv.controls.deadzone", 20) == 19,
          "B cancel leaves settings unchanged");

    /* Select Confirm with right and activate with A. */
    Tap(ImGuiKey_GamepadFaceDown);
    Tick();
    Check(PopupOpen(), "confirmation dialog reopens for accept");
    Tap(ImGuiKey_GamepadDpadRight);
    Tap(ImGuiKey_GamepadFaceDown);
    NeutralFrames(1);
    Check(!PopupOpen(), "A on focused Confirm closes dialog");
    Check(g_cvars->GetInteger("sssv.controls.deadzone", 20) == 20 &&
              g_deck->ports[0]->left->GetDeadzonePercentage() == 20,
          "confirmed Restore controls resets deadzone to SDK default 20");

    /* Pending dialog cancelled safely by R3 while closing the menu. */
    Tap(ImGuiKey_GamepadFaceDown);
    Tick();
    Check(PopupOpen(), "confirmation dialog opens before R3 dismissal");
    g_cvars->values["sssv.audio.master"] = 30;
    Check(sssv_gui_request_toggle() == 0, "R3 closes visible menu");
    Check(sssv_gui_menu_visible() == 0,
          "R3 closes menu even with pending confirmation");
    NeutralFrames(2);
    Check(!PopupOpen(),
          "R3 pending confirmation is cancelled/closed without accept");
    Check(g_cvars->GetInteger("sssv.audio.master", 100) == 30,
          "R3 cancelled confirmation without accepting restore defaults");

    /* SETTINGS restore-all accepted path. */
    Check(sssv_gui_request_toggle() == 1, "reopen menu for settings restore");
    Tick();
    /* Category is CONTROLS (2); navigate down 4 to SETTINGS (6). */
    for (int i = 0; i < 4; ++i) Tap(ImGuiKey_GamepadDpadDown);
    Tap(ImGuiKey_GamepadDpadRight);
    Tap(ImGuiKey_GamepadFaceDown);
    Tick();
    Check(PopupOpen(), "Restore all confirmation opens");
    Tap(ImGuiKey_GamepadDpadRight); /* focus Confirm */
    Tap(ImGuiKey_GamepadFaceDown);
    NeutralFrames(1);
    Check(!PopupOpen(), "Restore all confirmation accepted/closed");
    Check(g_cvars->GetInteger("sssv.audio.master", 100) == 100 &&
              g_cvars->GetInteger("sssv.controls.deadzone", 20) == 20 &&
              g_cvars->GetInteger("sssv.audio.music", 100) == 100,
          "Restore all defaults confirmed");

    /* Render every category with long game-data text at multiple scales. */
    SetLongGameData();
    /* Restore-all put focus back on sidebar AUDIO. */
    for (int cat = 0; cat < 8; ++cat) {
        if (cat > 0) Tap(ImGuiKey_GamepadDpadDown);
        if (cat != 5) {
            Tap(ImGuiKey_GamepadDpadRight);
            Tap(ImGuiKey_GamepadFaceRight); /* back to sidebar */
        }
        Tick();
        Check(sssv_gui_menu_visible() == 1,
              "every category renders without closing menu");
    }
    /* MODS: every option cycles through bounded choices, saves once per
       change, updates the validated snapshot, and the HUD indicator appears
       only while fast forward is active. State after the category tour:
       menu open on MODS (7), focus in sidebar. */
    {
        Tap(ImGuiKey_GamepadDpadRight); /* enter MODS content item 0 */
        NeutralFrames(1);
        Check(g_cvars->GetInteger("sssv.mods.titleScreenButtons", -1) ==
                  SSSV_MODS_DEFAULT_TITLE_BUTTONS &&
                  g_cvars->GetInteger("sssv.mods.skipStartup", -1) ==
                      SSSV_MODS_DEFAULT_SKIP_STARTUP &&
                  g_cvars->GetInteger("sssv.mods.animalDetail", -1) ==
                      SSSV_MODS_DEFAULT_ANIMAL_DETAIL &&
                  g_cvars->GetInteger("sssv.mods.fastForward", -1) ==
                      SSSV_MODS_DEFAULT_FAST_FORWARD_CHOICE &&
                  g_cvars->GetInteger("sssv.mods.fastForwardMode", -1) ==
                      SSSV_MODS_DEFAULT_FAST_FORWARD_MODE &&
                  g_cvars->GetInteger("sssv.mods.fastForwardBinding", -1) ==
                      SSSV_MODS_DEFAULT_FAST_FORWARD_BINDING &&
                  g_cvars->GetInteger("sssv.mods.hdWorld", -1) == SSSV_MODS_DEFAULT_HD &&
                  g_cvars->GetInteger("sssv.mods.hdInterface", -1) ==
                      SSSV_MODS_DEFAULT_HD &&
                  g_cvars->GetInteger("sssv.mods.hdText", -1) == SSSV_MODS_DEFAULT_HD,
              "MODS menu fresh defaults are the enhanced enabled set");
        Tap(ImGuiKey_GamepadDpadRight); /* title 1 -> 0 */
        Tap(ImGuiKey_GamepadDpadDown);  /* skip startup */
        Tap(ImGuiKey_GamepadDpadRight); /* skip 2 -> 0 */
        Tap(ImGuiKey_GamepadDpadDown);  /* animal detail */
        Tap(ImGuiKey_GamepadDpadRight); /* detail 1 -> 0 */
        Tap(ImGuiKey_GamepadDpadDown);  /* fast forward */
        Tap(ImGuiKey_GamepadDpadRight); /* 2x -> 4x */
        Tap(ImGuiKey_GamepadDpadDown);  /* activation */
        Tap(ImGuiKey_GamepadDpadRight); /* Toggle -> Hold */
        NeutralFrames(1);
        Check(g_cvars->GetInteger("sssv.mods.titleScreenButtons", -1) == 0 &&
                  g_cvars->GetInteger("sssv.mods.skipStartup", -1) == 0 &&
                  g_cvars->GetInteger("sssv.mods.animalDetail", -1) == 0 &&
                  g_cvars->GetInteger("sssv.mods.fastForward", -1) == 2 &&
                  g_cvars->GetInteger("sssv.mods.fastForwardMode", -1) == 0,
              "MODS menu cycles legacy options to alternate bounded values");
        Tap(ImGuiKey_GamepadDpadLeft); /* Hold -> Toggle */
        NeutralFrames(1);
        Check(g_cvars->GetInteger("sssv.mods.fastForwardMode", -1) == 1,
              "MODS activation cycles back to Toggle");
        Tap(ImGuiKey_GamepadDpadDown);  /* shortcut */
        Tap(ImGuiKey_GamepadDpadRight); /* Minus -> Unbound (clearable) */
        NeutralFrames(1);
        Check(g_cvars->GetInteger("sssv.mods.fastForwardBinding", -1) == 0,
              "MODS shortcut can be cleared back to Unbound");
        Tap(ImGuiKey_GamepadDpadRight); /* bind Minus again */
        NeutralFrames(1);
        Check(g_cvars->GetInteger("sssv.mods.fastForwardBinding", -1) == 1,
              "MODS shortcut binds Minus again");
        Tap(ImGuiKey_GamepadDpadDown);  /* HD world textures */
        Tap(ImGuiKey_GamepadDpadRight); /* On -> Off */
        Tap(ImGuiKey_GamepadDpadDown);  /* HD HUD, menu & title */
        Tap(ImGuiKey_GamepadDpadRight); /* On -> Off */
        Tap(ImGuiKey_GamepadDpadDown);  /* HD text */
        Tap(ImGuiKey_GamepadDpadRight); /* On -> Off */
        NeutralFrames(1);
        Check(g_cvars->GetInteger("sssv.mods.hdWorld", -1) == 0 &&
                  g_cvars->GetInteger("sssv.mods.hdInterface", -1) == 0 &&
                  g_cvars->GetInteger("sssv.mods.hdText", -1) == 0,
              "MODS HD rows default On and toggle Off");
        Tap(ImGuiKey_GamepadDpadLeft);  /* HD text Off -> On */
        Tap(ImGuiKey_GamepadDpadUp);    /* HD HUD, menu & title */
        Tap(ImGuiKey_GamepadDpadLeft);  /* Off -> On */
        Tap(ImGuiKey_GamepadDpadUp);    /* HD world */
        Tap(ImGuiKey_GamepadDpadLeft);  /* Off -> On */
        NeutralFrames(1);
        Check(g_cvars->GetInteger("sssv.mods.hdWorld", -1) == 1 &&
                  g_cvars->GetInteger("sssv.mods.hdInterface", -1) == 1 &&
                  g_cvars->GetInteger("sssv.mods.hdText", -1) == 1,
              "MODS HD rows toggle back On");
        {
            SssvModsSnapshot snap{};
            sssv_native_mods_get_snapshot(&snap);
            Check(snap.title_buttons == SSSV_MODS_TITLE_PLUS_ONLY &&
                      snap.startup_skip == SSSV_MODS_SKIP_ORIGINAL &&
                      snap.animal_detail == SSSV_MODS_DETAIL_ORIGINAL &&
                      snap.fast_forward_rate == SSSV_MODS_FF_4X &&
                      snap.fast_forward_mode == SSSV_MODS_FF_MODE_TOGGLE &&
                      snap.fast_forward_binding == SSSV_MODS_FF_BIND_MINUS &&
                      snap.hd_world == SSSV_MODS_HD_ON &&
                      snap.hd_interface == SSSV_MODS_HD_ON &&
                      snap.hd_text == SSSV_MODS_HD_ON,
                  "MODS menu publishes validated nine-option snapshot to native boundary");
        }
        /* A discrete MODS choice must act on the initial Right press only.
           If a frame stalls long enough (for example the first HD texture
           load) while Right is still held, ImGui's repeat flag must not
           toggle the binary choice back to its previous value. */
        Tap(ImGuiKey_GamepadDpadDown); /* HD world -> HD HUD, menu & title */
        NeutralFrames(1);
        Check(g_cvars->GetInteger("sssv.mods.hdInterface", -1) == 1,
              "MODS choice test starts with HD interface On");
        KeyDown(ImGuiKey_GamepadDpadRight);
        Tick(); /* initial press: On -> Off once */
        Check(g_cvars->GetInteger("sssv.mods.hdInterface", -1) == 0,
              "MODS choice initial Right press toggles once");
        g_delta_time = 0.5f;
        Tick(); /* long stalled frame, Right still held: must not repeat */
        g_delta_time = 1.0f / 60.0f;
        KeyUp(ImGuiKey_GamepadDpadRight);
        NeutralFrames(2);
        Check(g_cvars->GetInteger("sssv.mods.hdInterface", -1) == 0,
              "MODS choice ignores Right key repeat across a long frame");
        Tap(ImGuiKey_GamepadDpadRight); /* new edge: Off -> On */
        NeutralFrames(1);
        Check(g_cvars->GetInteger("sssv.mods.hdInterface", -1) == 1,
              "MODS choice second Right edge toggles back On");
        /* Activate toggle-mode fast forward via the bound shortcut edge.
           Rebinding requires a neutral frame before the edge can fire. */
        sssv_native_mods_fast_forward_input(0, 0);
        sssv_native_mods_fast_forward_input(1, 0);
        NeutralFrames(1);
        ImGuiWindow* ff_window = ImGui::FindWindowByName("SSSV FF");
        Check(sssv_native_mods_fast_forward_speed() == 4 &&
                  ff_window != nullptr && ff_window->Active,
              "active fast forward shows the small HUD indicator");
        sssv_native_mods_fast_forward_input(0, 1);
        NeutralFrames(1);
        ff_window = ImGui::FindWindowByName("SSSV FF");
        Check(sssv_native_mods_fast_forward_speed() == 1 &&
                  (ff_window == nullptr || !ff_window->Active),
              "inactive fast forward hides the HUD indicator");
        Tap(ImGuiKey_GamepadFaceRight); /* content -> sidebar */
        NeutralFrames(1);
    }
    /* Additional confirmation coverage through real ImGui execution:
       Restore audio defaults, Rebuild archive (with held-open guard), and
       Restore all cancellation.  State at this point: menu open, category
       MODS (7), focus in sidebar. */
    {
        /* -> AUDIO (0) */
        Tap(ImGuiKey_GamepadDpadDown);
        g_cvars->values["sssv.audio.master"] = 35;
        g_cvars->values["sssv.audio.music"] = 45;
        g_cvars->values["sssv.audio.sfx"] = 55;
        g_cvars->values["sssv.audio.muted"] = 1;
        g_cvars->save_calls = 0;
        Tap(ImGuiKey_GamepadDpadRight); /* content item 0 Master */
        NeutralFrames(1);
        for (int i = 0; i < 4; ++i) Tap(ImGuiKey_GamepadDpadDown);
        NeutralFrames(1);
        Tap(ImGuiKey_GamepadFaceDown); /* open Restore audio defaults dialog */
        Tick();
        Check(PopupOpen(), "Restore audio defaults confirmation opens");
        {
            Bounds cancel, confirm, focus;
            bool rects = InspectModalRects(&cancel, &confirm, &focus);
            Check(rects && cancel.minx < confirm.minx &&
                      FocusMatchesButton(focus, cancel),
                  "audio confirmation: Cancel left and focused");
        }
        Tap(ImGuiKey_GamepadFaceRight); /* B cancel */
        NeutralFrames(1);
        Check(!PopupOpen() && g_cvars->GetInteger("sssv.audio.master", 0) == 35 &&
                  g_cvars->GetInteger("sssv.audio.muted", 0) == 1,
              "B cancels Restore audio defaults without changing settings");
        Tap(ImGuiKey_GamepadFaceDown);
        Tick();
        Check(PopupOpen(), "audio confirmation reopens");
        Tap(ImGuiKey_GamepadDpadRight);
        Tap(ImGuiKey_GamepadFaceDown);
        NeutralFrames(1);
        Check(!PopupOpen() && g_cvars->GetInteger("sssv.audio.master", 0) == 100 &&
                  g_cvars->GetInteger("sssv.audio.music", 0) == 100 &&
                  g_cvars->GetInteger("sssv.audio.sfx", 0) == 100 &&
                  g_cvars->GetInteger("sssv.audio.muted", 0) == 0,
              "confirmed Restore audio defaults resets master/music/SFX/mute");
        Check(g_cvars->save_calls >= 1, "audio defaults confirmation saves once");
        Tap(ImGuiKey_GamepadFaceRight); /* content -> sidebar */
        NeutralFrames(1);

        /* Rebuild archive confirmation from GAME DATA (category 4). */
        for (int i = 0; i < 4; ++i) Tap(ImGuiKey_GamepadDpadDown);
        NeutralFrames(1);
        Tap(ImGuiKey_GamepadDpadRight); /* content item 0 rebuild button */
        NeutralFrames(1);
        KeyDown(ImGuiKey_GamepadFaceDown);
        Tick(); /* opens dialog; keep A held */
        Check(PopupOpen(), "Rebuild archive confirmation opens");
        NeutralFrames(4);
        Check(PopupOpen() &&
                  g_cvars->GetInteger("sssv.gameData.rebuildNextStartup", 0) == 0,
              "held A that opened Rebuild dialog never auto-accepts it");
        KeyUp(ImGuiKey_GamepadFaceDown);
        NeutralFrames(2);
        Check(PopupOpen() &&
                  g_cvars->GetInteger("sssv.gameData.rebuildNextStartup", 0) == 0,
              "releasing held A does not accept Rebuild dialog");
        {
            Bounds cancel, confirm, focus;
            bool rects = InspectModalRects(&cancel, &confirm, &focus);
            Check(rects && cancel.minx < confirm.minx &&
                      FocusMatchesButton(focus, cancel),
                  "rebuild confirmation: Cancel left and focused");
        }
        Tap(ImGuiKey_GamepadFaceRight); /* B cancel */
        NeutralFrames(1);
        Check(!PopupOpen() &&
                  g_cvars->GetInteger("sssv.gameData.rebuildNextStartup", 0) == 0,
              "B cancels Rebuild archive without scheduling");
        Tap(ImGuiKey_GamepadFaceDown);
        Tick();
        Check(PopupOpen(), "Rebuild confirmation reopens");
        Tap(ImGuiKey_GamepadDpadRight); /* focus Confirm */
        Tap(ImGuiKey_GamepadFaceDown);
        NeutralFrames(1);
        Check(!PopupOpen() &&
                  g_cvars->GetInteger("sssv.gameData.rebuildNextStartup", 0) == 1,
              "confirmed Rebuild archive schedules next-startup rebuild");
        g_cvars->values["sssv.gameData.rebuildNextStartup"] = 0;
        g_cvars->save_calls = 0;
        Tap(ImGuiKey_GamepadFaceRight); /* content -> sidebar */
        NeutralFrames(1);

        /* Restore all settings: B cancel leaves values; confirm also clears a
           pending rebuild request. */
        for (int i = 0; i < 2; ++i) Tap(ImGuiKey_GamepadDpadDown); /* -> 6 */
        NeutralFrames(1);
        g_cvars->values["sssv.audio.master"] = 42;
        g_cvars->values["sssv.gameData.rebuildNextStartup"] = 1;
        Tap(ImGuiKey_GamepadDpadRight);
        NeutralFrames(1);
        Tap(ImGuiKey_GamepadFaceDown);
        Tick();
        Check(PopupOpen(), "Restore all confirmation opens for cancel test");
        Tap(ImGuiKey_GamepadFaceRight);
        NeutralFrames(1);
        Check(!PopupOpen() && g_cvars->GetInteger("sssv.audio.master", 0) == 42 &&
                  g_cvars->GetInteger("sssv.gameData.rebuildNextStartup", 0) == 1,
              "B cancels Restore all without changing settings");
        Tap(ImGuiKey_GamepadFaceDown);
        Tick();
        Tap(ImGuiKey_GamepadDpadRight);
        Tap(ImGuiKey_GamepadFaceDown);
        NeutralFrames(1);
        Check(!PopupOpen() && g_cvars->GetInteger("sssv.audio.master", 0) == 100 &&
                  g_cvars->GetInteger("sssv.gameData.rebuildNextStartup", 0) == 0 &&
                  g_cvars->GetInteger("sssv.mods.titleScreenButtons", -1) ==
                      SSSV_MODS_DEFAULT_TITLE_BUTTONS &&
                  g_cvars->GetInteger("sssv.mods.skipStartup", -1) ==
                      SSSV_MODS_DEFAULT_SKIP_STARTUP &&
                  g_cvars->GetInteger("sssv.mods.animalDetail", -1) ==
                      SSSV_MODS_DEFAULT_ANIMAL_DETAIL &&
                  g_cvars->GetInteger("sssv.mods.fastForward", -1) ==
                      SSSV_MODS_DEFAULT_FAST_FORWARD_CHOICE &&
                  g_cvars->GetInteger("sssv.mods.fastForwardMode", -1) ==
                      SSSV_MODS_DEFAULT_FAST_FORWARD_MODE &&
                  g_cvars->GetInteger("sssv.mods.fastForwardBinding", -1) ==
                      SSSV_MODS_DEFAULT_FAST_FORWARD_BINDING &&
                  g_cvars->GetInteger("sssv.mods.hdWorld", -1) == SSSV_MODS_DEFAULT_HD &&
                  g_cvars->GetInteger("sssv.mods.hdInterface", -1) ==
                      SSSV_MODS_DEFAULT_HD &&
                  g_cvars->GetInteger("sssv.mods.hdText", -1) == SSSV_MODS_DEFAULT_HD,
              "confirmed Restore all resets enhanced defaults and clears pending rebuild");
    }

    /* Long ROM path / hash scroll or wrap must not break layout. */
    g_cvars->values["sssv.graphics.showFps"] = 1;
    g_cvars->values["sssv.interface.menuScale"] = 75;
    g_cvars->values["sssv.interface.menuOpacity"] = 50;
    NeutralFrames(2);
    Check(sssv_gui_menu_visible() == 1,
          "menu renders at 75% scale / 50% opacity");
    menu_window = ImGui::FindWindowByName("SSSV Control Panel###sssv_menu");
    Check(menu_window->Size.x <= 1240.1f && menu_window->Size.y <= 680.1f,
          "75% menu fits viewport");
    g_cvars->values["sssv.interface.menuScale"] = 150;
    g_cvars->values["sssv.interface.menuOpacity"] = 100;
    NeutralFrames(2);
    menu_window = ImGui::FindWindowByName("SSSV Control Panel###sssv_menu");
    Check(menu_window != nullptr && menu_window->Size.x <= 1240.1f &&
              menu_window->Size.y <= 680.1f,
          "150% menu fits viewport without overflow");

    /* Docked 1920x1080 and handheld-ish 768x1024 presentation. */
    ImGui::GetIO().DisplaySize = ImVec2(1920.0f, 1080.0f);
    NeutralFrames(2);
    menu_window = ImGui::FindWindowByName("SSSV Control Panel###sssv_menu");
    Check(menu_window != nullptr && menu_window->Size.x <= 1880.1f &&
              menu_window->Size.y <= 1040.1f,
          "docked 1920x1080 menu fits viewport");
    ImGui::GetIO().DisplaySize = ImVec2(768.0f, 1024.0f);
    NeutralFrames(2);
    menu_window = ImGui::FindWindowByName("SSSV Control Panel###sssv_menu");
    Check(menu_window != nullptr && menu_window->Size.x <= 728.1f &&
              menu_window->Size.y <= 984.1f,
          "768x1024 menu fits viewport");
    ImGui::GetIO().DisplaySize = ImVec2(1280.0f, 720.0f);
    NeutralFrames(2);

    /* R3 closes menu and startup/persistence apply uses actual SDK sticks. */
    if (sssv_gui_menu_visible()) {
        sssv_gui_request_toggle();
        NeutralFrames(2);
    }
    Check(sssv_gui_menu_visible() == 0, "menu hidden after final R3 close");
    g_cvars->values["sssv.controls.deadzone"] = 32;
    g_cvars->save_calls = 0;
    sssv_gui_apply_audio_settings();
    for (int i = 0; i < 4; ++i) {
        Check(g_deck->ports[i]->left->GetDeadzonePercentage() == 32 &&
                  g_deck->ports[i]->right->GetDeadzonePercentage() == 32,
              "persisted deadzone applied to all SDK stick objects");
    }
    Check(g_cvars->save_calls == 0,
          "applying deadzone on startup/audio init does not write SD");

    /* Dirty slider persisted exactly once on shutdown (menu close/shutdown
       path): hold the adjust key so the per-frame release guard does not save
       first, then shut down while still dirty. */
    Check(sssv_gui_request_toggle() == 1, "reopen menu for shutdown persistence");
    Tick();
    /* Restore-all returned focus to sidebar AUDIO (0); navigate to CONTROLS. */
    Tap(ImGuiKey_GamepadDpadDown);
    Tap(ImGuiKey_GamepadDpadDown);
    Tap(ImGuiKey_GamepadDpadRight);
    Tap(ImGuiKey_GamepadDpadRight); /* deadzone 32 -> 33, saved on release */
    NeutralFrames(1);
    Check(g_cvars->GetInteger("sssv.controls.deadzone", 20) == 33,
          "deadzone slider increments with right key");
    const int saves_before_dirty = g_cvars->save_calls;
    KeyDown(ImGuiKey_GamepadDpadRight);
    Tick(); /* deadzone 33 -> 34 while held: dirty but not saved yet */
    Check(g_cvars->GetInteger("sssv.controls.deadzone", 20) == 34,
          "held right key increments deadzone while menu is open");
    Check(g_cvars->save_calls == saves_before_dirty,
          "held adjust key does not trigger per-frame SD save");
    const int saves_before_shutdown = g_cvars->save_calls;
    sssv_gui_shutdown();
    Check(g_cvars->save_calls == saves_before_shutdown + 1,
          "dirty state saves exactly once on shutdown");
    KeyUp(ImGuiKey_GamepadDpadRight);
    Check(g_cvars->GetInteger("sssv.controls.deadzone", 20) == 34,
          "configuration values persist across shutdown/relaunch state");

    /* Re-init and render startup progress / no-ROM / error screens. */
    NeutralFrames(1); /* shutdown release tick */
    ImGui::GetIO().IniFilename = "harness-reinit.ini";
    ImGui::GetIO().LogFilename = "harness-reinit.log";
    Check(sssv_gui_init() == 0, "sssv_gui_init succeeds after shutdown");
    Check(ImGui::GetIO().IniFilename == nullptr &&
              ImGui::GetIO().LogFilename == nullptr,
          "re-init keeps ImGui ini/log writes disabled");
    sssv_gui_show_progress("verify", 1, 4, "1/4 entries");
    NeutralFrames(1);
    Check(sssv_gui_menu_visible() == 1 &&
              ImGui::FindWindowByName("SSSV startup progress") != nullptr,
          "startup progress screen renders");
    Check(ImGui::FindWindowByName("SSSV startup progress")->ScrollMax.x <= 0.5f,
          "startup progress screen has no horizontal overflow");
    sssv_gui_show_no_rom("ROM verification failed: missing");
    NeutralFrames(1);
    Check(ImGui::FindWindowByName("SSSV startup notice") != nullptr &&
              sssv_gui_startup_action() == 0,
          "no-ROM startup notice renders with no action selected");

    /* Startup dialog initial focus: with neutral frames already rendered, the
       very first A/GamepadFaceDown press must activate the primary action
       (Rescan) and the nav cursor must be visible without directional input. */
    {
        NeutralFrames(5);
        ImGuiContext* ctx = ImGui::GetCurrentContext();
        Check(ctx != nullptr && ctx->NavCursorVisible,
              "startup notice nav cursor visible before first input");
        KeyDown(ImGuiKey_GamepadFaceDown);
        Tick();
        KeyUp(ImGuiKey_GamepadFaceDown);
        NeutralFrames(1);
        Check(sssv_gui_startup_action() == 1,
              "first A press on no-ROM screen activates Rescan (action 1)");
        sssv_gui_clear_startup_action();
        NeutralFrames(1);
        Check(sssv_gui_startup_action() == 0, "startup action cleared");
    }

    /* Archive-error screen shares the same immediate Retry focus. */
    sssv_gui_show_error("asset archive could not be prepared");
    sssv_gui_clear_startup_action();
    NeutralFrames(5);
    {
        ImGuiContext* ctx = ImGui::GetCurrentContext();
        Check(ctx != nullptr && ctx->NavCursorVisible,
              "error screen nav cursor visible before first input");
        KeyDown(ImGuiKey_GamepadFaceDown);
        Tick();
        KeyUp(ImGuiKey_GamepadFaceDown);
        NeutralFrames(1);
        Check(sssv_gui_startup_action() == 1,
              "first A press on error screen activates Retry (action 1)");
        sssv_gui_clear_startup_action();
    }

    /* Exit remains accessible from both startup choice screens. */
    {
        sssv_gui_show_no_rom("ROM verification failed: missing");
        sssv_gui_clear_startup_action();
        NeutralFrames(4);
        Tap(ImGuiKey_GamepadDpadRight);
        CheckF(ImGui::GetCurrentContext()->NavCursorVisible,
               "no-ROM right navigation keeps cursor visible");
        KeyDown(ImGuiKey_GamepadFaceDown);
        Tick();
        KeyUp(ImGuiKey_GamepadFaceDown);
        NeutralFrames(1);
        Check(sssv_gui_startup_action() == 2,
              "no-ROM Exit reachable with Right + A (action 2)");
        sssv_gui_clear_startup_action();

        sssv_gui_show_error("asset failure");
        sssv_gui_clear_startup_action();
        NeutralFrames(4);
        Tap(ImGuiKey_GamepadDpadRight);
        KeyDown(ImGuiKey_GamepadFaceDown);
        Tick();
        KeyUp(ImGuiKey_GamepadFaceDown);
        NeutralFrames(1);
        Check(sssv_gui_startup_action() == 2,
              "error Exit reachable with Right + A (action 2)");
        sssv_gui_clear_startup_action();
    }

    /* Held input across a screen transition must not activate an action, and
       a held press must not activate repeatedly after the action is cleared. */
    {
        sssv_gui_show_progress("verify", 0, 1, "checking");
        sssv_gui_clear_startup_action();
        NeutralFrames(1);
        KeyDown(ImGuiKey_GamepadFaceDown);
        Tick();
        sssv_gui_show_no_rom("ROM verification failed: missing");
        sssv_gui_clear_startup_action();
        NeutralFrames(4);
        Check(sssv_gui_startup_action() == 0,
              "held A across progress->no-ROM transition does not activate");
        KeyUp(ImGuiKey_GamepadFaceDown);
        NeutralFrames(2);
        Check(sssv_gui_startup_action() == 0,
              "releasing held A after transition does not activate");
        KeyDown(ImGuiKey_GamepadFaceDown);
        Tick();
        KeyUp(ImGuiKey_GamepadFaceDown);
        NeutralFrames(1);
        Check(sssv_gui_startup_action() == 1,
              "fresh A press after held-input transition activates Rescan");
        sssv_gui_clear_startup_action();
        NeutralFrames(2);
        Check(sssv_gui_startup_action() == 0,
              "cleared startup action stays clear after neutral frames");

        /* Held press: single activation, no repeat while held. */
        KeyDown(ImGuiKey_GamepadFaceDown);
        Tick();
        KeyUp(ImGuiKey_GamepadFaceDown);
        NeutralFrames(1);
        Check(sssv_gui_startup_action() == 1,
              "held press activates once");
        sssv_gui_clear_startup_action();
        NeutralFrames(3);
        Check(sssv_gui_startup_action() == 0,
              "cleared action does not re-trigger without a new press");
    }

    /* Startup dialog layout at Switch-equivalent / host scaling. */
    {
        const ImVec2 sizes[] = { ImVec2(1280.0f, 720.0f), ImVec2(1920.0f, 1080.0f),
                                 ImVec2(854.0f, 480.0f) };
        for (const ImVec2& sz : sizes) {
            ImGui::GetIO().DisplaySize = sz;
            sssv_gui_show_no_rom("ROM verification failed: missing");
            NeutralFrames(3);
            ImGuiWindow* notice = ActiveWindowContaining("SSSV startup notice");
            CheckF(notice != nullptr, "startup notice active at %.0fx%.0f", sz.x, sz.y);
            if (notice != nullptr) {
                CheckF(RectFitsDisplay(notice->Pos.x, notice->Pos.y,
                                       notice->Pos.x + notice->Size.x,
                                       notice->Pos.y + notice->Size.y, sz.x, sz.y),
                       "startup notice fits %.0fx%.0f", sz.x, sz.y);
                CheckF(notice->ScrollMax.x <= 0.5f,
                       "startup notice no horizontal overflow at %.0fx%.0f (max %.1f)",
                       sz.x, sz.y, notice->ScrollMax.x);
                CheckF(notice->ScrollMax.y <= 0.5f,
                       "startup notice no vertical overflow at %.0fx%.0f (max %.1f)",
                       sz.x, sz.y, notice->ScrollMax.y);
            }
            sssv_gui_show_progress("verify", 1, 2, "checking archive entries");
            NeutralFrames(2);
            ImGuiWindow* prog = ActiveWindowContaining("SSSV startup progress");
            CheckF(prog != nullptr, "startup progress active at %.0fx%.0f", sz.x, sz.y);
            if (prog != nullptr) {
                CheckF(RectFitsDisplay(prog->Pos.x, prog->Pos.y,
                                       prog->Pos.x + prog->Size.x,
                                       prog->Pos.y + prog->Size.y, sz.x, sz.y),
                       "startup progress fits %.0fx%.0f", sz.x, sz.y);
                CheckF(prog->ScrollMax.x <= 0.5f,
                       "startup progress no horizontal overflow at %.0fx%.0f (max %.1f)",
                       sz.x, sz.y, prog->ScrollMax.x);
            }
        }
        ImGui::GetIO().DisplaySize = ImVec2(1280.0f, 720.0f);
        sssv_gui_show_error("asset failure");
        NeutralFrames(1);
        Check(ImGui::FindWindowByName("SSSV startup notice") != nullptr,
              "asset error startup notice renders");
    }

    const int pumps_before = g_pump_calls;
    sssv_gui_clear_startup_action();
    NeutralFrames(1);
    Check(g_pump_calls == pumps_before + 1,
          "sssv_gui_tick pumps input exactly once per tick");
    Check(sssv_gui_startup_action() == 0, "startup action cleared");
    sssv_gui_shutdown();
}

/* ---- Layout matrix suite ---- */

static void RunLayoutSuite() {
    g_cvars = std::make_shared<Ship::ConsoleVariable>();
    g_window = std::make_shared<Fast::Fast3dWindow>();
    g_deck = std::make_shared<LUS::ControlDeck>();
    g_config = std::make_shared<Ship::Config>();
    g_window->GetGui()->InitForTest();
    ResetCvars();
    g_deck->ports[0]->left->deadzone = 20;
    g_deck->ports[0]->right->deadzone = 20;
    Check(sssv_gui_init() == 0, "layout: sssv_gui_init succeeds");
    sssv_gui_begin_gameplay();
    SetLongGameData();

    const ImVec2 viewports[] = {
        ImVec2(1280.0f, 720.0f),  /* Switch handheld */
        ImVec2(1920.0f, 1080.0f), /* Switch docked */
        ImVec2(1024.0f, 768.0f),
        ImVec2(960.0f, 540.0f),
        ImVec2(854.0f, 480.0f),
        ImVec2(768.0f, 1024.0f),
    };
    const int scales[] = { 75, 100, 125, 150 };
    const int diags[] = { 0, 1 };
    const char* cats[] = { "AUDIO", "GRAPHICS", "CONTROLS", "INTERFACE",
                           "GAMEDATA", "ABOUT", "SETTINGS", "MODS" };
    MenuDriver drv;

    for (const ImVec2& vp : viewports) {
        for (int scale : scales) {
            for (int diag : diags) {
                ImGui::GetIO().DisplaySize = vp;
                g_cvars->values["sssv.interface.menuScale"] = scale;
                g_cvars->values["sssv.interface.menuOpacity"] = 92;
                g_cvars->values["sssv.interface.showDiagnostics"] = diag;
                /* Open fresh to reset focus to the sidebar. */
                if (sssv_gui_menu_visible()) {
                    sssv_gui_request_toggle();
                    NeutralFrames(1);
                }
                sssv_gui_request_toggle();
                drv.visible = true;
                NeutralFrames(2);
                for (int cat = 0; cat < 8; ++cat) {
                    drv.ToCategory(cat);
                    char tag[128];
                    std::snprintf(tag, sizeof(tag), "layout %s vp=%.0fx%.0f scale=%d diag=%d",
                                  cats[cat], vp.x, vp.y, scale, diag);
                    CheckMenuLayout(tag);
                    ImGuiWindow* content = ContentChildWindow();
                    if (content != nullptr) {
                        CheckF(content->Scroll.y <= 0.5f,
                               "%s: category switch shows heading at top (scrollY %.1f)",
                               tag, content->Scroll.y);
                    }
                    drv.category = cat;
                }
                drv.category = 7;
            }
        }
    }

    /* Rebuild confirmation modal across the viewport/scale matrix. */
    for (const ImVec2& vp : viewports) {
        for (int scale : scales) {
            ImGui::GetIO().DisplaySize = vp;
            g_cvars->values["sssv.interface.menuScale"] = scale;
            g_cvars->values["sssv.interface.showDiagnostics"] = 1;
            if (!sssv_gui_menu_visible()) {
                sssv_gui_request_toggle();
                NeutralFrames(2);
            }
            /* Focus is in the sidebar after the category loop. */
            drv.ToCategory(4);
            drv.EnterContent(); /* focus item 0: rebuild button */
            KeyDown(ImGuiKey_GamepadFaceDown);
            Tick();
            KeyUp(ImGuiKey_GamepadFaceDown);
            NeutralFrames(1);
            char tag[128];
            std::snprintf(tag, sizeof(tag), "rebuild modal vp=%.0fx%.0f scale=%d",
                          vp.x, vp.y, scale);
            CheckF(PopupOpen(), "%s: popup open", tag);
            CheckModalLayout(tag);
            Tap(ImGuiKey_GamepadFaceRight); /* B cancel */
            NeutralFrames(1);
            CheckF(!PopupOpen(), "%s: B cancels", tag);
            drv.BackToSidebar();
        }
    }

    /* Narrow viewport: the modal switches to the vertical Cancel-above-
       Confirm layout and Up/Down (not Left/Right) moves focus. */
    {
        const float narrow_w = 260.0f;
        const float narrow_h = 900.0f;
        ImGui::GetIO().DisplaySize = ImVec2(narrow_w, narrow_h);
        g_cvars->values["sssv.interface.menuScale"] =
            g_switch_scale ? 100 : 150;
        g_cvars->values["sssv.interface.showDiagnostics"] = 1;
        if (!sssv_gui_menu_visible()) {
            sssv_gui_request_toggle();
            NeutralFrames(2);
        }
        drv.ToCategory(4);
        drv.EnterContent();
        NeutralFrames(1);
        Tap(ImGuiKey_GamepadFaceDown);
        Tick();
        Check(PopupOpen(), "narrow modal: popup open");
        Bounds cancel, confirm, focus;
        bool rects = InspectModalRects(&cancel, &confirm, &focus);
        Check(rects, "narrow modal: rendered rects found");
        if (rects) {
            Check(confirm.miny > cancel.maxy - 0.5f &&
                      std::fabs(confirm.minx - cancel.minx) <= 2.0f,
                  "narrow modal: Cancel above Confirm (vertical layout)");
            Check(FocusMatchesButton(focus, cancel),
                  "narrow modal: initial focus on Cancel");
            CheckF(RectFitsDisplay(cancel.minx, cancel.miny, cancel.maxx,
                                   cancel.maxy, narrow_w, narrow_h) &&
                       RectFitsDisplay(confirm.minx, confirm.miny, confirm.maxx,
                                       confirm.maxy, narrow_w, narrow_h),
                   "narrow modal: both buttons inside display");
        }
        Tap(ImGuiKey_GamepadDpadRight);
        Bounds cancel_r, confirm_r, focus_r;
        bool rects_r = InspectModalRects(&cancel_r, &confirm_r, &focus_r);
        Check(rects_r && FocusMatchesButton(focus_r, cancel_r),
              "narrow modal: D-pad Right leaves Cancel focused in vertical mode");
        Tap(ImGuiKey_GamepadDpadDown);
        Bounds cancel_d, confirm_d, focus_d;
        bool rects_d = InspectModalRects(&cancel_d, &confirm_d, &focus_d);
        Check(rects_d && FocusMatchesButton(focus_d, confirm_d),
              "narrow modal: D-pad Down focuses rendered Confirm");
        Tap(ImGuiKey_GamepadDpadUp);
        Bounds cancel_u, confirm_u, focus_u;
        bool rects_u = InspectModalRects(&cancel_u, &confirm_u, &focus_u);
        Check(rects_u && FocusMatchesButton(focus_u, cancel_u),
              "narrow modal: D-pad Up returns focus to rendered Cancel");
        Tap(ImGuiKey_GamepadFaceRight); /* B cancel */
        NeutralFrames(1);
        Check(!PopupOpen(), "narrow modal: B cancels");
        drv.BackToSidebar();
        ImGui::GetIO().DisplaySize = ImVec2(1280.0f, 720.0f);
        NeutralFrames(2);
    }

    /* About category: scrollbar-free wrapping and controller reachability. */
    {
        ImGui::GetIO().DisplaySize = g_switch_scale ? ImVec2(1280.0f, 720.0f)
                                                    : ImVec2(854.0f, 480.0f);
        g_cvars->values["sssv.interface.menuScale"] = 150;
        g_cvars->values["sssv.interface.showDiagnostics"] = 1;
        if (!sssv_gui_menu_visible()) {
            sssv_gui_request_toggle();
            NeutralFrames(2);
        }
        drv.ToCategory(5); /* ABOUT */
        ImGuiWindow* content = ContentChildWindow();
        Check(content != nullptr && content->Scroll.y <= 0.5f,
              "ABOUT starts at top");
        drv.EnterContent(); /* Right enters read-only scroll focus */
        NeutralFrames(1);
        content = ContentChildWindow();
        Check(content != nullptr && content->ScrollMax.y > 0.5f,
              "ABOUT content is vertically scrollable at 150%");
        float before = content != nullptr ? content->Scroll.y : -1.0f;
        if (content != nullptr) {
            const float max_y = content->ScrollMax.y;
            for (int i = 0; i < 60; ++i) {
                Tap(ImGuiKey_GamepadDpadDown);
                content = ContentChildWindow();
                if (content != nullptr && content->Scroll.y >= max_y - 0.5f) break;
            }
            content = ContentChildWindow();
        }
        Check(content != nullptr && content->Scroll.y > before + 0.5f,
              "D-pad Down scrolls ABOUT content with controller");
        Check(content != nullptr &&
                  content->Scroll.y >= content->ScrollMax.y - 0.5f,
              "controller reaches bottom of ABOUT content");
        /* D-pad Up scrolls back to the top. */
        if (content != nullptr) {
            for (int i = 0; i < 60; ++i) {
                Tap(ImGuiKey_GamepadDpadUp);
                content = ContentChildWindow();
                if (content != nullptr && content->Scroll.y <= 0.5f) break;
            }
        }
        Check(content != nullptr && content->Scroll.y <= 0.5f,
              "D-pad Up scrolls ABOUT content back to heading");
        drv.BackToSidebar();
        drv.category = 5;
    }

    /* Controls category scroll then category switch must reset to top. */
    {
        ImGui::GetIO().DisplaySize = g_switch_scale ? ImVec2(1280.0f, 720.0f)
                                                    : ImVec2(854.0f, 480.0f);
        g_cvars->values["sssv.interface.menuScale"] = 150;
        drv.ToCategory(2); /* CONTROLS */
        drv.EnterContent();
        NeutralFrames(1);
        ImGuiWindow* content = ContentChildWindow();
        Check(content != nullptr && content->ScrollMax.y > 0.5f,
              "CONTROLS content scrollable at 150%");
        if (content != nullptr) {
            const float max_y = content->ScrollMax.y;
            for (int i = 0; i < 60; ++i) {
                Tap(ImGuiKey_GamepadDpadDown);
                content = ContentChildWindow();
                if (content != nullptr && content->Scroll.y >= max_y - 0.5f) break;
            }
        }
        Check(content != nullptr && content->Scroll.y > 0.5f,
              "CONTROLS content scrolled away from heading");
        drv.BackToSidebar();
        drv.category = 2;
        drv.ToCategory(3); /* INTERFACE */
        content = ContentChildWindow();
        Check(content != nullptr && content->Scroll.y <= 0.5f,
              "category switch resets scroll to show next heading");
    }

    /* Scale change while menu open keeps layout valid and focused item usable. */
    {
        ImGui::GetIO().DisplaySize = ImVec2(1280.0f, 720.0f);
        g_cvars->values["sssv.interface.showDiagnostics"] = 0;
        drv.ToCategory(1); /* GRAPHICS */
        drv.EnterContent();
        NeutralFrames(1);
        for (int scale : { 75, 100, 125, 150 }) {
            g_cvars->values["sssv.interface.menuScale"] = scale;
            NeutralFrames(3);
            char tag[96];
            std::snprintf(tag, sizeof(tag), "scale-change %d%%", scale);
            CheckMenuLayout(tag);
            CheckF(sssv_gui_menu_visible() == 1,
                   "%s: menu remains open", tag);
        }
        g_cvars->values["sssv.interface.menuScale"] = 100;
        NeutralFrames(1);
    }

    sssv_gui_shutdown();
}

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--layout") == 0) g_layout_suite = true;
        if (std::strcmp(argv[i], "--switch-scale") == 0) g_switch_scale = true;
    }
    if (g_layout_suite) {
        RunLayoutSuite();
    } else {
        RunFunctionalSuite();
    }
    ImGui::DestroyContext();
    std::printf("RESULT: %s checks=%d failures=%d scale=%s suite=%s\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures,
                g_switch_scale ? "switch2x" : "unscaled",
                g_layout_suite ? "layout" : "functional");
    return g_failures == 0 ? 0 : 1;
}
