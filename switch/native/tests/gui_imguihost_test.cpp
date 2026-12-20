/*
 * Host ImGui execution harness for the real SSSV-NX configuration menu
 * (production sssv_gui.cpp) using the actual ImGui library sources.
 *
 * Fake libultraship headers/classes provide only the platform seams (Context,
 * CVars, ControlDeck, Window/Gui); the menu windows, widgets, navigation and
 * persistence logic under test are the production code.
 */
#include "ship/Context.h"
#include "ship/controller/controldeck/ControlDeck.h"
#include "ship/window/gui/Gui.h"
#include "fast/Fast3dWindow.h"
#include "sssv_gui.h"
#include "sssvnx_paths.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

namespace {

int g_checks = 0;
int g_failures = 0;
int g_pump_calls = 0;

void Check(bool condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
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
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.Fonts->AddFontDefault();
    unsigned char* pixels = nullptr;
    int width = 0, height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    io.Fonts->SetTexID((ImTextureID)(intptr_t)1);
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
    io.DeltaTime = 1.0f / 60.0f;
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

int main() {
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
    sssv_gui_set_game_data(
        "/switch/sssv-game/very long directory path with spaces/My Arbitrary "
        "Unicode-Like ROM Filename Without Extension (USA) (1.0).z64",
        "B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473",
        "z64", "sdmc:/switch/sssv-game/cache/sssv-assets.o2r", 2, 3479,
        4455667, 1, 0, 0);
    /* Restore-all put focus back on sidebar AUDIO. */
    for (int cat = 0; cat < 7; ++cat) {
        if (cat > 0) Tap(ImGuiKey_GamepadDpadDown);
        if (cat != 5) {
            Tap(ImGuiKey_GamepadDpadRight);
            Tap(ImGuiKey_GamepadFaceRight); /* back to sidebar */
        }
        Tick();
        Check(sssv_gui_menu_visible() == 1,
              "every category renders without closing menu");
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
    /* Category remained SETTINGS (6): down wraps to AUDIO, then GRAPHICS,
       then CONTROLS. */
    Tap(ImGuiKey_GamepadDpadDown);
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
    Check(sssv_gui_init() == 0, "sssv_gui_init succeeds after shutdown");
    Check(ImGui::GetIO().IniFilename == nullptr &&
              ImGui::GetIO().LogFilename == nullptr,
          "re-init keeps ImGui ini/log writes disabled");
    sssv_gui_show_progress("verify", 1, 4, "1/4 entries");
    NeutralFrames(1);
    Check(sssv_gui_menu_visible() == 1 &&
              ImGui::FindWindowByName("SSSV startup progress") != nullptr,
          "startup progress screen renders");
    sssv_gui_show_no_rom("ROM missing");
    NeutralFrames(1);
    Check(ImGui::FindWindowByName("SSSV startup notice") != nullptr &&
              sssv_gui_startup_action() == 0,
          "no-ROM startup notice renders with no action selected");
    sssv_gui_show_error("asset failure");
    NeutralFrames(1);
    Check(ImGui::FindWindowByName("SSSV startup notice") != nullptr,
          "asset error startup notice renders");
    const int pumps_before = g_pump_calls;
    sssv_gui_clear_startup_action();
    NeutralFrames(1);
    Check(g_pump_calls == pumps_before + 1,
          "sssv_gui_tick pumps input exactly once per tick");
    Check(sssv_gui_startup_action() == 0, "startup action cleared");
    sssv_gui_shutdown();

    ImGui::DestroyContext();
    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}