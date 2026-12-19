/*
 * SSSV-NX ImGui control panel + startup progress/no-ROM screens.
 *
 * Uses the existing libultraship ImGui/deko3d/ControlDeck/Config/CVar stack.
 * The menu starts hidden on every launch and is toggled only by the physical
 * R3 menu button (edge-triggered in controller_bridge.cpp).
 */
#include "sssv_gui.h"

#include <algorithm>
#include <cmath>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include <imgui.h>
#include <ship/Context.h>
#include <ship/config/Config.h>
#include <ship/config/ConsoleVariable.h>
#include <ship/controller/controldeck/ControlDeck.h>
#include <ship/controller/controldevice/controller/Controller.h>
#include <ship/controller/physicaldevice/GlobalSDLDeviceSettings.h>
#include <ship/window/gui/Gui.h>
#include <ship/window/gui/GuiWindow.h>
#include <fast/Fast3dWindow.h>
#include <libultraship/bridge/consolevariablebridge.h>

#include "controller_bridge.h"
#include "platform.h"
#include "sssvnx_paths.h"
#include "sssvnx_audio_hooks.h"

#ifndef SSSVNX_BUILD_ID
#define SSSVNX_BUILD_ID "m04a-native-bringup"
#endif
#ifndef SSSVNX_SSSV_PIN
#define SSSVNX_SSSV_PIN "unknown"
#endif
#ifndef SSSVNX_LUS_PIN
#define SSSVNX_LUS_PIN "unknown"
#endif

