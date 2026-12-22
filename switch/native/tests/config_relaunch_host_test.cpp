/*
 * Real-SDK configuration persistence / relaunch host test for SSSV-NX.
 *
 * Compiles the actual pinned SDK Config.cpp + ConsoleVariable.cpp with the
 * real production ssvv_gui.cpp and real ImGui, and runs each phase in a
 * separate OS process so the save -> destruction -> reload -> verification
 * cycle crosses a true process boundary.  Minimal fake seams provide only
 * Context/Window/ControlDeck/Gui platform glue and an audio gain sink.
 */
#include "ship/Context.h"
#include "ship/config/Config.h"
#include "ship/config/ConsoleVariable.h"
#include "ship/controller/controldeck/ControlDeck.h"
#include "ship/window/gui/Gui.h"
#include "fast/Fast3dWindow.h"
#include "sssv_gui.h"
#include "sssvnx_mods.h"
#include "ship/utils/filesystemtools/DiskFile.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace {

int g_checks = 0;
int g_failures = 0;
int g_pump_calls = 0;
std::string g_app_dir;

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
std::shared_ptr<Ship::Config> g_config;
std::shared_ptr<Fast::Fast3dWindow> g_window;
std::shared_ptr<LUS::ControlDeck> g_deck;

float g_gain_master = -1.0f;
float g_gain_music = -1.0f;
float g_gain_sfx = -1.0f;
int g_gain_calls = 0;

std::string ReadFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return "";
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
}

int CountSiblings(const std::filesystem::path& dir, const std::string& prefix) {
    int n = 0;
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        const std::string name = entry.path().filename().string();
        if (name.rfind(prefix, 0) == 0) ++n;
    }
    return n;
}

void Tick() {
    ++g_pump_calls; /* platform tick calls sssv_native_input_pump via gui tick */
    sssv_gui_tick();
}

void KeyDown(ImGuiKey key) { ImGui::GetIO().AddKeyEvent(key, true); }
void KeyUp(ImGuiKey key) { ImGui::GetIO().AddKeyEvent(key, false); }
void Tap(ImGuiKey key, int frames = 2) {
    KeyDown(key);
    Tick();
    KeyUp(key);
    for (int i = 1; i < frames; ++i) Tick();
}
void NeutralFrames(int n = 2) {
    for (int i = 0; i < n; ++i) Tick();
}

void SetupRuntime(const std::string& dir, const std::string& config_name) {
    g_app_dir = dir;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const std::string config_path =
        (std::filesystem::path(dir) / config_name).string();
    g_config = std::make_shared<Ship::Config>(config_path);
    g_cvars = std::make_shared<Ship::ConsoleVariable>();
    g_window = std::make_shared<Fast::Fast3dWindow>();
    g_deck = std::make_shared<LUS::ControlDeck>();
    g_window->GetGui()->InitForTest();
    g_gain_master = g_gain_music = g_gain_sfx = -1.0f;
    g_gain_calls = 0;
}

void TearDownRuntime() {
    sssv_gui_shutdown();
    ImGui::DestroyContext();
    g_window.reset();
    g_deck.reset();
    g_cvars.reset();
    g_config.reset();
}

bool Near(float a, float b, float eps = 0.0005f) {
    return std::fabs(a - b) <= eps;
}

void CheckSticks(int expected, const char* label) {
    bool all = true;
    bool no_save = true;
    for (int i = 0; i < 4; ++i) {
        if (g_deck->ports[i]->left->GetDeadzonePercentage() != expected ||
            g_deck->ports[i]->right->GetDeadzonePercentage() != expected) {
            all = false;
        }
        if (g_deck->ports[i]->left->save_calls != 0 ||
            g_deck->ports[i]->right->save_calls != 0) {
            no_save = false;
        }
    }
    CheckF(all, "%s (deadzone %d applied to all 8 SDK sticks)", label, expected);
    CheckF(no_save, "%s (SetDeadzone never requests its own config save)", label);
}

std::string ConfigPath(const std::string& dir, const std::string& name = "sssv-native.json") {
    return (std::filesystem::path(dir) / name).string();
}

/* ---- GUI navigation helpers (menu starts at AUDIO sidebar) ---- */
struct Driver {
    int category = 0;
    bool in_content = false;