namespace {

constexpr const char* kCvarVersion = "sssv.settings.version";
constexpr const char* kCvarAudioMaster = "sssv.audio.master";
constexpr const char* kCvarAudioMusic = "sssv.audio.music";
constexpr const char* kCvarAudioSfx = "sssv.audio.sfx";
constexpr const char* kCvarAudioMuted = "sssv.audio.muted";
constexpr const char* kCvarShowFps = "sssv.graphics.showFps";
constexpr const char* kCvarRenderMode = "sssv.graphics.renderMode";
constexpr const char* kCvarDeadzone = "sssv.controls.deadzone";
constexpr const char* kCvarMenuScale = "sssv.interface.menuScale";
constexpr const char* kCvarMenuOpacity = "sssv.interface.menuOpacity";
constexpr const char* kCvarShowDiag = "sssv.interface.showDiagnostics";
constexpr const char* kCvarRebuild = "sssv.gameData.rebuildNextStartup";
constexpr const char* kCvarLowResLegacy = "gLowResMode";

enum UiMode {
    UI_HIDDEN = 0,
    UI_PROGRESS,
    UI_NO_ROM,
    UI_ERROR,
};

enum ConfirmAction {
    CONFIRM_NONE = 0,
    CONFIRM_REBUILD,
    CONFIRM_RESTORE_ALL,
    CONFIRM_RESTORE_CONTROLS,
    CONFIRM_RESTORE_AUDIO,
};

const char* const kCategories[] = {
    "AUDIO", "GRAPHICS", "CONTROLS", "INTERFACE", "GAME DATA", "ABOUT", "SETTINGS",
};
constexpr int kCategoryCount = 7;

struct GameDataView {
    char rom_path[256] = "";
    char rom_sha[96] = "";
    char rom_order[24] = "";
    char archive_path[256] = "";
    uint32_t archive_version = 0;
    uint32_t asset_count = 0;
    uint64_t archive_bytes = 0;
    int archive_valid = 0;
    int rebuilt = 0;
    int recovered_backup = 0;
};

struct UiState {
    UiMode mode = UI_HIDDEN;
    bool game_started = false;
    char phase[48] = "preparing";
    char detail[160] = "";
    uint32_t done = 0;
    uint32_t total = 0;
    char problem[192] = "";
    int action = 0;
    int category = 0;
    int confirm = CONFIRM_NONE;
    bool open_confirm = false;
    bool focus_first = false;
    bool dirty = false;
    GameDataView data;
};

UiState g_ui;

void copy_text(char* dst, size_t cap, const char* src) {
    if (dst == nullptr || cap == 0) return;
    size_t n = 0;
    if (src != nullptr) {
        while (src[n] != '\0' && n + 1 < cap) {
            dst[n] = src[n];
            ++n;
        }
    }
    dst[n] = '\0';
}

Ship::Context* ctx() {
    return Ship::Context::GetRawInstance();
}

Ship::ConsoleVariable* cvars() {
    Ship::Context* c = ctx();
    return c != nullptr ? c->GetConsoleVariables().get() : nullptr;
}

int clamp_int(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

int cvar_int(const char* name, int def) {
    Ship::ConsoleVariable* c = cvars();
    return c != nullptr ? c->GetInteger(name, def) : def;
}

void set_cvar_int(const char* name, int value) {
    Ship::ConsoleVariable* c = cvars();
    if (c != nullptr) c->SetInteger(name, value);
}

void mark_dirty() {
    g_ui.dirty = true;
}

void mark_saved() {
    g_ui.dirty = false;
    Ship::Context* c = ctx();
    if (c != nullptr && c->GetWindow() != nullptr && c->GetWindow()->GetGui() != nullptr) {
        c->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
    }
}

void apply_audio_gains_now() {
#if defined(SSSVNX_NATIVE_AUDIO) && SSSVNX_NATIVE_AUDIO
    const int master = clamp_int(cvar_int(kCvarAudioMaster, 100), 0, 100);
    const int music = clamp_int(cvar_int(kCvarAudioMusic, 100), 0, 100);
    const int sfx = clamp_int(cvar_int(kCvarAudioSfx, 100), 0, 100);
    const int muted = clamp_int(cvar_int(kCvarAudioMuted, 0), 0, 1);
    const float m = muted ? 0.0f : (float)master / 100.0f;
    sssv_audio_set_output_gains(m, (float)music / 100.0f, (float)sfx / 100.0f);
#endif
}

void apply_deadzone_now() {
    Ship::Context* c = ctx();
    if (c == nullptr || c->GetControlDeck() == nullptr) return;
    auto settings = c->GetControlDeck()->GetGlobalSDLDeviceSettings();
    if (settings == nullptr) return;
    const int dz = clamp_int(cvar_int(kCvarDeadzone, 25), 0, 50);
    if (settings->GetStickAxisThresholdPercentage() != dz) {
        settings->SetStickAxisThresholdPercentage(dz);
    }
}

void apply_graphics_now() {
    const int mode = clamp_int(cvar_int(kCvarRenderMode, 0), 0, 3);
    if (cvar_int(kCvarLowResLegacy, 0) != mode) {
        set_cvar_int(kCvarLowResLegacy, mode);
    }
}

struct SettingSpec {
    const char* name;
    int def;
    int lo;
    int hi;
};

const SettingSpec kSpecs[] = {
    {kCvarAudioMaster, 100, 0, 100},
    {kCvarAudioMusic, 100, 0, 100},
    {kCvarAudioSfx, 100, 0, 100},
    {kCvarAudioMuted, 0, 0, 1},
    {kCvarShowFps, 0, 0, 1},
    {kCvarRenderMode, 0, 0, 3},
    {kCvarDeadzone, 25, 0, 50},
    {kCvarMenuScale, 100, 75, 150},
    {kCvarMenuOpacity, 92, 50, 100},
    {kCvarShowDiag, 0, 0, 1},
    {kCvarRebuild, 0, 0, 1},
};

void register_and_validate_settings() {
    Ship::ConsoleVariable* c = cvars();
    if (c == nullptr) return;
    bool repaired = false;
    const int version = c->GetInteger(kCvarVersion, 0);
    if (version != 1) {
        for (const SettingSpec& s : kSpecs) {
            c->SetInteger(s.name, s.def);
        }
        c->SetInteger(kCvarVersion, 1);
        repaired = true;
    }
    for (const SettingSpec& s : kSpecs) {
        c->RegisterInteger(s.name, s.def);
        const int value = c->GetInteger(s.name, s.def);
        const int clamped = clamp_int(value, s.lo, s.hi);
        if (clamped != value) {
            c->SetInteger(s.name, clamped);
            repaired = true;
        }
    }
    if (c->GetInteger(kCvarLowResLegacy, 0) != c->GetInteger(kCvarRenderMode, 0)) {
        c->SetInteger(kCvarLowResLegacy, c->GetInteger(kCvarRenderMode, 0));
    }
    /* Controller navigation and game-input blocking require gControlNav=1. */
    if (c->GetInteger("gControlNav", 1) != 1) {
        c->SetInteger("gControlNav", 1);
        repaired = true;
    }
    apply_audio_gains_now();
    apply_deadzone_now();
    apply_graphics_now();
    if (repaired) {
        /* Single startup write only when migrating/clamping invalid values. */
        c->Save();
    }
}

class SssvHudWindow final : public Ship::GuiWindow {
  public:
    SssvHudWindow()
        : Ship::GuiWindow("", true, "SSSV HUD", ImVec2(0, 0),
                          ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                              ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav |
                              ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus |
                              ImGuiWindowFlags_AlwaysAutoResize) {
    }
    void Draw() override {
        if (!g_ui.game_started || g_ui.mode != UI_HIDDEN) return;
        if (cvar_int(kCvarShowFps, 0) == 0) return;
        ImGuiIO& io = ImGui::GetIO();
        ImGui::SetNextWindowPos(ImVec2(14.0f, 14.0f), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.45f);
        if (ImGui::Begin("SSSV FPS", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav |
                             ImGuiWindowFlags_NoFocusOnAppearing |
                             ImGuiWindowFlags_NoBringToFrontOnFocus |
                             ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::Text("FPS: %.1f", io.Framerate);
        }
        ImGui::End();
    }

  protected:
    void InitElement() override {}
    void UpdateElement() override {}
    void DrawElement() override {}
};

class SssvMenuWindow final : public Ship::GuiWindow {
  public:
    SssvMenuWindow()
        : Ship::GuiWindow("", false, "SSSV Menu", ImVec2(0, 0),
                          ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                              ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                              ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking) {
    }

    void ForceVisible(bool visible) {
        GuiWindow::SetVisibility(visible);
    }

    void Draw() override {
        if (!IsVisible()) return;
        switch (g_ui.mode) {
            case UI_PROGRESS:
                draw_progress();
                break;
            case UI_NO_ROM:
                draw_startup_choice("ROM not found", "Rescan", "Exit");
                break;
            case UI_ERROR:
                draw_startup_choice("Could not prepare game data", "Retry", "Exit");
                break;
            case UI_HIDDEN:
            default:
                draw_menu();
                break;
        }
    }

  protected:
    /* Visibility is owned by startup screens and the R3 handler; external
       Gui::ToggleVisibility() (Escape/GamepadBack shortcuts) is ignored so
       the menu stays hidden on every launch and toggles only via R3. */
    void SetVisibility(bool visible) override { (void)visible; }

    void InitElement() override {
        register_and_validate_settings();
    }
    void UpdateElement() override {}
    void DrawElement() override {}

  private:
    static void draw_progress() {
        ImGuiIO& io = ImGui::GetIO();
        const float w = std::min(std::max(io.DisplaySize.x * 0.68f, 520.0f), 980.0f);
        ImGui::SetNextWindowPos(ImVec2((io.DisplaySize.x - w) * 0.5f, io.DisplaySize.y * 0.34f),
                                ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(w, 0.0f), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.94f);
        if (ImGui::Begin("SSSV startup progress", nullptr,
                         ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                             ImGuiWindowFlags_NoNav)) {
            ImGui::TextUnformatted("SSSV-NX");
            ImGui::Separator();
            ImGui::TextUnformatted("Preparing game data");
            if (g_ui.total > 0) {
                const float frac = (float)g_ui.done / (float)g_ui.total;
                char overlay[96];
                std::snprintf(overlay, sizeof(overlay), "%u / %u", (unsigned)g_ui.done,
                              (unsigned)g_ui.total);
                ImGui::ProgressBar(frac, ImVec2(-FLT_MIN, 0.0f), overlay);
            } else {
                ImGui::TextUnformatted("Working...");
            }
            ImGui::Text("Phase: %s", g_ui.phase);
            if (g_ui.detail[0] != '\0') {
                ImGui::TextWrapped("%s", g_ui.detail);
            }
        }
        ImGui::End();
    }

    static void draw_startup_choice(const char* title, const char* primary, const char* secondary) {
        ImGuiIO& io = ImGui::GetIO();
        const float w = std::min(std::max(io.DisplaySize.x * 0.62f, 560.0f), 900.0f);
        ImGui::SetNextWindowPos(ImVec2((io.DisplaySize.x - w) * 0.5f, io.DisplaySize.y * 0.24f),
                                ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(w, 0.0f), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.96f);
        if (ImGui::Begin("SSSV startup notice", nullptr,
                         ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking)) {
            ImGui::TextUnformatted(title);
            ImGui::Separator();
            ImGui::TextWrapped("%s", g_ui.problem[0] != '\0' ? g_ui.problem : "Unknown problem");
            if (g_ui.mode == UI_NO_ROM) {
                ImGui::Spacing();
                ImGui::TextWrapped("Put a US 1.0 Space Station Silicon Valley ROM (.z64, .v64 or .n64, "
                                   "any filename) in sdmc:/switch/sssv-game/ and select Rescan. "
                                   "Discovery scans that folder and the launch directory non-recursively.");
                ImGui::TextWrapped("Expected SHA-256: B125BF0D...6F9BA473 (8 MiB, US 1.0).");
            }
            ImGui::Spacing();
            ImGui::Separator();
            if (ImGui::IsWindowAppearing()) {
                ImGui::SetKeyboardFocusHere();
            }
            if (ImGui::Button(primary, ImVec2(260.0f, 0.0f))) {
                g_ui.action = 1;
            }
            ImGui::SameLine();
            if (ImGui::Button(secondary, ImVec2(260.0f, 0.0f))) {
                g_ui.action = 2;
            }
        }
        ImGui::End();
    }

    static void draw_confirm_popup() {
        static const char* kPopupId = "Confirm##sssv_confirm";
        if (g_ui.open_confirm) {
            ImGui::OpenPopup(kPopupId);
            g_ui.open_confirm = false;
        }
        if (!ImGui::BeginPopupModal(kPopupId, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            if (g_ui.confirm != CONFIRM_NONE && !ImGui::IsPopupOpen(kPopupId)) {
                g_ui.confirm = CONFIRM_NONE;
            }
            return;
        }
        const char* body = "";
        const char* confirm_label = "Confirm";
        switch (g_ui.confirm) {
            case CONFIRM_REBUILD:
                body = "Rebuild the asset archive from the verified ROM on the next startup?\n"
                       "The rebuild checks the ROM again, creates a new archive transactionally and "
                       "does not touch save files.";
                confirm_label = "Schedule rebuild";
                break;
            case CONFIRM_RESTORE_ALL:
                body = "Restore all SSSV-NX menu settings to their defaults?\n"
                       "Most settings apply immediately; an archive rebuild request is cancelled.";
                confirm_label = "Restore defaults";
                break;
            case CONFIRM_RESTORE_CONTROLS:
                body = "Restore control settings to defaults (stick deadzone 25%)?\n"
                       "Controller mappings stay as configured; menu/C-Up button roles are unchanged.";
                confirm_label = "Restore controls";
                break;
            case CONFIRM_RESTORE_AUDIO:
                body = "Restore audio defaults (master/music/SFX 100%, unmuted)?";
                confirm_label = "Restore audio";
                break;
            default:
                body = "Confirm?";
                break;
        }
        ImGui::TextUnformatted(body);
        ImGui::Spacing();
        if (ImGui::Button(confirm_label, ImVec2(240.0f, 0.0f))) {
            if (g_ui.confirm == CONFIRM_REBUILD) {
                set_cvar_int(kCvarRebuild, 1);
                mark_saved();
            } else if (g_ui.confirm == CONFIRM_RESTORE_ALL) {
                for (const SettingSpec& s : kSpecs) set_cvar_int(s.name, s.def);
                set_cvar_int(kCvarLowResLegacy, cvar_int(kCvarRenderMode, 0));
                apply_audio_gains_now();
                apply_deadzone_now();
                apply_graphics_now();
                g_ui.category = 0;
                mark_saved();
            } else if (g_ui.confirm == CONFIRM_RESTORE_CONTROLS) {
                set_cvar_int(kCvarDeadzone, 25);
                apply_deadzone_now();
                mark_saved();
            } else if (g_ui.confirm == CONFIRM_RESTORE_AUDIO) {
                set_cvar_int(kCvarAudioMaster, 100);
                set_cvar_int(kCvarAudioMusic, 100);
                set_cvar_int(kCvarAudioSfx, 100);
                set_cvar_int(kCvarAudioMuted, 0);
                apply_audio_gains_now();
                mark_saved();
            }
            g_ui.confirm = CONFIRM_NONE;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(200.0f, 0.0f))) {
            g_ui.confirm = CONFIRM_NONE;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    static void draw_menu() {
        ImGuiIO& io = ImGui::GetIO();
        const float scale = (float)clamp_int(cvar_int(kCvarMenuScale, 100), 75, 150) / 100.0f;
        const float opacity = (float)clamp_int(cvar_int(kCvarMenuOpacity, 92), 50, 100) / 100.0f;
        const float w = std::min(std::max(io.DisplaySize.x * 0.84f * scale, 640.0f), io.DisplaySize.x - 40.0f);
        const float h = std::min(std::max(io.DisplaySize.y * 0.84f * scale, 440.0f), io.DisplaySize.y - 40.0f);
        const ImVec2 pos((io.DisplaySize.x - w) * 0.5f, (io.DisplaySize.y - h) * 0.5f);
        ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(opacity);
        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoBringToFrontOnFocus;
        if (!ImGui::Begin("SSSV Control Panel###sssv_menu", nullptr, flags)) {
            ImGui::End();
            return;
        }
        ImGui::SetWindowFontScale(scale);
        ImGui::TextUnformatted("SPACE STATION SILICON VALLEY - SSSV-NX");
        ImGui::Separator();
        const float footer = cvar_int(kCvarShowDiag, 0) ? 64.0f : 28.0f;
        const float body_h = std::max(ImGui::GetContentRegionAvail().y - footer, 120.0f);
        const float sidebar_w = std::max(std::min(w * 0.27f, 300.0f), 190.0f);
        ImGui::BeginChild("##sidebar", ImVec2(sidebar_w, body_h), true);
        if (g_ui.focus_first) {
            ImGui::SetKeyboardFocusHere();
            g_ui.focus_first = false;
        }
        for (int i = 0; i < kCategoryCount; ++i) {
            const bool selected = (g_ui.category == i);
            if (selected) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            }
            if (ImGui::Button(kCategories[i], ImVec2(-FLT_MIN, 0.0f))) {
                g_ui.category = i;
            }
            if (selected) ImGui::PopStyleColor();
        }
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("##content", ImVec2(0.0f, body_h), true);
        draw_category();
        ImGui::EndChild();
        if (cvar_int(kCvarShowDiag, 0)) {
            ImGui::Separator();
            ImGui::Text("Build %s | assets %u | archive v%u | ROM %s",
                        SSSVNX_BUILD_ID, (unsigned)g_ui.data.asset_count,
                        (unsigned)g_ui.data.archive_version,
                        g_ui.data.rom_sha[0] ? g_ui.data.rom_sha : "unverified");
            ImGui::TextUnformatted("R3 toggles this menu; D-Pad/Left Stick navigate; A activates; "
                                   "B cancels (when offered).");
        } else {
            ImGui::TextUnformatted("R3: close menu");
        }
        draw_confirm_popup();
        ImGui::End();
    }

    static void draw_category() {
        Ship::ConsoleVariable* c = cvars();
        if (c == nullptr) {
            ImGui::TextUnformatted("Settings subsystem unavailable.");
            return;
        }
        switch (g_ui.category) {
            case 0: { /* AUDIO */
                ImGui::TextUnformatted("AUDIO");
                ImGui::Separator();
                int master = clamp_int(c->GetInteger(kCvarAudioMaster, 100), 0, 100);
                int music = clamp_int(c->GetInteger(kCvarAudioMusic, 100), 0, 100);
                int sfx = clamp_int(c->GetInteger(kCvarAudioSfx, 100), 0, 100);
                int muted = clamp_int(c->GetInteger(kCvarAudioMuted, 0), 0, 1);
                if (ImGui::SliderInt("Master volume", &master, 0, 100, "%d%%")) {
                    c->SetInteger(kCvarAudioMaster, master);
                    apply_audio_gains_now();
                    mark_dirty();
                }
                if (ImGui::IsItemDeactivatedAfterEdit() && g_ui.dirty) mark_saved();
                if (ImGui::SliderInt("Music volume", &music, 0, 100, "%d%%")) {
                    c->SetInteger(kCvarAudioMusic, music);
                    apply_audio_gains_now();
                    mark_dirty();
                }
                if (ImGui::IsItemDeactivatedAfterEdit() && g_ui.dirty) mark_saved();
                if (ImGui::SliderInt("Sound effects volume", &sfx, 0, 100, "%d%%")) {
                    c->SetInteger(kCvarAudioSfx, sfx);
                    apply_audio_gains_now();
                    mark_dirty();
                }
                if (ImGui::IsItemDeactivatedAfterEdit() && g_ui.dirty) mark_saved();
                bool mute_bool = muted != 0;
                if (ImGui::Checkbox("Mute all audio##mute", &mute_bool)) {
                    c->SetInteger(kCvarAudioMuted, mute_bool ? 1 : 0);
                    apply_audio_gains_now();
                    mark_saved();
                }
                if (ImGui::Button("Restore audio defaults...", ImVec2(320.0f, 0.0f))) {
                    g_ui.confirm = CONFIRM_RESTORE_AUDIO;
                    g_ui.open_confirm = true;
                }
                ImGui::Spacing();
                ImGui::TextWrapped("Speech has no independent bus in the original 2.0I AL audio "
                                   "runtime: newscaster/character speech is mixed through the "
                                   "Sound effects path, so use Sound effects volume for it.");
#if defined(SSSVNX_NATIVE_AUDIO) && SSSVNX_NATIVE_AUDIO
                ImGui::TextWrapped("Audio backend: original 2.0I AL runtime, 32 kHz stereo S16.");
#else
                ImGui::TextWrapped("Audio backend: disabled in this build (SSSVNX_NATIVE_AUDIO=OFF).");
#endif
                break;
            }
            case 1: { /* GRAPHICS */
                ImGui::TextUnformatted("GRAPHICS");
                ImGui::Separator();
                int show_fps = clamp_int(c->GetInteger(kCvarShowFps, 0), 0, 1);
                bool fps_bool = show_fps != 0;
                if (ImGui::Checkbox("Show FPS counter", &fps_bool)) {
                    c->SetInteger(kCvarShowFps, fps_bool ? 1 : 0);
                    mark_saved();
                }
                ImGui::Spacing();
                ImGui::TextUnformatted("Internal render resolution");
                int mode = clamp_int(c->GetInteger(kCvarRenderMode, 0), 0, 3);
                static const char* const kModes[] = {
                    "Native / automatic (recommended)",
                    "N64 320x240",
                    "240p widescreen",
                    "480p widescreen",
                };
                for (int i = 0; i < 4; ++i) {
                    if (ImGui::RadioButton(kModes[i], mode == i)) {
                        mode = i;
                        c->SetInteger(kCvarRenderMode, mode);
                        apply_graphics_now();
                        mark_saved();
                    }
                }
                ImGui::Spacing();
                ImGui::TextWrapped("The render resolution mode is the existing Fast3D option and "
                                   "applies immediately to the next frame. Aspect policy and "
                                   "renderer shaders are unchanged.");
                break;
            }
            case 2: { /* CONTROLS */
                ImGui::TextUnformatted("CONTROLS");
                ImGui::Separator();
                int dz = clamp_int(c->GetInteger(kCvarDeadzone, 25), 0, 50);
                if (ImGui::SliderInt("Stick deadzone", &dz, 0, 50, "%d%%")) {
                    c->SetInteger(kCvarDeadzone, dz);
                    apply_deadzone_now();
                    mark_dirty();
                }
                if (ImGui::IsItemDeactivatedAfterEdit() && g_ui.dirty) mark_saved();
                ImGui::Spacing();
                ImGui::TextUnformatted("Controller layout");
                ImGui::TextWrapped("A/B/X/Y: N64 A/B + C-right/C-left; R: C-down; L: N64 L; "
                                   "ZR/ZL: N64 R/Z; Plus: Start; Minus+ZR: exit application.");
                ImGui::TextWrapped("Right stick: camera / Free Look; Left stick: movement.");
                ImGui::TextWrapped("R3 (right stick click): open/close this menu (held presses toggle once). "
                                   "L3 (left stick click): C-Up, replacing the R3 C-Up mapping so the "
                                   "menu button never leaks into gameplay.");
                ImGui::Spacing();
                ImGui::TextUnformatted("Menu navigation");
                ImGui::TextWrapped("D-Pad or Left Stick moves focus; A activates/toggles; Left/Right "
                                   "adjusts sliders and choices; B closes dialogs; R3 closes the menu.");
                ImGui::Spacing();
                if (ImGui::Button("Restore control defaults...", ImVec2(320.0f, 0.0f))) {
                    g_ui.confirm = CONFIRM_RESTORE_CONTROLS;
                    g_ui.open_confirm = true;
                }
                break;
            }
            case 3: { /* INTERFACE */
                ImGui::TextUnformatted("INTERFACE");
                ImGui::Separator();
                int scale = clamp_int(c->GetInteger(kCvarMenuScale, 100), 75, 150);
                if (ImGui::SliderInt("Menu scale", &scale, 75, 150, "%d%%")) {
                    c->SetInteger(kCvarMenuScale, scale);
                    mark_dirty();
                }
                if (ImGui::IsItemDeactivatedAfterEdit() && g_ui.dirty) mark_saved();
                int opacity = clamp_int(c->GetInteger(kCvarMenuOpacity, 92), 50, 100);
                if (ImGui::SliderInt("Panel opacity", &opacity, 50, 100, "%d%%")) {
                    c->SetInteger(kCvarMenuOpacity, opacity);
                    mark_dirty();
                }
                if (ImGui::IsItemDeactivatedAfterEdit() && g_ui.dirty) mark_saved();
                int diag = clamp_int(c->GetInteger(kCvarShowDiag, 0), 0, 1);
                bool diag_bool = diag != 0;
                if (ImGui::Checkbox("Show diagnostics footer", &diag_bool)) {
                    c->SetInteger(kCvarShowDiag, diag_bool ? 1 : 0);
                    mark_saved();
                }
                ImGui::Spacing();
                ImGui::TextWrapped("Menu scale and opacity apply immediately. Settings are stored "
                                   "in sssv-native.json through libultraship Config/CVar; values "
                                   "are clamped to valid ranges and persisted only when changed or "
                                   "committed.");
                break;
            }
            case 4: { /* GAME DATA */
                ImGui::TextUnformatted("GAME DATA");
                ImGui::Separator();
                ImGui::TextWrapped("ROM: %s", g_ui.data.rom_path[0] ? g_ui.data.rom_path : "(unknown)");
                ImGui::TextWrapped("Revision: US 1.0 (8 MiB), byte order %s",
                                   g_ui.data.rom_order[0] ? g_ui.data.rom_order : "canonical z64");
                ImGui::TextWrapped("Verified SHA-256: %s",
                                   g_ui.data.rom_sha[0] ? g_ui.data.rom_sha : "(unavailable)");
                ImGui::Spacing();
                ImGui::TextWrapped("Archive: %s", g_ui.data.archive_path[0] ? g_ui.data.archive_path
                                                                             : "(unavailable)");
                ImGui::Text("Format version: %u | entries: %u | size: %.2f MiB",
                            (unsigned)g_ui.data.archive_version, (unsigned)g_ui.data.asset_count,
                            (double)g_ui.data.archive_bytes / (1024.0 * 1024.0));
                ImGui::Text("Validation: %s%s%s",
                            g_ui.data.archive_valid ? "valid (CRC + manifest + ROM identity)" : "not validated",
                            g_ui.data.rebuilt ? " | rebuilt from ROM this launch" : " | loaded from archive",
                            g_ui.data.recovered_backup ? " | backup restored" : "");
                ImGui::Spacing();
                const int scheduled = cvar_int(kCvarRebuild, 0);
                if (scheduled) {
                    ImGui::TextUnformatted("Rebuild is scheduled for the next startup.");
                }
                if (ImGui::Button("Rebuild archive on next startup...", ImVec2(420.0f, 0.0f))) {
                    g_ui.confirm = CONFIRM_REBUILD;
                    g_ui.open_confirm = true;
                }
                ImGui::Spacing();
                ImGui::TextWrapped("Rebuild extracts the original data from the verified ROM again "
                                   "and replaces the local O2R archive transactionally (temp file -> "
                                   "verify -> backup/promote). Save files are never touched.");
                break;
            }
            case 5: { /* ABOUT */
                ImGui::TextUnformatted("ABOUT");
                ImGui::Separator();
                ImGui::TextUnformatted("Space Station Silicon Valley - native Nintendo Switch port");
                ImGui::TextWrapped("Build: %s", SSSVNX_BUILD_ID);
                ImGui::TextWrapped("Pinned game source (mkst/sssv): %s", SSSVNX_SSSV_PIN);
                ImGui::TextWrapped("Pinned SDK (Hellsing/libultraship-nx): %s", SSSVNX_LUS_PIN);
                ImGui::Spacing();
                ImGui::TextWrapped("Credits: Space Station Silicon Valley was developed by DMA Design "
                                   "and published by Take-Two Interactive. This port compiles the "
                                   "community decompilation (mkst/sssv), hosts it on libultraship-nx "
                                   "(Fast3D/deko3d, ImGui, ControlDeck, audio/config), and uses the "
                                   "original US 1.0 ROM supplied by the player for game data.");
                ImGui::TextWrapped("No game data or commercial ROM content is distributed with this "
                                   "application. A locally generated O2R archive caches extracted data.");
                break;
            }
            case 6: { /* SETTINGS */
                ImGui::TextUnformatted("SETTINGS");
                ImGui::Separator();
                ImGui::TextWrapped("Settings version: %d", c->GetInteger(kCvarVersion, 1));
                ImGui::Spacing();
                if (ImGui::Button("Restore all settings to defaults...", ImVec2(420.0f, 0.0f))) {
                    g_ui.confirm = CONFIRM_RESTORE_ALL;
                    g_ui.open_confirm = true;
                }
                ImGui::Spacing();
                ImGui::TextUnformatted("Restart notes");
                ImGui::TextWrapped("- Audio, controls (deadzone), interface scale/opacity and render "
                                   "resolution apply immediately.");
                ImGui::TextWrapped("- Archive rebuild is scheduled for the next startup; the current "
                                   "session keeps using the already loaded data.");
                ImGui::TextWrapped("- Restoring defaults cancels a pending rebuild and resets all "
                                   "SSSV-NX menu settings; save files and controller mappings are "
                                   "not modified.");
                break;
            }
            default:
                break;
        }
    }
};

std::shared_ptr<SssvMenuWindow> g_menu;
std::shared_ptr<SssvHudWindow> g_hud;
bool g_initialized = false;

}  // namespace

extern "C" int sssv_gui_init(void) {
    if (g_initialized) return 0;
    Ship::Context* c = ctx();
    if (c == nullptr || c->GetWindow() == nullptr || c->GetWindow()->GetGui() == nullptr) {
        return -1;
    }
    auto gui = c->GetWindow()->GetGui();
    g_menu = std::make_shared<SssvMenuWindow>();
    g_hud = std::make_shared<SssvHudWindow>();
    gui->AddGuiWindow(g_hud);
    gui->SetMenu(g_menu);
    if (sssv_native_input_preinit() != 0) {
        gui->RemoveGuiWindow(g_hud);
        if (gui->GetMenu() == g_menu) gui->SetMenu(nullptr);
        g_menu.reset();
        g_hud.reset();
        return -1;
    }
    g_ui.mode = UI_HIDDEN;
    g_ui.game_started = false;
    g_ui.action = 0;
    g_ui.confirm = CONFIRM_NONE;
    g_ui.open_confirm = false;
    g_ui.dirty = false;
    g_initialized = true;
    return 0;
}

extern "C" void sssv_gui_shutdown(void) {
    if (!g_initialized) return;
    Ship::Context* c = ctx();
    if (g_ui.dirty && c != nullptr && c->GetConsoleVariables() != nullptr) {
        c->GetConsoleVariables()->Save();
        g_ui.dirty = false;
    }
    if (c != nullptr && c->GetWindow() != nullptr && c->GetWindow()->GetGui() != nullptr) {
        auto gui = c->GetWindow()->GetGui();
        if (g_hud) gui->RemoveGuiWindow(g_hud);
        if (g_menu && gui->GetMenu() == g_menu) gui->SetMenu(nullptr);
    }
    g_menu.reset();
    g_hud.reset();
    g_initialized = false;
}

extern "C" int sssv_gui_tick(void) {
    Ship::Context* c = ctx();
    if (c == nullptr || c->GetWindow() == nullptr) return -1;
    auto window = std::dynamic_pointer_cast<Fast::Fast3dWindow>(c->GetWindow());
    if (window == nullptr) return -1;
    auto gui = window->GetGui();
    if (gui == nullptr) return -1;
    window->HandleEvents();
    sssv_native_input_pump();
    if (!window->IsRunning()) return 1;
    if (auto mouse = window->GetMouseStateManager()) mouse->StartFrame();
    gui->StartDraw();
    window->StartFrame();
    window->RunGuiOnly();
    gui->EndDraw();
    window->EndFrame();
    return 0;
}

extern "C" void sssv_gui_show_progress(const char* phase, uint32_t completed,
                                      uint32_t total, const char* detail) {
    g_ui.mode = UI_PROGRESS;
    copy_text(g_ui.phase, sizeof(g_ui.phase), phase != nullptr ? phase : "working");
    copy_text(g_ui.detail, sizeof(g_ui.detail), detail != nullptr ? detail : "");
    g_ui.done = completed;
    g_ui.total = total;
    if (g_menu) g_menu->ForceVisible(true);
}

extern "C" void sssv_gui_show_no_rom(const char* problem) {
    g_ui.mode = UI_NO_ROM;
    copy_text(g_ui.problem, sizeof(g_ui.problem), problem != nullptr ? problem : "ROM not found");
    g_ui.action = 0;
    if (g_menu) g_menu->ForceVisible(true);
}

extern "C" void sssv_gui_show_error(const char* problem) {
    g_ui.mode = UI_ERROR;
    copy_text(g_ui.problem, sizeof(g_ui.problem), problem != nullptr ? problem : "unknown error");
    g_ui.action = 0;
    if (g_menu) g_menu->ForceVisible(true);
}

extern "C" void sssv_gui_begin_gameplay(void) {
    g_ui.mode = UI_HIDDEN;
    g_ui.game_started = true;
    g_ui.action = 0;
    g_ui.confirm = CONFIRM_NONE;
    g_ui.open_confirm = false;
    if (g_menu) g_menu->ForceVisible(false);
    apply_audio_gains_now();
    apply_deadzone_now();
    apply_graphics_now();
}

extern "C" int sssv_gui_startup_action(void) {
    return g_ui.action;
}

extern "C" void sssv_gui_clear_startup_action(void) {
    g_ui.action = 0;
}

extern "C" void sssv_gui_set_game_data(const char* rom_path, const char* rom_sha256,
                                       const char* rom_order, const char* archive_path,
                                       uint32_t archive_version, uint32_t asset_count,
                                       uint64_t archive_bytes, int archive_valid,
                                       int rebuilt, int recovered_backup) {
    copy_text(g_ui.data.rom_path, sizeof(g_ui.data.rom_path), rom_path);
    copy_text(g_ui.data.rom_sha, sizeof(g_ui.data.rom_sha), rom_sha256);
    copy_text(g_ui.data.rom_order, sizeof(g_ui.data.rom_order), rom_order);
    copy_text(g_ui.data.archive_path, sizeof(g_ui.data.archive_path), archive_path);
    g_ui.data.archive_version = archive_version;
    g_ui.data.asset_count = asset_count;
    g_ui.data.archive_bytes = archive_bytes;
    g_ui.data.archive_valid = archive_valid;
    g_ui.data.rebuilt = rebuilt;
    g_ui.data.recovered_backup = recovered_backup;
}

extern "C" int sssv_gui_request_toggle(void) {
    if (!g_initialized || !g_menu) return 0;
    if (!g_ui.game_started || g_ui.mode != UI_HIDDEN) return 0;
    if (g_ui.confirm != CONFIRM_NONE || g_ui.open_confirm) return 0;
    const bool next = !g_menu->IsVisible();
    if (!next && g_ui.dirty) mark_saved();
    g_menu->ForceVisible(next);
    if (next) g_ui.focus_first = true;
    return next ? 1 : 0;
}

extern "C" int sssv_gui_menu_visible(void) {
    return g_menu && g_menu->IsVisible() ? 1 : 0;
}

extern "C" int sssv_gui_gameplay_active(void) {
    return g_ui.game_started && g_ui.mode == UI_HIDDEN ? 1 : 0;
}

extern "C" int sssv_gui_game_input_allowed(void) {
    return sssv_gui_gameplay_active() && !(g_menu && g_menu->IsVisible()) ? 1 : 0;
}

extern "C" void sssv_gui_apply_audio_settings(void) {
    register_and_validate_settings();
    apply_audio_gains_now();
    apply_deadzone_now();
    apply_graphics_now();
}

extern "C" int sssv_gui_take_rebuild_request(int clear_after_read) {
    Ship::ConsoleVariable* c = cvars();
    if (c == nullptr) return 0;
    const int requested = c->GetInteger(kCvarRebuild, 0) != 0 ? 1 : 0;
    if (requested && clear_after_read) {
        c->SetInteger(kCvarRebuild, 0);
        c->Save();
    }
    return requested;
}