    void BackIfContent() {
        if (in_content) {
            Tap(ImGuiKey_GamepadFaceRight);
            NeutralFrames(1);
            in_content = false;
        }
    }
    void ToCategory(int target) {
        BackIfContent();
        while (category != target) {
            Tap(ImGuiKey_GamepadDpadDown);
            category = (category + 1) % 8;
        }
        NeutralFrames(1);
    }
    void EnterContent() {
        Tap(ImGuiKey_GamepadDpadRight);
        in_content = true;
        NeutralFrames(1);
    }
    void Activate() {
        KeyDown(ImGuiKey_GamepadFaceDown);
        Tick();
        KeyUp(ImGuiKey_GamepadFaceDown);
        NeutralFrames(1);
    }
};

/* ---- Writer process: change settings through the real menu, then exit ---- */
int RunWrite(const std::string& dir) {
    const std::string cfg = ConfigPath(dir);
    SetupRuntime(dir, "sssv-native.json");
    Check(sssv_gui_init() == 0, "write: sssv_gui_init succeeds");
    sssv_gui_begin_gameplay();
    NeutralFrames(2);
    Check(sssv_gui_menu_visible() == 0, "write: menu hidden after begin_gameplay");
    Check(ImGui::FindWindowByName("SSSV Control Panel###sssv_menu") == nullptr,
          "write: hidden menu has no ImGui window");

    Check(sssv_gui_request_toggle() == 1, "write: R3 opens menu");
    NeutralFrames(2);
    Driver drv;

    /* AUDIO: master/music/SFX 99, mute on. */
    drv.ToCategory(0);
    drv.EnterContent();
    Tap(ImGuiKey_GamepadDpadLeft); /* master 100->99 */
    Tap(ImGuiKey_GamepadDpadDown); /* music */
    Tap(ImGuiKey_GamepadDpadLeft); /* music 100->99 */
    Tap(ImGuiKey_GamepadDpadDown); /* sfx */
    Tap(ImGuiKey_GamepadDpadLeft); /* sfx 100->99 */
    Tap(ImGuiKey_GamepadDpadDown); /* mute */
    drv.Activate();                /* mute on */
    NeutralFrames(1);
    Check(g_cvars->GetInteger("sssv.audio.master", -1) == 99 &&
              g_cvars->GetInteger("sssv.audio.music", -1) == 99 &&
              g_cvars->GetInteger("sssv.audio.sfx", -1) == 99 &&
              g_cvars->GetInteger("sssv.audio.muted", -1) == 1,
          "write: AUDIO menu changes master/music/SFX=99 muted=1");

    /* GRAPHICS: show FPS on, render mode 1 (N64 320x240). */
    drv.ToCategory(1);
    drv.EnterContent();
    drv.Activate();                /* show FPS on */
    Tap(ImGuiKey_GamepadDpadDown); /* radio mode 0 */
    Tap(ImGuiKey_GamepadDpadDown); /* radio mode 1 */
    drv.Activate();                /* select mode 1 */
    NeutralFrames(1);
    Check(g_cvars->GetInteger("sssv.graphics.showFps", -1) == 1 &&
              g_cvars->GetInteger("sssv.graphics.renderMode", -1) == 1 &&
              g_cvars->GetInteger("gLowResMode", -1) == 1,
          "write: GRAPHICS menu changes showFps=1 renderMode=1 mirror=1");

    /* CONTROLS: deadzone 20 -> 25. */
    drv.ToCategory(2);
    drv.EnterContent();
    for (int i = 0; i < 5; ++i) Tap(ImGuiKey_GamepadDpadRight);
    NeutralFrames(1);
    Check(g_cvars->GetInteger("sssv.controls.deadzone", -1) == 25,
          "write: CONTROLS deadzone slider sets 25");
    CheckSticks(25, "write: SDK sticks updated live");
    drv.BackIfContent();

    /* INTERFACE: menu scale 110, opacity 85, diagnostics on. */
    drv.ToCategory(3);
    drv.EnterContent();
    for (int i = 0; i < 10; ++i) Tap(ImGuiKey_GamepadDpadRight); /* 100->110 */
    Tap(ImGuiKey_GamepadDpadDown);                              /* opacity */
    for (int i = 0; i < 7; ++i) Tap(ImGuiKey_GamepadDpadLeft);   /* 92->85 */
    Tap(ImGuiKey_GamepadDpadDown);                              /* diagnostics */
    drv.Activate();
    NeutralFrames(1);
    Check(g_cvars->GetInteger("sssv.interface.menuScale", -1) == 110 &&
              g_cvars->GetInteger("sssv.interface.menuOpacity", -1) == 85 &&
              g_cvars->GetInteger("sssv.interface.showDiagnostics", -1) == 1,
          "write: INTERFACE menu sets scale=110 opacity=85 diagnostics=1");

    /* MODS: fresh defaults are the enhanced set, then change every option to
       an alternate valid value, relaunch and verify persistence. */
    drv.ToCategory(7);
    drv.EnterContent();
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
              g_cvars->GetInteger("sssv.mods.hdInterface", -1) == SSSV_MODS_DEFAULT_HD &&
              g_cvars->GetInteger("sssv.mods.hdText", -1) == SSSV_MODS_DEFAULT_HD,
          "write: fresh MODS defaults are the enhanced set");
    Tap(ImGuiKey_GamepadDpadRight); /* title buttons 1 -> 0 */
    Tap(ImGuiKey_GamepadDpadDown);  /* skip startup */
    Tap(ImGuiKey_GamepadDpadRight); /* 2 -> 0 */
    Tap(ImGuiKey_GamepadDpadDown);  /* animal detail */
    Tap(ImGuiKey_GamepadDpadRight); /* 1 -> 0 */
    Tap(ImGuiKey_GamepadDpadDown);  /* fast forward */
    Tap(ImGuiKey_GamepadDpadRight); /* 1 (2x) -> 2 (4x) */
    Tap(ImGuiKey_GamepadDpadDown);  /* activation */
    Tap(ImGuiKey_GamepadDpadRight); /* Toggle -> Hold */
    Tap(ImGuiKey_GamepadDpadDown);  /* shortcut */
    Tap(ImGuiKey_GamepadDpadRight); /* Minus -> Unbound */
    Tap(ImGuiKey_GamepadDpadDown);  /* HD world */
    Tap(ImGuiKey_GamepadDpadRight); /* On -> Off */
    Tap(ImGuiKey_GamepadDpadDown);  /* HD HUD/menu/title */
    Tap(ImGuiKey_GamepadDpadRight); /* On -> Off */
    Tap(ImGuiKey_GamepadDpadDown);  /* HD text */
    Tap(ImGuiKey_GamepadDpadRight); /* On -> Off */
    NeutralFrames(1);
    Check(g_cvars->GetInteger("sssv.mods.titleScreenButtons", -1) == 0 &&
              g_cvars->GetInteger("sssv.mods.skipStartup", -1) == 0 &&
              g_cvars->GetInteger("sssv.mods.animalDetail", -1) == 0 &&
              g_cvars->GetInteger("sssv.mods.fastForward", -1) == 2 &&
              g_cvars->GetInteger("sssv.mods.fastForwardMode", -1) == 0 &&
              g_cvars->GetInteger("sssv.mods.fastForwardBinding", -1) == 0 &&
              g_cvars->GetInteger("sssv.mods.hdWorld", -1) == 0 &&
              g_cvars->GetInteger("sssv.mods.hdInterface", -1) == 0 &&
              g_cvars->GetInteger("sssv.mods.hdText", -1) == 0,
          "write: MODS menu changes all options to alternate valid values");
    {
        SssvModsSnapshot snap{};
        sssv_native_mods_get_snapshot(&snap);
        Check(snap.title_buttons == SSSV_MODS_TITLE_PLUS_ONLY &&
                  snap.startup_skip == SSSV_MODS_SKIP_ORIGINAL &&
                  snap.animal_detail == SSSV_MODS_DETAIL_ORIGINAL &&
                  snap.fast_forward_rate == SSSV_MODS_FF_4X &&
                  snap.fast_forward_mode == SSSV_MODS_FF_MODE_HELD &&
                  snap.fast_forward_binding == SSSV_MODS_FF_BIND_NONE &&
                  snap.hd_world == SSSV_MODS_HD_OFF &&
                  snap.hd_interface == SSSV_MODS_HD_OFF &&
                  snap.hd_text == SSSV_MODS_HD_OFF,
              "write: MODS snapshot applied on main thread");
    }
    drv.BackIfContent();
    NeutralFrames(1);

    /* GAME DATA: schedule rebuild for the next startup (confirm dialog). */
    drv.ToCategory(4);
    drv.EnterContent();
    drv.Activate(); /* opens rebuild confirmation */
    Tick();
    Check(ImGui::GetCurrentContext()->OpenPopupStack.Size > 0,
          "write: rebuild confirmation opens");
    Tap(ImGuiKey_GamepadDpadRight); /* focus Confirm */
    drv.Activate();
    NeutralFrames(1);
    Check(g_cvars->GetInteger("sssv.gameData.rebuildNextStartup", -1) == 1,
          "write: confirmed rebuild schedules next-startup rebuild");
    drv.BackIfContent();
    NeutralFrames(1);

    Check(g_cvars->GetInteger("sssv.settings.version", -1) == 2,
          "write: settings version is 2");

    /* Deferred shutdown flush: leave deadzone dirty with adjust key held,
       prove the file still has 25, then shut down and prove 26 was flushed. */
    drv.ToCategory(2);
    drv.EnterContent();
    KeyDown(ImGuiKey_GamepadDpadRight);
    Tick(); /* deadzone 25 -> 26 while held: dirty, not yet saved */
    KeyUp(ImGuiKey_GamepadDpadRight); /* send release but do not tick */
    Check(g_cvars->GetInteger("sssv.controls.deadzone", -1) == 26,
          "write: held adjust changes deadzone to 26");
    {
        const std::string disk = ReadFile(cfg);
        const auto parsed = nlohmann::json::parse(disk, nullptr, false);
        int on_disk = -1;
        if (!parsed.is_discarded() && parsed.contains("CVars")) {
            on_disk = parsed["CVars"]["sssv"]["controls"]["deadzone"].get<int>();
        }
        Check(on_disk == 25,
              "write: held adjust key has not written SD before shutdown");
    }
    /* Shutdown directly (do not run another tick which would save on release). */
    sssv_gui_shutdown();
    {
        const std::string disk = ReadFile(cfg);
        const auto parsed = nlohmann::json::parse(disk, nullptr, false);
        int on_disk = -1;
        if (!parsed.is_discarded() && parsed.contains("CVars")) {
            on_disk = parsed["CVars"]["sssv"]["controls"]["deadzone"].get<int>();
        }
        Check(on_disk == 26, "write: shutdown flush persisted held deadzone 26");
    }
    ImGui::DestroyContext();
    g_window.reset();
    g_deck.reset();
    g_cvars.reset();
    g_config.reset();
    return g_failures == 0 ? 0 : 1;
}

/* ---- Verify process: reload from disk, verify runtime application ---- */
int RunVerify(const std::string& dir, bool expect_cleared) {
    const std::string cfg = ConfigPath(dir);
    const std::string before = ReadFile(cfg);

    SetupRuntime(dir, "sssv-native.json");
    Check(g_cvars->GetInteger("sssv.settings.version", -1) == 2,
          "verify: settings version loaded as 2");
    Check(g_cvars->GetInteger("sssv.audio.master", -1) == 99 &&
              g_cvars->GetInteger("sssv.audio.music", -1) == 99 &&
              g_cvars->GetInteger("sssv.audio.sfx", -1) == 99 &&
              g_cvars->GetInteger("sssv.audio.muted", -1) == 1,
          "verify: audio settings reloaded from disk");
    Check(g_cvars->GetInteger("sssv.graphics.showFps", -1) == 1 &&
              g_cvars->GetInteger("sssv.graphics.renderMode", -1) == 1 &&
              g_cvars->GetInteger("gLowResMode", -1) == 1,
          "verify: graphics settings reloaded from disk");
    Check(g_cvars->GetInteger("sssv.controls.deadzone", -1) == 26,
          "verify: deadzone 26 reloaded from disk");
    Check(g_cvars->GetInteger("sssv.interface.menuScale", -1) == 110 &&
              g_cvars->GetInteger("sssv.interface.menuOpacity", -1) == 85 &&
              g_cvars->GetInteger("sssv.interface.showDiagnostics", -1) == 1,
          "verify: interface settings reloaded from disk");
    Check(g_cvars->GetInteger("sssv.gameData.rebuildNextStartup", -1) ==
              (expect_cleared ? 0 : 1),
          expect_cleared ? "verify: rebuild request cleared on disk"
                         : "verify: rebuild request persisted on disk");
    Check(g_cvars->GetInteger("sssv.mods.titleScreenButtons", -1) == 0 &&
              g_cvars->GetInteger("sssv.mods.skipStartup", -1) == 0 &&
              g_cvars->GetInteger("sssv.mods.animalDetail", -1) == 0 &&
              g_cvars->GetInteger("sssv.mods.fastForward", -1) == 2 &&
              g_cvars->GetInteger("sssv.mods.fastForwardMode", -1) == 0 &&
              g_cvars->GetInteger("sssv.mods.fastForwardBinding", -1) == 0 &&
              g_cvars->GetInteger("sssv.mods.hdWorld", -1) == 0 &&
              g_cvars->GetInteger("sssv.mods.hdInterface", -1) == 0 &&
              g_cvars->GetInteger("sssv.mods.hdText", -1) == 0,
          "verify: explicit valid mods settings reloaded from disk");

    Check(sssv_gui_init() == 0, "verify: sssv_gui_init succeeds");
    Check(sssv_gui_menu_visible() == 0,
          "verify: menu starts hidden on every relaunch");
    sssv_gui_begin_gameplay();
    NeutralFrames(3);
    Check(sssv_gui_menu_visible() == 0 &&
              ImGui::FindWindowByName("SSSV Control Panel###sssv_menu") == nullptr,
          "verify: menu remains hidden after relaunch gameplay ticks");
    Check(sssv_gui_game_input_allowed() == 1,
          "verify: game input allowed after relaunch with menu hidden");
    CheckSticks(26, "verify: persisted deadzone applied to SDK sticks on relaunch");
    Check(g_gain_calls > 0 && Near(g_gain_master, 0.0f) && Near(g_gain_music, 0.99f) &&
              Near(g_gain_sfx, 0.99f),
          "verify: muted persisted audio gains applied (master 0, music/SFX 0.99)");
    Check(g_cvars->GetInteger("gLowResMode", -1) == 1 &&
              g_cvars->GetInteger("sssv.graphics.renderMode", -1) == 1,
          "verify: render mode application/mirror restored on relaunch");
    {
        SssvModsSnapshot snap{};
        sssv_native_mods_get_snapshot(&snap);
        Check(snap.title_buttons == SSSV_MODS_TITLE_PLUS_ONLY &&
                  snap.startup_skip == SSSV_MODS_SKIP_ORIGINAL &&
                  snap.animal_detail == SSSV_MODS_DETAIL_ORIGINAL &&
                  snap.fast_forward_rate == SSSV_MODS_FF_4X &&
                  snap.fast_forward_mode == SSSV_MODS_FF_MODE_HELD &&
                  snap.fast_forward_binding == SSSV_MODS_FF_BIND_NONE &&
                  snap.hd_world == SSSV_MODS_HD_OFF &&
                  snap.hd_interface == SSSV_MODS_HD_OFF &&
                  snap.hd_text == SSSV_MODS_HD_OFF,
              "verify: mods snapshot reapplied after relaunch");
    }
    Check(ImGui::FindWindowByName("SSSV FPS") != nullptr,
          "verify: persisted Show FPS HUD window renders in gameplay");

    /* Valid relaunch must not rewrite the config file during init/apply. */
    Check(ReadFile(cfg) == before,
          "verify: valid relaunch leaves config file byte-identical");

    if (!expect_cleared) {
        Check(sssv_gui_take_rebuild_request(0) == 1,
              "verify: rebuild request readable without clearing");
        Check(g_cvars->GetInteger("sssv.gameData.rebuildNextStartup", -1) == 1 &&
                  ReadFile(cfg) == before,
              "verify: read-without-clear leaves rebuild request and file intact");
        Check(sssv_gui_take_rebuild_request(1) == 1,
              "verify: rebuild request consumed after successful rebuild");
        Check(g_cvars->GetInteger("sssv.gameData.rebuildNextStartup", -1) == 0,
              "verify: rebuild request cleared in memory");
        const std::string after = ReadFile(cfg);
        const auto parsed = nlohmann::json::parse(after, nullptr, false);
        int on_disk = -1;
        if (!parsed.is_discarded() && parsed.contains("CVars")) {
            on_disk = parsed["CVars"]["sssv"]["gameData"]["rebuildNextStartup"].get<int>();
        }
        Check(on_disk == 0, "verify: cleared rebuild request persisted to disk");
    }

    TearDownRuntime();
    return g_failures == 0 ? 0 : 1;
}

/* ---- Settings version migration modes ---- */
int RunMigration(const std::string& dir, int expected_deadzone, bool verify_only) {
    const std::string cfg = ConfigPath(dir);
    const std::string before = ReadFile(cfg);
    SetupRuntime(dir, "sssv-native.json");
    Check(sssv_gui_init() == 0, "migration: sssv_gui_init succeeds");
    Check(g_cvars->GetInteger("sssv.settings.version", -1) == 2,
          "migration: settings version upgraded/read as 2");
    Check(g_cvars->GetInteger("sssv.controls.deadzone", -1) == expected_deadzone,
          "migration: deadzone value matches expected migration result");
    Check(g_cvars->GetInteger("sssv.audio.master", -1) == 73 &&
              g_cvars->GetInteger("sssv.audio.music", -1) == 81 &&
              g_cvars->GetInteger("sssv.audio.sfx", -1) == 67 &&
              g_cvars->GetInteger("sssv.audio.muted", -1) == 0,
          "migration: non-deadzone audio settings preserved");
    Check(g_cvars->GetInteger("sssv.graphics.showFps", -1) == 1 &&
              g_cvars->GetInteger("sssv.graphics.renderMode", -1) == 2,
          "migration: graphics settings preserved");
    Check(g_cvars->GetInteger("sssv.interface.menuScale", -1) == 120 &&
              g_cvars->GetInteger("sssv.interface.menuOpacity", -1) == 80 &&
              g_cvars->GetInteger("sssv.interface.showDiagnostics", -1) == 1,
          "migration: interface settings preserved");
    Check(g_cvars->GetInteger("sssv.gameData.rebuildNextStartup", -1) == 1,
          "migration: rebuild request preserved");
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
              g_cvars->GetInteger("sssv.mods.hdInterface", -1) == SSSV_MODS_DEFAULT_HD &&
              g_cvars->GetInteger("sssv.mods.hdText", -1) == SSSV_MODS_DEFAULT_HD,
          "migration: missing mod settings receive enhanced defaults");
    if (verify_only) {
        Check(ReadFile(cfg) == before,
              "migration verify: valid migrated config unchanged on relaunch");
    } else {
        const auto parsed = nlohmann::json::parse(ReadFile(cfg), nullptr, false);
        bool disk_ok = false;
        if (!parsed.is_discarded() && parsed.contains("CVars")) {
            const auto& cv = parsed["CVars"]["sssv"];
            disk_ok = cv["settings"]["version"].get<int>() == 2 &&
                      cv["controls"]["deadzone"].get<int>() == expected_deadzone &&
                      cv["audio"]["master"].get<int>() == 73;
        }
        Check(disk_ok, "migration: repaired config saved once to disk");
    }
    if (sssv_gui_menu_visible() == 0) sssv_gui_begin_gameplay();
    NeutralFrames(2);
    Check(sssv_gui_menu_visible() == 0 &&
              ImGui::FindWindowByName("SSSV Control Panel###sssv_menu") == nullptr,
          "migration: menu starts hidden");
    CheckSticks(expected_deadzone, "migration: deadzone applied to SDK sticks");
    Check(g_gain_calls > 0 && Near(g_gain_master, 0.73f) &&
              Near(g_gain_music, 0.81f) && Near(g_gain_sfx, 0.67f),
          "migration: persisted audio gains applied");
    TearDownRuntime();
    return g_failures == 0 ? 0 : 1;
}

/* ---- Interrupted-save recovery modes ---- */
int RunRecoverMissing(const std::string& dir) {
    const std::string cfg = ConfigPath(dir);
    const std::string bak = cfg + ".bak.123.1";
    Check(!std::filesystem::exists(cfg), "recover: primary starts missing");
    Check(std::filesystem::exists(bak), "recover: valid backup present");
    SetupRuntime(dir, "sssv-native.json");
    Check(g_cvars->GetInteger("sssv.audio.master", -1) == 64 &&
              g_cvars->GetInteger("sssv.audio.music", -1) == 55 &&
              g_cvars->GetInteger("sssv.controls.deadzone", -1) == 31 &&
              g_cvars->GetInteger("sssv.interface.menuScale", -1) == 111,
          "recover: previous settings loaded from backup on relaunch");
    Check(std::filesystem::exists(cfg), "recover: primary restored from backup");
    Check(!std::filesystem::exists(bak), "recover: restored backup consumed");
    Check(sssv_gui_init() == 0, "recover: sssv_gui_init succeeds");
    sssv_gui_begin_gameplay();
    NeutralFrames(2);
    Check(sssv_gui_menu_visible() == 0 &&
              ImGui::FindWindowByName("SSSV Control Panel###sssv_menu") == nullptr,
          "recover: menu starts hidden after recovery");
    CheckSticks(31, "recover: recovered deadzone applied");
    Check(g_gain_calls > 0 && Near(g_gain_master, 0.64f) &&
              Near(g_gain_music, 0.55f) && Near(g_gain_sfx, 0.44f),
          "recover: recovered audio gains applied");
    TearDownRuntime();
    return g_failures == 0 ? 0 : 1;
}

int RunRecoverCorrupt(const std::string& dir) {
    const std::string cfg = ConfigPath(dir);
    const std::string original = ReadFile(cfg);
    SetupRuntime(dir, "sssv-native.json");
    Check(g_cvars->GetInteger("sssv.audio.master", -1) == 77 &&
              g_cvars->GetInteger("sssv.audio.music", -1) == 66,
          "recover-corrupt: valid backup data recovered after unreadable primary");
    Check(CountSiblings(dir, "sssv-native.json.invalid.") == 1,
          "recover-corrupt: unreadable primary quarantined under .invalid.*");
    bool preserved = false;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        const std::string name = entry.path().filename().string();
        if (name.rfind("sssv-native.json.invalid.", 0) == 0) {
            preserved = ReadFile(entry.path()) == original;
        }
    }
    Check(preserved, "recover-corrupt: quarantined bytes preserved exactly");
    {
        bool restored = false;
        try {
            auto parsed = nlohmann::json::parse(ReadFile(cfg));
            const auto& cv = parsed.at("CVars").at("sssv");
            restored = (cv.at("audio").at("master").get<int>() == 77 &&
                        cv.at("audio").at("music").get<int>() == 66 &&
                        cv.at("audio").at("sfx").get<int>() == 55 &&
                        cv.at("controls").at("deadzone").get<int>() == 20 &&
                        cv.at("settings").at("version").get<int>() == 2);
        } catch (const std::exception&) {
            restored = false;
        }
        Check(restored,
              "recover-corrupt: previous config restored to primary with expected values");
    }
    Check(sssv_gui_init() == 0, "recover-corrupt: sssv_gui_init succeeds");
    sssv_gui_begin_gameplay();
    NeutralFrames(2);
    Check(sssv_gui_menu_visible() == 0, "recover-corrupt: menu hidden");
    Check(g_gain_calls > 0 && Near(g_gain_master, 0.77f) &&
              Near(g_gain_music, 0.66f),
          "recover-corrupt: recovered audio gains applied");
    TearDownRuntime();
    return g_failures == 0 ? 0 : 1;
}

int RunClampInvalid(const std::string& dir) {
    SetupRuntime(dir, "sssv-native.json");
    Check(sssv_gui_init() == 0, "clamp: sssv_gui_init succeeds");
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
              g_cvars->GetInteger("sssv.mods.hdInterface", -1) == SSSV_MODS_DEFAULT_HD &&
              g_cvars->GetInteger("sssv.mods.hdText", -1) == SSSV_MODS_DEFAULT_HD,
          "clamp: invalid mod values fall back to enhanced defaults");
    Check(g_cvars->GetInteger("sssv.audio.master", -1) == 88 &&
              g_cvars->GetInteger("sssv.controls.deadzone", -1) == 33 &&
              g_cvars->GetInteger("sssv.graphics.renderMode", -1) == 2 &&
              g_cvars->GetInteger("sssv.interface.menuScale", -1) == 120,
          "clamp: valid existing user settings preserved during repair");
    SssvModsSnapshot snap{};
    sssv_native_mods_get_snapshot(&snap);
    Check(snap.title_buttons == SSSV_MODS_TITLE_PLUS_A_B &&
              snap.startup_skip == SSSV_MODS_SKIP_PLUS_A &&
              snap.animal_detail == SSSV_MODS_DETAIL_EXTENDED &&
              snap.fast_forward_rate == SSSV_MODS_FF_2X &&
              snap.fast_forward_mode == SSSV_MODS_FF_MODE_TOGGLE &&
              snap.fast_forward_binding == SSSV_MODS_FF_BIND_MINUS &&
              snap.hd_world == SSSV_MODS_HD_ON &&
              snap.hd_interface == SSSV_MODS_HD_ON &&
              snap.hd_text == SSSV_MODS_HD_ON,
          "clamp: repaired snapshot uses enhanced defaults");
    TearDownRuntime();
    return g_failures == 0 ? 0 : 1;
}

int RunInvalidBackup(const std::string& dir) {
    const std::string cfg = ConfigPath(dir);
    const std::string bak = cfg + ".bak.1.1";
    const std::string bad = "NOT-A-VALID-BACKUP-SENTINEL";
    Check(ReadFile(bak) == bad, "invalid-backup: sentinel present");
    SetupRuntime(dir, "sssv-native.json");
    Check(ReadFile(bak) == bad && std::filesystem::exists(bak),
          "invalid-backup: invalid backup left untouched");
    Check(!std::filesystem::exists(cfg),
          "invalid-backup: invalid backup not promoted to primary");
    Check(sssv_gui_init() == 0, "invalid-backup: sssv_gui_init succeeds");
    Check(g_cvars->GetInteger("sssv.audio.master", -1) == 100,
          "invalid-backup: defaults used when no valid primary/backup exists");
    Check(ReadFile(bak) == bad && std::filesystem::exists(bak),
          "invalid-backup: invalid backup preserved through startup save");
    sssv_gui_begin_gameplay();
    NeutralFrames(2);
    Check(sssv_gui_menu_visible() == 0, "invalid-backup: menu hidden");
    TearDownRuntime();
    return g_failures == 0 ? 0 : 1;
}

}  // namespace

/* ---- Fake platform/SSSV seams ---- */
namespace Ship {
Context* Context::GetRawInstance() { return &g_context; }
std::shared_ptr<ConsoleVariable> Context::GetConsoleVariables() { return g_cvars; }
std::shared_ptr<Fast::Fast3dWindow> Context::GetWindow() { return g_window; }
std::shared_ptr<LUS::ControlDeck> Context::GetControlDeck() { return g_deck; }
std::shared_ptr<Config> Context::GetConfig() { return g_config; }
std::string Context::GetPathRelativeToAppDirectory(const std::string& filename,
                                                    const std::string& directory) {
    (void)directory;
    return (std::filesystem::path(g_app_dir) / filename).string();
}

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
    if (navWanted) io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    else io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableGamepad;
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

std::vector<std::string> StringHelper::Split(std::string s, const std::string& delimiter) {
    std::vector<std::string> out;
    size_t pos = 0;
    while ((pos = s.find(delimiter)) != std::string::npos) {
        out.push_back(s.substr(0, pos));
        s.erase(0, pos + delimiter.length());
    }
    if (!s.empty()) out.push_back(s);
    return out;
}

std::string StringHelper::Sprintf(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char buf[512];
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    return std::string(buf);
}

bool DiskFile::Exists(const std::string& path) {
    std::error_code ec;
    return std::filesystem::exists(path, ec);
}

std::vector<std::string> DiskFile::ReadAllLines(const std::string& path) {
    std::vector<std::string> lines;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) lines.push_back(line);
    return lines;
}

extern "C" int sssv_native_input_preinit(void) { return 0; }
extern "C" void sssv_native_input_pump(void) {}

extern "C" void sssv_audio_set_output_gains(float master, float music, float sfx) {
    g_gain_master = master;
    g_gain_music = music;
    g_gain_sfx = sfx;
    ++g_gain_calls;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("usage: config_relaunch_host_test <mode> <dir> [extra]\n");
        return 2;
    }
    const std::string mode = argv[1];
    const std::string dir = argv[2];
    int rc = 2;
    if (mode == "write") {
        rc = RunWrite(dir);
    } else if (mode == "verify") {
        rc = RunVerify(dir, false);
    } else if (mode == "verify-cleared") {
        rc = RunVerify(dir, true);
    } else if (mode == "migrate" && argc >= 4) {
        rc = RunMigration(dir, std::atoi(argv[3]), false);
    } else if (mode == "verify-migration" && argc >= 4) {
        rc = RunMigration(dir, std::atoi(argv[3]), true);
    } else if (mode == "recover-missing") {
        rc = RunRecoverMissing(dir);
    } else if (mode == "recover-corrupt") {
        rc = RunRecoverCorrupt(dir);
    } else if (mode == "clamp-invalid") {
        rc = RunClampInvalid(dir);
    } else if (mode == "invalid-backup") {
        rc = RunInvalidBackup(dir);
    } else {
        std::printf("unknown mode or missing argument: %s\n", mode.c_str());
        return 2;
    }
    std::printf("RESULT: %s mode=%s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", mode.c_str(), g_checks,
                g_failures);
    return rc;
}
