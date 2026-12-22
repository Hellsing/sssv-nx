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
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <imgui.h>
#include <ship/Context.h>
#include <ship/config/Config.h>
#include <ship/config/ConsoleVariable.h>
#include <ship/controller/controldeck/ControlDeck.h>
#include <ship/controller/controldevice/controller/Controller.h>
#include <ship/controller/controldevice/controller/ControllerStick.h>
#include <ship/window/gui/Gui.h>
#include <ship/window/gui/GuiWindow.h>
#include <fast/Fast3dWindow.h>
#include <libultraship/bridge/consolevariablebridge.h>

#include "controller_bridge.h"
#include "platform.h"
#include "sssvnx_paths.h"
#include "sssvnx_audio_hooks.h"
#include "sssvnx_archive.h"
#include "sssvnx_mods.h"
#include "sssv_embedded_notices.h"
#if defined(SSSVNX_WITH_LIBULTRASHIP) && SSSVNX_WITH_LIBULTRASHIP
#include "hd_textures.h"
#endif

#ifndef SSSVNX_BUILD_ID
#define SSSVNX_BUILD_ID "m04a-native-bringup"
#endif
#ifndef SSSVNX_DISPLAY_VERSION
#define SSSVNX_DISPLAY_VERSION "0.1.0-m04a"
#endif
#ifndef SSSVNX_SSSV_PIN
#define SSSVNX_SSSV_PIN "unknown"
#endif
#ifndef SSSVNX_LUS_PIN
#define SSSVNX_LUS_PIN "unknown"
#endif

namespace {

constexpr const char* kCvarVersion = "sssv.settings.version";
constexpr int kSettingsVersion = 2; /* v2: SDK-default deadzone 20% migration */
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
constexpr const char* kCvarModTitleButtons = "sssv.mods.titleScreenButtons";
constexpr const char* kCvarModSkipStartup = "sssv.mods.skipStartup";
constexpr const char* kCvarModAnimalDetail = "sssv.mods.animalDetail";
constexpr const char* kCvarModFastForward = "sssv.mods.fastForward";
constexpr const char* kCvarModFastForwardMode = "sssv.mods.fastForwardMode";
constexpr const char* kCvarModFastForwardBinding = "sssv.mods.fastForwardBinding";
constexpr const char* kCvarModHdWorld = "sssv.mods.hdWorld";
constexpr const char* kCvarModHdInterface = "sssv.mods.hdInterface";
constexpr const char* kCvarModHdText = "sssv.mods.hdText";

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
    "MODS",
};
constexpr int kCategoryCount = 8;

struct GameDataView {
    char rom_path[512] = "";
    char rom_sha[96] = "";
    char rom_order[24] = "";
    char archive_path[512] = "";
    uint32_t archive_version = 0;
    uint32_t asset_count = 0;
    uint32_t archive_entry_count = 0;
    uint64_t archive_file_size = 0;
    uint64_t payload_bytes = 0;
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
    int notices_page = 0;
    int confirm = CONFIRM_NONE;
    bool open_confirm = false;
    int focus_region = 0; /* 0 sidebar, 1 content */
    int content_index[kCategoryCount] = {};
    int modal_focus_confirm = 0; /* 0 Cancel (safe default), 1 Confirm */
    bool modal_vertical = false;
    bool nav_left = false;
    bool nav_right = false;
    bool nav_accept = false;
    /* Edge-only Left/Right for discrete choice rows: holding a direction
       across a long frame (e.g. first HD texture load) must not repeat-toggle
       a binary choice back to its previous value. */
    bool nav_left_edge = false;
    bool nav_right_edge = false;
    bool scroll_to_focus = false;
    bool content_scroll_reset = false;
    bool suppress_content_input = false;
    bool startup_focus_pending = false;
    float last_menu_scale = -1.0f;
    float content_scroll_y = 0.0f;
    bool dirty = false;
    bool save_pending = false;
    GameDataView data;
    /* Bounded diagnostic markers. Main-thread only: emitted from GUI draw,
       startup screens, input handling and init/shutdown on the main thread.
       Reset on init so shutdown/re-init cannot suppress the first marker. */
    int confirm_markers = 0;
    int settings_markers = 0;
    int state_markers = 0;
    char last_state[320] = "";
};

constexpr const char* kConfirmPopupId = "Confirm##sssv_confirm";
constexpr int kCategoryAbout = 5;
constexpr int kCategoryMods = 7;
constexpr size_t kNoticesPageChars = 1500;

struct NoticePage {
    const char* begin;
    const char* end;
};

const std::vector<NoticePage>& notice_pages() {
    static const std::vector<NoticePage> pages = []() {
        std::vector<NoticePage> out;
        const size_t total = sizeof(kSssvThirdPartyNotices) - 1;
        size_t pos = 0;
        while (pos < total) {
            size_t end = pos + kNoticesPageChars;
            if (end >= total) {
                end = total;
            } else {
                size_t nl = end;
                while (nl > pos && kSssvThirdPartyNotices[nl] != '\n') --nl;
                if (nl > pos) end = nl + 1;
            }
            out.push_back({kSssvThirdPartyNotices + pos,
                           kSssvThirdPartyNotices + end});
            pos = end;
        }
        if (out.empty()) {
            out.push_back({kSssvThirdPartyNotices, kSssvThirdPartyNotices});
        }
        return out;
    }();
    return pages;
}

int content_item_count(int category) {
    static constexpr int kCounts[kCategoryCount] = { 5, 5, 2, 3, 1, 1, 1, 9 };
    if (category < 0 || category >= kCategoryCount) return 0;
    return kCounts[category];
}

bool key_pressed_repeat(ImGuiKey a, ImGuiKey b) {
    return ImGui::IsKeyPressed(a, true) || ImGui::IsKeyPressed(b, true);
}

bool any_adjust_key_down() {
    return ImGui::IsKeyDown(ImGuiKey_GamepadDpadLeft) ||
           ImGui::IsKeyDown(ImGuiKey_GamepadDpadRight) ||
           ImGui::IsKeyDown(ImGuiKey_GamepadLStickLeft) ||
           ImGui::IsKeyDown(ImGuiKey_GamepadLStickRight);
}

void draw_focus_outline() {
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    const ImGuiStyle& st = ImGui::GetStyle();
    const float pad = 2.0f;
    ImGui::GetWindowDrawList()->AddRect(
        ImVec2(min.x - pad, min.y - pad), ImVec2(max.x + pad, max.y + pad),
        IM_COL32(255, 205, 80, 255), st.FrameRounding, 0,
        std::max(2.0f, st.FramePadding.y * 0.30f));
}

/* Wrap an arbitrary (possibly unbroken) UTF-8 string to max_width pixels by
   inserting explicit newlines.  Used for button labels where ImGui does not
   wrap the label automatically. */
std::string wrap_text_for_width(const char* text, float max_width) {
    std::string out;
    if (text == nullptr) return out;
    if (max_width < 1.0f) max_width = 1.0f;
    const char* p = text;
    while (*p != '\0') {
        if (*p == '\n') {
            out.push_back('\n');
            ++p;
            continue;
        }
        const char* start = p;
        const char* q = p;
        const char* last_space = nullptr;
        std::string line;
        while (*q != '\0' && *q != '\n') {
            unsigned char c = static_cast<unsigned char>(*q);
            size_t len = 1;
            if (c >= 0xF0) len = 4;
            else if (c >= 0xE0) len = 3;
            else if (c >= 0xC0) len = 2;
            size_t remaining = std::strlen(q);
            if (len > remaining) len = remaining;
            std::string next = line;
            next.append(q, len);
            if (!line.empty() && ImGui::CalcTextSize(next.c_str()).x > max_width) break;
            if (*q == ' ') last_space = q;
            line = next;
            q += len;
        }
        if (q == start) {
            /* Extreme narrow width: always consume one byte to make progress. */
            line.assign(p, 1);
            q = p + 1;
        }
        if (*q != '\0' && *q != '\n' && last_space != nullptr &&
            last_space > start) {
            out.append(start, static_cast<size_t>(last_space - start));
            out.push_back('\n');
            p = last_space + 1; /* skip the space replaced by the line break */
        } else {
            out.append(start, static_cast<size_t>(q - start));
            if (*q == '\n') {
                out.push_back('\n');
                p = q + 1;
            } else if (*q != '\0') {
                out.push_back('\n');
                p = q;
            } else {
                p = q;
            }
        }
    }
    return out;
}

bool g_in_content_panel = false;

float menu_content_avail_x() {
    float avail = ImGui::GetContentRegionAvail().x;
    if (g_in_content_panel) {
        avail -= ImGui::GetStyle().ScrollbarSize;
    }
    return std::max(8.0f, avail);
}

void ensure_last_item_visible() {
    const ImVec2 wp = ImGui::GetWindowPos();
    const ImVec2 ws = ImGui::GetWindowSize();
    const ImVec2 rmin = ImGui::GetItemRectMin();
    const ImVec2 rmax = ImGui::GetItemRectMax();
    const ImGuiStyle& st = ImGui::GetStyle();
    const float pad = st.WindowPadding.y + 4.0f;
    const float top = wp.y + pad;
    const float bottom = wp.y + ws.y - pad;
    if (rmin.y < top) {
        ImGui::SetScrollHereY(0.0f);
    } else if (rmax.y > bottom) {
        ImGui::SetScrollHereY(1.0f);
    }
}

bool draw_wrapped_button(const char* label, const char* id, bool full_width,
                         bool wrap) {
    const ImGuiStyle& st = ImGui::GetStyle();
    const float avail = menu_content_avail_x();
    const float max_w = std::max(20.0f, avail);
    const float pad_x = st.FramePadding.x;
    std::string visual = label != nullptr ? label : "";
    float text_w = ImGui::CalcTextSize(visual.c_str()).x;
    if (wrap && text_w > max_w - pad_x * 2.0f) {
        visual = wrap_text_for_width(label, std::max(20.0f, max_w - pad_x * 2.0f));
        text_w = ImGui::CalcTextSize(visual.c_str()).x;
    }
    std::string full = visual + "##" + (id != nullptr ? id : visual);
    ImVec2 size;
    if (full_width) {
        size = ImVec2(-FLT_MIN, 0.0f);
    } else {
        float w = text_w + pad_x * 2.0f;
        if (w > max_w) w = max_w;
        const float min_w = std::min(max_w, ImGui::GetFrameHeight() * 1.6f);
        if (w < min_w) w = min_w;
        size = ImVec2(w, 0.0f);
    }
    return ImGui::Button(full.c_str(), size);
}

void draw_text_wrapped(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    va_list ap2;
    va_copy(ap2, ap);
    char stack_buf[512];
    stack_buf[0] = '\0';
    stack_buf[sizeof(stack_buf) - 1] = '\0';
    const int needed = std::vsnprintf(stack_buf, sizeof(stack_buf), fmt, ap);
    va_end(ap);
    std::string storage;
    const char* text = stack_buf;
    if (needed < 0) {
        text = "";
    } else if (needed >= (int)sizeof(stack_buf)) {
        storage.resize((size_t)needed + 1);
        if (std::vsnprintf(&storage[0], storage.size(), fmt, ap2) < 0) {
            storage.clear();
        }
        text = storage.c_str();
    }
    va_end(ap2);
    stack_buf[sizeof(stack_buf) - 1] = '\0';
    const float avail = menu_content_avail_x();
    const float wrap_w = std::max(8.0f, avail - 2.0f);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap_w);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
}

void draw_section_heading(const char* title) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.82f, 0.45f, 1.0f));
    draw_text_wrapped("%s", title);
    ImGui::PopStyleColor();
    ImGui::Separator();
}

bool draw_slider_row(const char* label, const char* id, int* value, int lo, int hi,
                     const char* fmt, bool focused) {
    ImGui::PushID(id);
    if (focused) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.87f, 0.58f, 1.0f));
    draw_text_wrapped("%s", label);
    if (focused) ImGui::PopStyleColor();
    ImGui::SetNextItemWidth(menu_content_avail_x());
    const bool changed = ImGui::SliderInt("##value", value, lo, hi, fmt);
    ImGui::PopID();
    return changed;
}

bool draw_checkbox_row(const char* label, const char* id, bool* value, bool focused) {
    const ImGuiStyle& st = ImGui::GetStyle();
    const float box = ImGui::GetFrameHeight();
    const float avail = menu_content_avail_x();
    const float inner = st.ItemInnerSpacing.x;
    const float label_w = ImGui::CalcTextSize(label).x;
    ImGui::PushID(id);
    if (focused) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.87f, 0.58f, 1.0f));
    bool changed = false;
    if (box + inner + label_w <= avail) {
        changed = ImGui::Checkbox(label, value);
    } else {
        ImGui::BeginGroup();
        changed = ImGui::Checkbox("##cb", value);
        ImGui::SameLine(0.0f, inner);
        {
            const float rest = std::max(8.0f, menu_content_avail_x() - 1.0f);
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + rest);
            ImGui::TextUnformatted(label);
            ImGui::PopTextWrapPos();
        }
        ImGui::EndGroup();
    }
    if (focused) ImGui::PopStyleColor();
    ImGui::PopID();
    return changed;
}

bool draw_radio_row(const char* label, const char* id, bool active, bool focused) {
    const ImGuiStyle& st = ImGui::GetStyle();
    const float box = ImGui::GetFrameHeight();
    const float avail = menu_content_avail_x();
    const float inner = st.ItemInnerSpacing.x;
    const float label_w = ImGui::CalcTextSize(label).x;
    ImGui::PushID(id);
    if (focused) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.87f, 0.58f, 1.0f));
    bool clicked = false;
    if (box + inner + label_w <= avail) {
        clicked = ImGui::RadioButton(label, active);
    } else {
        ImGui::BeginGroup();
        clicked = ImGui::RadioButton("##rb", active);
        ImGui::SameLine(0.0f, inner);
        {
            const float rest = std::max(8.0f, menu_content_avail_x() - 1.0f);
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + rest);
            ImGui::TextUnformatted(label);
            ImGui::PopTextWrapPos();
        }
        ImGui::EndGroup();
    }
    if (focused) ImGui::PopStyleColor();
    ImGui::PopID();
    return clicked;
}

bool draw_content_button(const char* label, const char* id) {
    return draw_wrapped_button(label, id, false, true);
}

UiState g_ui;

void emit_gui_state();
void emit_gui_settings();
const char* category_token(int category);
const char* confirm_token(int confirm);

void open_confirm_action(int action) {
    g_ui.confirm = action;
    g_ui.open_confirm = true;
    g_ui.modal_focus_confirm = 0; /* safe default: Cancel */
}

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

const char* category_token(int category) {
    static const char* const kTokens[kCategoryCount] = {
        "AUDIO", "GRAPHICS", "CONTROLS", "INTERFACE",
        "GAMEDATA", "ABOUT", "SETTINGS", "MODS",
    };
    if (category < 0 || category >= kCategoryCount) return "UNKNOWN";
    return kTokens[category];
}

const char* confirm_token(int confirm) {
    switch (confirm) {
        case CONFIRM_REBUILD: return "rebuild";
        case CONFIRM_RESTORE_ALL: return "restore-all";
        case CONFIRM_RESTORE_CONTROLS: return "restore-controls";
        case CONFIRM_RESTORE_AUDIO: return "restore-audio";
        default: return "none";
    }
}

void emit_gui_confirm(int confirm, const char* result, bool confirm_focused) {
    if (g_ui.confirm_markers >= 64) return;
    ++g_ui.confirm_markers;
    std::printf("SSSV_NATIVE_GUI_CONFIRM name=%s result=%s focus=%s\n",
                confirm_token(confirm), result,
                confirm_focused ? "confirm" : "cancel");
    std::fflush(stdout);
}

void emit_gui_settings() {
    if (g_ui.settings_markers >= 128) return;
    ++g_ui.settings_markers;
    std::printf("SSSV_NATIVE_GUI_SETTINGS version=%d master=%d music=%d sfx=%d "
                "muted=%d fps=%d mode=%d deadzone=%d scale=%d opacity=%d "
                "diag=%d rebuild=%d\n",
                cvar_int(kCvarVersion, 0), cvar_int(kCvarAudioMaster, 100),
                cvar_int(kCvarAudioMusic, 100), cvar_int(kCvarAudioSfx, 100),
                cvar_int(kCvarAudioMuted, 0), cvar_int(kCvarShowFps, 0),
                cvar_int(kCvarRenderMode, 0), cvar_int(kCvarDeadzone, 20),
                cvar_int(kCvarMenuScale, 100), cvar_int(kCvarMenuOpacity, 92),
                cvar_int(kCvarShowDiag, 0), cvar_int(kCvarRebuild, 0));
    std::fflush(stdout);
}

void mark_dirty() {
    g_ui.dirty = true;
}

void mark_saved() {
    g_ui.dirty = false;
    g_ui.save_pending = true;
    Ship::Context* c = ctx();
    if (c != nullptr && c->GetWindow() != nullptr && c->GetWindow()->GetGui() != nullptr) {
        c->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
    }
    emit_gui_settings();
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
    /* One authoritative analog deadzone: the SDK ControllerStick circular
       deadzone.  Do NOT write GlobalSDLDeviceSettings::StickAxisThreshold,
       which is an independent SDL axis-to-button trigger threshold.  Use the
       non-saving setter so live slider movement does not touch the SD card;
       the persisted app CVar and CVar store are committed once on release. */
    const int dz = clamp_int(cvar_int(kCvarDeadzone, 20), 0, 50);
    auto deck = c->GetControlDeck();
    for (uint8_t port = 0; port < 4; ++port) {
        auto controller = deck->GetControllerByPort(port);
        if (controller == nullptr) continue;
        auto left = controller->GetLeftStick();
        auto right = controller->GetRightStick();
        if (left != nullptr && left->GetDeadzonePercentage() != (uint8_t)dz) {
            left->SetDeadzone((uint8_t)dz, false);
        }
        if (right != nullptr && right->GetDeadzonePercentage() != (uint8_t)dz) {
            right->SetDeadzone((uint8_t)dz, false);
        }
    }
}

void apply_graphics_now() {
    const int mode = clamp_int(cvar_int(kCvarRenderMode, 0), 0, 3);
    if (cvar_int(kCvarLowResLegacy, 0) != mode) {
        set_cvar_int(kCvarLowResLegacy, mode);
    }
}

void apply_mods_now() {
    SssvModsSnapshot snapshot{};
    snapshot.title_buttons = (uint8_t)clamp_int(
        cvar_int(kCvarModTitleButtons, SSSV_MODS_DEFAULT_TITLE_BUTTONS), 0, 1);
    snapshot.startup_skip = (uint8_t)clamp_int(
        cvar_int(kCvarModSkipStartup, SSSV_MODS_DEFAULT_SKIP_STARTUP), 0, 2);
    snapshot.skip_cutscene = 0;
    snapshot.animal_detail = (uint8_t)clamp_int(
        cvar_int(kCvarModAnimalDetail, SSSV_MODS_DEFAULT_ANIMAL_DETAIL), 0, 1);
    const int ff_choice = clamp_int(
        cvar_int(kCvarModFastForward, SSSV_MODS_DEFAULT_FAST_FORWARD_CHOICE), 0, 2);
    snapshot.fast_forward_rate = ff_choice == 1
        ? SSSV_MODS_FF_2X
        : (ff_choice == 2 ? SSSV_MODS_FF_4X : SSSV_MODS_FF_OFF);
    snapshot.fast_forward_mode = (uint8_t)clamp_int(
        cvar_int(kCvarModFastForwardMode, SSSV_MODS_DEFAULT_FAST_FORWARD_MODE), 0, 1);
    snapshot.fast_forward_binding = (uint8_t)clamp_int(
        cvar_int(kCvarModFastForwardBinding, SSSV_MODS_DEFAULT_FAST_FORWARD_BINDING), 0, 1);
    snapshot.hd_world = (uint8_t)clamp_int(
        cvar_int(kCvarModHdWorld, SSSV_MODS_DEFAULT_HD), 0, 1);
    snapshot.hd_interface = (uint8_t)clamp_int(
        cvar_int(kCvarModHdInterface, SSSV_MODS_DEFAULT_HD), 0, 1);
    snapshot.hd_text = (uint8_t)clamp_int(
        cvar_int(kCvarModHdText, SSSV_MODS_DEFAULT_HD), 0, 1);
    sssv_native_mods_set_snapshot(&snapshot);
#if defined(SSSVNX_WITH_LIBULTRASHIP) && SSSVNX_WITH_LIBULTRASHIP
    uint32_t hd_mask = 0u;
    if (snapshot.hd_world != 0u) hd_mask |= SSSV_HD_CAT_WORLD;
    if (snapshot.hd_interface != 0u) {
        hd_mask |= SSSV_HD_CAT_HUD | SSSV_HD_CAT_MENU | SSSV_HD_CAT_TITLE;
    }
    if (snapshot.hd_text != 0u) hd_mask |= SSSV_HD_CAT_FONT;
    sssv_native_hd_request(hd_mask);
#endif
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
    {kCvarDeadzone, 20, 0, 50},
    {kCvarMenuScale, 100, 75, 150},
    {kCvarMenuOpacity, 92, 50, 100},
    {kCvarShowDiag, 0, 0, 1},
    {kCvarRebuild, 0, 0, 1},
    {kCvarModTitleButtons, SSSV_MODS_DEFAULT_TITLE_BUTTONS, 0, 1},
    {kCvarModSkipStartup, SSSV_MODS_DEFAULT_SKIP_STARTUP, 0, 2},
    {kCvarModAnimalDetail, SSSV_MODS_DEFAULT_ANIMAL_DETAIL, 0, 1},
    {kCvarModFastForward, SSSV_MODS_DEFAULT_FAST_FORWARD_CHOICE, 0, 2},
    {kCvarModFastForwardMode, SSSV_MODS_DEFAULT_FAST_FORWARD_MODE, 0, 1},
    {kCvarModFastForwardBinding, SSSV_MODS_DEFAULT_FAST_FORWARD_BINDING, 0, 1},
    {kCvarModHdWorld, SSSV_MODS_DEFAULT_HD, 0, 1},
    {kCvarModHdInterface, SSSV_MODS_DEFAULT_HD, 0, 1},
    {kCvarModHdText, SSSV_MODS_DEFAULT_HD, 0, 1},
};

void register_and_validate_settings() {
    Ship::ConsoleVariable* c = cvars();
    if (c == nullptr) return;
    bool repaired = false;
    const int version = c->GetInteger(kCvarVersion, 0);
    if (version == 1) {
        /* Migrate v1 configs: unchanged old 25% default becomes the
           SDK default 20%; explicit user values are preserved. */
        if (c->GetInteger(kCvarDeadzone, 25) == 25) {
            c->SetInteger(kCvarDeadzone, 20);
        }
        c->SetInteger(kCvarVersion, kSettingsVersion);
        repaired = true;
    } else if (version != kSettingsVersion) {
        for (const SettingSpec& s : kSpecs) {
            c->SetInteger(s.name, s.def);
        }
        c->SetInteger(kCvarVersion, kSettingsVersion);
        repaired = true;
    }
    for (const SettingSpec& s : kSpecs) {
        c->RegisterInteger(s.name, s.def);
        const int value = c->GetInteger(s.name, s.def);
        const int clamped = clamp_int(value, s.lo, s.hi);
        if (clamped != value) {
            /* Optional mod settings fall back to the current-behavior default
               when out of range, never to a more invasive boundary value. */
            const bool is_mod = std::strncmp(s.name, "sssv.mods.", 10) == 0;
            c->SetInteger(s.name, is_mod ? s.def : clamped);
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
    apply_mods_now();
    if (repaired) {
        /* Single startup write only when migrating/clamping invalid values. */
        c->Save();
    }
    emit_gui_settings();
}

void CloseMenuSafely();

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
        const bool show_fps = cvar_int(kCvarShowFps, 0) != 0;
        const int ff_speed = sssv_native_mods_fast_forward_speed();
        const bool show_ff = ff_speed > 1;
        if (!show_fps && !show_ff) return;
        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav |
            ImGuiWindowFlags_NoFocusOnAppearing |
            ImGuiWindowFlags_NoBringToFrontOnFocus |
            ImGuiWindowFlags_AlwaysAutoResize;
        float y = 14.0f;
        if (show_fps) {
            ImGuiIO& io = ImGui::GetIO();
            ImGui::SetNextWindowPos(ImVec2(14.0f, y), ImGuiCond_Always);
            ImGui::SetNextWindowBgAlpha(0.45f);
            ImGui::Begin("SSSV FPS", nullptr, flags);
            ImGui::Text("FPS: %.1f", io.Framerate);
            y = ImGui::GetWindowPos().y + ImGui::GetWindowSize().y + 6.0f;
            ImGui::End();
        }
        if (show_ff) {
            ImGui::SetNextWindowPos(ImVec2(14.0f, y), ImGuiCond_Always);
            ImGui::SetNextWindowBgAlpha(0.45f);
            ImGui::Begin("SSSV FF", nullptr, flags);
            ImGui::Text("FF %dx", ff_speed);
            ImGui::End();
        }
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
        if (!IsVisible()) {
            /* If the menu was dismissed (e.g. R3) while a confirmation popup
               was open, cancel/close the modal without accepting anything. */
            if ((g_ui.confirm == CONFIRM_NONE || !g_ui.open_confirm) &&
                ImGui::IsPopupOpen(kConfirmPopupId)) {
                if (ImGui::BeginPopupModal(kConfirmPopupId, nullptr,
                                           ImGuiWindowFlags_NoSavedSettings |
                                               ImGuiWindowFlags_NoMove)) {
                    ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                }
            }
            return;
        }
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
    static std::string describe_startup_problem(UiMode mode, const char* problem) {
        const char* text = problem != nullptr ? problem : "";
        if (mode == UI_NO_ROM) {
            if (std::strstr(text, "missing") != nullptr ||
                std::strstr(text, "not-found") != nullptr) {
                return "No US 1.0 ROM was found. Put a Space Station Silicon "
                       "Valley ROM (.z64, .v64 or .n64, any filename) in "
                       "sdmc:/switch/sssv-game/ and select Rescan.";
            }
            if (std::strstr(text, "sha256") != nullptr ||
                std::strstr(text, "corrupt") != nullptr) {
                return "The ROM does not match the supported US 1.0 revision "
                       "(wrong region/revision or corrupted). Replace it with a "
                       "verified US 1.0 ROM and select Rescan.";
            }
            if (std::strstr(text, "pi-header") != nullptr ||
                std::strstr(text, "order") != nullptr) {
                return "The file has no valid N64 ROM header. Use a .z64, .v64 "
                       "or .n64 image of Space Station Silicon Valley (US 1.0), "
                       "then select Rescan.";
            }
            if (std::strstr(text, "size") != nullptr) {
                return "The ROM is not the expected 8 MiB US 1.0 image. Check the "
                       "file and select Rescan.";
            }
            if (std::strstr(text, "open") != nullptr ||
                std::strstr(text, "read") != nullptr ||
                std::strstr(text, "seek") != nullptr ||
                std::strstr(text, "rewind") != nullptr) {
                return "The ROM could not be opened or read. Check the SD card "
                       "and permissions, then select Rescan.";
            }
            if (std::strstr(text, "alloc") != nullptr ||
                std::strstr(text, "argument") != nullptr) {
                return "The ROM could not be loaded (memory or launch-argument "
                       "problem). Check the file and select Rescan.";
            }
            return "The ROM could not be verified. Check the file in "
                   "sdmc:/switch/sssv-game/ and select Rescan, or select Exit.";
        }
        if (std::strstr(text, "archive-path-conflict") != nullptr ||
            std::strstr(text, "archive-dir-conflict") != nullptr) {
            return "A file or folder conflicts with the cache path "
                   "sdmc:/switch/sssv-game/cache. Move or rename it (no user "
                   "files were changed), then select Retry.";
        }
        if (std::strstr(text, "archive-write") != nullptr ||
            std::strstr(text, "archive-open") != nullptr ||
            std::strstr(text, "archive-dir-create") != nullptr ||
            std::strstr(text, "archive-temp-name") != nullptr ||
            std::strstr(text, "archive-read") != nullptr ||
            std::strstr(text, "archive-seek") != nullptr ||
            std::strstr(text, "promote-") != nullptr) {
            return "The local asset archive could not be written. Check free "
                   "space and write permissions on the SD card, then select "
                   "Retry. ROM and save files are never modified.";
        }
        if (std::strstr(text, "archive-rom-mismatch") != nullptr ||
            std::strstr(text, "manifest") != nullptr ||
            std::strstr(text, "zip") != nullptr ||
            std::strstr(text, "archive-size") != nullptr ||
            std::strstr(text, "archive-too-large") != nullptr) {
            return "The local asset archive is invalid or damaged. Select Retry "
                   "to rebuild it safely from the verified ROM; save files are "
                   "not touched.";
        }
        return "The game data could not be prepared. Select Retry to try again "
               "or Exit to close the application.";
    }

    static void draw_progress() {
        ImGuiIO& io = ImGui::GetIO();
        const ImGuiStyle& st = ImGui::GetStyle();
        const float margin = std::max(16.0f, st.WindowPadding.x * 0.9f);
        const float max_w = std::max(160.0f, io.DisplaySize.x - margin * 2.0f);
        const float w = std::min(max_w, std::max(io.DisplaySize.x * 0.74f,
                                                 std::min(max_w, 360.0f)));
        const float x = std::max(margin, (io.DisplaySize.x - w) * 0.5f);
        const float y = std::max(margin, io.DisplaySize.y * 0.30f);
        ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(w, 0.0f), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.94f);
        if (ImGui::Begin("SSSV startup progress", nullptr,
                         ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                             ImGuiWindowFlags_NoNav)) {
            draw_text_wrapped("SSSV-NX");
            ImGui::Separator();
            draw_text_wrapped("Preparing game data");
            if (g_ui.total > 0) {
                const float frac = (float)g_ui.done / (float)g_ui.total;
                char overlay[96];
                std::snprintf(overlay, sizeof(overlay), "%u / %u", (unsigned)g_ui.done,
                              (unsigned)g_ui.total);
                ImGui::ProgressBar(frac, ImVec2(-FLT_MIN, 0.0f), overlay);
            } else {
                draw_text_wrapped("Working...");
            }
            draw_text_wrapped("Phase: %s", g_ui.phase);
            if (g_ui.detail[0] != '\0') {
                draw_text_wrapped("%s", g_ui.detail);
            }
        }
        ImGui::End();
    }

    static void draw_startup_choice(const char* title, const char* primary, const char* secondary) {
        ImGuiIO& io = ImGui::GetIO();
        const ImGuiStyle& st = ImGui::GetStyle();
        const float margin = std::max(16.0f, st.WindowPadding.x * 0.9f);
        const float max_w = std::max(200.0f, io.DisplaySize.x - margin * 2.0f);
        const float w = std::min(max_w, std::max(io.DisplaySize.x * 0.86f,
                                                 std::min(max_w, 420.0f)));
        const float x = std::max(margin, (io.DisplaySize.x - w) * 0.5f);
        const float y = std::max(margin, io.DisplaySize.y * 0.20f);
        ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(w, 0.0f), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.96f);
        if (ImGui::Begin("SSSV startup notice", nullptr,
                         ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking)) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.82f, 0.45f, 1.0f));
            draw_text_wrapped("%s", title);
            ImGui::PopStyleColor();
            ImGui::Separator();
            const std::string friendly =
                describe_startup_problem(g_ui.mode, g_ui.problem);
            draw_text_wrapped("%s", friendly.c_str());
            if (g_ui.mode == UI_NO_ROM) {
                draw_text_wrapped("Supported: US 1.0 (8 MiB), .z64/.v64/.n64, expected "
                                  "SHA-256 B125BF0D...6F9BA473.");
            }
            if (g_ui.problem[0] != '\0') {
                ImGui::Spacing();
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.72f, 0.76f, 0.82f, 1.0f));
                draw_text_wrapped("Details: %s", g_ui.problem);
                ImGui::PopStyleColor();
            }
            ImGui::Spacing();
            ImGui::Separator();
            if (ImGui::IsWindowAppearing() || g_ui.startup_focus_pending) {
                ImGui::SetKeyboardFocusHere();
                /* SetKeyboardFocusHere() submits ImGuiNavMoveFlags_NoSetNavCursorVisible;
                   explicitly make the default primary action visible so the first
                   gamepad A press activates it without a preliminary direction. */
                ImGui::SetNavCursorVisible(true);
                g_ui.startup_focus_pending = false;
            }
            const float avail = ImGui::GetContentRegionAvail().x;
            const float pad_x = st.FramePadding.x;
            const float primary_w = ImGui::CalcTextSize(primary).x + pad_x * 2.0f;
            const float secondary_w = ImGui::CalcTextSize(secondary).x + pad_x * 2.0f;
            const float min_w = ImGui::GetFrameHeight() * 1.8f;
            const float bw1 = std::max(primary_w, min_w);
            const float bw2 = std::max(secondary_w, min_w);
            const bool side_by_side = bw1 + st.ItemSpacing.x + bw2 <= avail;
            if (side_by_side) {
                if (ImGui::Button(primary, ImVec2(bw1, 0.0f))) g_ui.action = 1;
                ImGui::SameLine();
                if (ImGui::Button(secondary, ImVec2(bw2, 0.0f))) g_ui.action = 2;
            } else {
                if (ImGui::Button(primary, ImVec2(-FLT_MIN, 0.0f))) g_ui.action = 1;
                if (ImGui::Button(secondary, ImVec2(-FLT_MIN, 0.0f))) g_ui.action = 2;
            }
        }
        ImGui::End();
        emit_gui_state();
    }

    static void perform_confirm_action() {
        if (g_ui.confirm == CONFIRM_REBUILD) {
            set_cvar_int(kCvarRebuild, 1);
            mark_saved();
        } else if (g_ui.confirm == CONFIRM_RESTORE_ALL) {
            for (const SettingSpec& s : kSpecs) set_cvar_int(s.name, s.def);
            set_cvar_int(kCvarLowResLegacy, cvar_int(kCvarRenderMode, 0));
            apply_audio_gains_now();
            apply_deadzone_now();
            apply_graphics_now();
            apply_mods_now();
            g_ui.category = 0;
            g_ui.focus_region = 0;
            mark_saved();
        } else if (g_ui.confirm == CONFIRM_RESTORE_CONTROLS) {
            set_cvar_int(kCvarDeadzone, 20);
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
    }

    static void draw_confirm_popup() {
        const ImGuiIO& io = ImGui::GetIO();
        const ImGuiStyle& st = ImGui::GetStyle();
        const bool just_opened = g_ui.open_confirm;
        if (just_opened) {
            ImGui::OpenPopup(kConfirmPopupId);
            g_ui.open_confirm = false;
        }
        if (g_ui.confirm == CONFIRM_NONE) {
            if (ImGui::IsPopupOpen(kConfirmPopupId) &&
                ImGui::BeginPopupModal(kConfirmPopupId, nullptr,
                                       ImGuiWindowFlags_NoSavedSettings |
                                           ImGuiWindowFlags_NoMove |
                                           ImGuiWindowFlags_NoNav)) {
                ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            g_ui.modal_vertical = false;
            return;
        }
        const char* body = "";
        const char* confirm_label = "Confirm";
        switch (g_ui.confirm) {
            case CONFIRM_REBUILD:
                body = "Rebuild the asset archive from the verified ROM at next "
                       "startup?\nThe rebuild replaces the local cache "
                       "transactionally; save files are never touched.";
                confirm_label = "Schedule rebuild";
                break;
            case CONFIRM_RESTORE_ALL:
                body = "Restore all SSSV-NX menu settings to defaults?\n"
                       "Most apply immediately; a pending archive rebuild is cancelled.";
                confirm_label = "Restore defaults";
                break;
            case CONFIRM_RESTORE_CONTROLS:
                body = "Restore the stick deadzone to 20%?\n"
                       "Controller mappings and saves are unchanged.";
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
        const float margin = std::max(12.0f, st.WindowPadding.x * 0.8f);
        const float max_w = std::max(220.0f, io.DisplaySize.x - margin * 2.0f);
        const float max_h = std::max(160.0f, io.DisplaySize.y - margin * 2.0f);
        const float desired_w = std::min(
            max_w, std::max(io.DisplaySize.x * 0.62f, ImGui::GetFrameHeight() * 12.0f));
        const float modal_w = std::max(180.0f, desired_w);
        const float wrap_w = std::max(80.0f, modal_w - st.WindowPadding.x * 2.0f - 4.0f);
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f),
                                ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(modal_w, 0.0f),
                                            ImVec2(modal_w, max_h));
        if (!ImGui::BeginPopupModal(kConfirmPopupId, nullptr,
                                    ImGuiWindowFlags_AlwaysAutoResize |
                                        ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoMove |
                                        ImGuiWindowFlags_NoScrollbar |
                                        ImGuiWindowFlags_NoNav)) {
            if (g_ui.confirm != CONFIRM_NONE &&
                !ImGui::IsPopupOpen(kConfirmPopupId)) {
                g_ui.confirm = CONFIRM_NONE;
                g_ui.modal_vertical = false;
            }
            return;
        }
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap_w);
        ImGui::TextUnformatted(body);
        ImGui::PopTextWrapPos();
        ImGui::Spacing();

        /* Spatial button layout: Cancel on the left (safe default), Confirm on
           the right.  Computed from the fixed modal content width, not the
           auto-sized current window region (which is unstable while appearing). */
        const float avail = wrap_w;
        const float pad_x = st.FramePadding.x;
        const float min_btn_w = ImGui::GetFrameHeight() * 1.4f;
        const float cancel_w = std::min(
            avail, std::max(ImGui::CalcTextSize("Cancel").x + pad_x * 2.0f + 4.0f,
                            min_btn_w));
        std::string confirm_visual = confirm_label;
        float confirm_nat = ImGui::CalcTextSize(confirm_visual.c_str()).x +
                            pad_x * 2.0f + 4.0f;
        if (confirm_nat > avail) {
            confirm_visual = wrap_text_for_width(
                confirm_label, std::max(20.0f, avail - pad_x * 2.0f));
            confirm_nat = ImGui::CalcTextSize(confirm_visual.c_str()).x +
                          pad_x * 2.0f + 4.0f;
        }
        float confirm_w = std::min(avail, std::max(confirm_nat, min_btn_w));
        bool vertical = false;
        if (cancel_w + st.ItemSpacing.x + confirm_w > avail) {
            vertical = true;
        }
        g_ui.modal_vertical = vertical;

        bool accept = false;
        bool cancel = false;
        if (!just_opened) {
            const bool up = key_pressed_repeat(ImGuiKey_GamepadDpadUp,
                                               ImGuiKey_GamepadLStickUp);
            const bool down = key_pressed_repeat(ImGuiKey_GamepadDpadDown,
                                                 ImGuiKey_GamepadLStickDown);
            const bool left = key_pressed_repeat(ImGuiKey_GamepadDpadLeft,
                                                 ImGuiKey_GamepadLStickLeft);
            const bool right = key_pressed_repeat(ImGuiKey_GamepadDpadRight,
                                                  ImGuiKey_GamepadLStickRight);
            if (vertical) {
                if (up) g_ui.modal_focus_confirm = 0;
                if (down) g_ui.modal_focus_confirm = 1;
            } else {
                if (left) g_ui.modal_focus_confirm = 0;
                if (right) g_ui.modal_focus_confirm = 1;
            }
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false)) accept = true;
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) ||
                ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                cancel = true;
            }
        }
        const bool confirm_focused = g_ui.modal_focus_confirm != 0;
        bool cancel_clicked =
            ImGui::Button("Cancel##sssv_cancel", ImVec2(cancel_w, 0.0f));
        if (!confirm_focused) draw_focus_outline();
        if (!vertical) ImGui::SameLine();
        std::string confirm_full = confirm_visual + "##sssv_confirm_yes";
        bool confirm_clicked =
            ImGui::Button(confirm_full.c_str(), ImVec2(confirm_w, 0.0f));
        if (confirm_focused) draw_focus_outline();
        if (confirm_clicked || (accept && confirm_focused)) {
            emit_gui_confirm(g_ui.confirm, "accepted", confirm_focused);
            perform_confirm_action();
            g_ui.confirm = CONFIRM_NONE;
            g_ui.modal_focus_confirm = 0;
            g_ui.modal_vertical = false;
            ImGui::CloseCurrentPopup();
        } else if (cancel_clicked || cancel || (accept && !confirm_focused)) {
            emit_gui_confirm(g_ui.confirm, "cancelled", confirm_focused);
            g_ui.confirm = CONFIRM_NONE;
            g_ui.modal_focus_confirm = 0;
            g_ui.modal_vertical = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    static bool content_focused(int index) {
        return g_ui.focus_region == 1 &&
               g_ui.content_index[g_ui.category] == index;
    }

    static bool take_accept() {
        bool value = g_ui.nav_accept;
        g_ui.nav_accept = false;
        return value;
    }

    static bool take_left() {
        bool value = g_ui.nav_left;
        g_ui.nav_left = false;
        return value;
    }

    static bool take_right() {
        bool value = g_ui.nav_right;
        g_ui.nav_right = false;
        return value;
    }

    static bool take_left_edge() {
        bool value = g_ui.nav_left_edge;
        g_ui.nav_left_edge = false;
        return value;
    }

    static bool take_right_edge() {
        bool value = g_ui.nav_right_edge;
        g_ui.nav_right_edge = false;
        return value;
    }

    static void handle_sidebar_navigation() {
        if (g_ui.confirm != CONFIRM_NONE || g_ui.open_confirm) return;
        if (g_ui.focus_region != 0) return;
        const bool up = key_pressed_repeat(ImGuiKey_GamepadDpadUp,
                                           ImGuiKey_GamepadLStickUp);
        const bool down = key_pressed_repeat(ImGuiKey_GamepadDpadDown,
                                             ImGuiKey_GamepadLStickDown);
        const bool right = key_pressed_repeat(ImGuiKey_GamepadDpadRight,
                                              ImGuiKey_GamepadLStickRight);
        const bool accept = ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false);
        const bool back = ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) ||
                          ImGui::IsKeyPressed(ImGuiKey_Escape, false);
        const int old_category = g_ui.category;
        if (up) {
            g_ui.category = (g_ui.category + kCategoryCount - 1) % kCategoryCount;
            g_ui.scroll_to_focus = true;
        }
        if (down) {
            g_ui.category = (g_ui.category + 1) % kCategoryCount;
            g_ui.scroll_to_focus = true;
        }
        if (g_ui.category != old_category) {
            g_ui.content_index[g_ui.category] = 0;
            g_ui.content_scroll_reset = true;
        }
        if (right || accept) {
            if (content_item_count(g_ui.category) > 0) {
                g_ui.focus_region = 1;
                g_ui.scroll_to_focus = true;
                g_ui.suppress_content_input = true;
            }
        }
        if (back) {
            CloseMenuSafely();
        }
    }

    /* Called inside the content child so scrolling values belong to it. */
    static void handle_content_navigation() {
        if (g_ui.confirm != CONFIRM_NONE || g_ui.open_confirm) return;
        if (g_ui.focus_region != 1) return;
        if (g_ui.suppress_content_input) {
            g_ui.suppress_content_input = false;
            return;
        }
        const int count = content_item_count(g_ui.category);
        if (count <= 0) {
            g_ui.focus_region = 0;
            return;
        }
        const bool up = key_pressed_repeat(ImGuiKey_GamepadDpadUp,
                                           ImGuiKey_GamepadLStickUp);
        const bool down = key_pressed_repeat(ImGuiKey_GamepadDpadDown,
                                             ImGuiKey_GamepadLStickDown);
        const bool left = key_pressed_repeat(ImGuiKey_GamepadDpadLeft,
                                             ImGuiKey_GamepadLStickLeft);
        const bool right = key_pressed_repeat(ImGuiKey_GamepadDpadRight,
                                              ImGuiKey_GamepadLStickRight);
        const bool left_edge =
            ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft, false) ||
            ImGui::IsKeyPressed(ImGuiKey_GamepadLStickLeft, false);
        const bool right_edge =
            ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight, false) ||
            ImGui::IsKeyPressed(ImGuiKey_GamepadLStickRight, false);
        const bool accept = ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false);
        const bool back = ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) ||
                          ImGui::IsKeyPressed(ImGuiKey_Escape, false);
        int& index = g_ui.content_index[g_ui.category];
        if (index < 0 || index >= count) index = 0;
        const float step = ImGui::GetTextLineHeightWithSpacing() * 1.5f;
        const float scroll_y = ImGui::GetScrollY();
        const float max_y = ImGui::GetScrollMaxY();
        if (g_ui.category == kCategoryAbout) {
            /* ABOUT is read-only: content focus scrolls the panel and
               Left/Right turns pages of the embedded third-party notices. */
            const int page_count = (int)notice_pages().size();
            int page = g_ui.notices_page;
            if (page < 0) page = 0;
            if (page >= page_count) page = page_count - 1;
            if (left && page > 0) {
                --page;
                ImGui::SetScrollY(0.0f);
            }
            if (right && page < page_count - 1) {
                ++page;
                ImGui::SetScrollY(0.0f);
            }
            g_ui.notices_page = page;
            if (up || down) {
                float next = scroll_y + (down ? step : -step);
                if (next < 0.0f) next = 0.0f;
                if (next > max_y) next = max_y;
                ImGui::SetScrollY(next);
            }
            g_ui.scroll_to_focus = false;
        } else {
            if (up) {
                if (index == 0 && scroll_y > 0.5f) {
                    ImGui::SetScrollY(std::max(0.0f, scroll_y - step));
                } else {
                    index = (index + count - 1) % count;
                    g_ui.scroll_to_focus = true;
                }
            }
            if (down) {
                if (index == count - 1 && scroll_y < max_y - 0.5f) {
                    ImGui::SetScrollY(std::min(max_y, scroll_y + step));
                } else {
                    index = (index + 1) % count;
                    g_ui.scroll_to_focus = true;
                }
            }
            if (left) g_ui.nav_left = true;
            if (right) g_ui.nav_right = true;
            if (left_edge) g_ui.nav_left_edge = true;
            if (right_edge) g_ui.nav_right_edge = true;
            if (accept) g_ui.nav_accept = true;
        }
        if (back) {
            g_ui.focus_region = 0;
            g_ui.scroll_to_focus = true;
        }
    }

    static void draw_menu() {
        ImGuiIO& io = ImGui::GetIO();
        const float scale =
            (float)clamp_int(cvar_int(kCvarMenuScale, 100), 75, 150) / 100.0f;
        const float opacity =
            (float)clamp_int(cvar_int(kCvarMenuOpacity, 92), 50, 100) / 100.0f;
        g_ui.nav_left = false;
        g_ui.nav_right = false;
        g_ui.nav_accept = false;
        g_ui.nav_left_edge = false;
        g_ui.nav_right_edge = false;
        handle_sidebar_navigation();
        const ImGuiStyle base = ImGui::GetStyle();
        const float frame_scale = scale;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                            ImVec2(base.WindowPadding.x * frame_scale,
                                   base.WindowPadding.y * frame_scale));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                            ImVec2(base.FramePadding.x * frame_scale,
                                   base.FramePadding.y * frame_scale));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                            ImVec2(base.ItemSpacing.x * frame_scale,
                                   base.ItemSpacing.y * frame_scale));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing,
                            ImVec2(base.ItemInnerSpacing.x * frame_scale,
                                   base.ItemInnerSpacing.y * frame_scale));
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize,
                            base.ScrollbarSize * frame_scale);
        ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize,
                            std::max(4.0f, base.GrabMinSize * frame_scale));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding,
                            base.FrameRounding * frame_scale);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding,
                            base.ChildRounding * frame_scale);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding,
                            base.PopupRounding * frame_scale);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.055f, 0.075f, 0.105f, 0.72f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.24f, 0.31f, 0.41f, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_Separator, ImVec4(0.25f, 0.32f, 0.42f, 0.85f));

        const float margin = 20.0f; /* screen-edge inset; content sizes use ImGui metrics */
        const float max_w = std::max(160.0f, io.DisplaySize.x - margin * 2.0f);
        const float max_h = std::max(160.0f, io.DisplaySize.y - margin * 2.0f);
        const float min_w = std::min(max_w, std::max(320.0f, io.DisplaySize.x * 0.55f));
        const float min_h = std::min(max_h, std::max(260.0f, io.DisplaySize.y * 0.52f));
        const float w = std::clamp(io.DisplaySize.x * 0.84f * frame_scale, min_w, max_w);
        const float h = std::clamp(io.DisplaySize.y * 0.84f * frame_scale, min_h, max_h);
        const ImVec2 pos((io.DisplaySize.x - w) * 0.5f, (io.DisplaySize.y - h) * 0.5f);
        ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(opacity);
        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoBringToFrontOnFocus |
            ImGuiWindowFlags_NoNav;
        if (!ImGui::Begin("SSSV Control Panel###sssv_menu", nullptr, flags)) {
            ImGui::End();
            ImGui::PopStyleColor(3);
            ImGui::PopStyleVar(9);
            return;
        }
        ImGui::SetWindowFontScale(frame_scale);
        if (g_ui.last_menu_scale >= 0.0f &&
            std::fabs(g_ui.last_menu_scale - frame_scale) > 0.001f) {
            g_ui.scroll_to_focus = true;
        }
        g_ui.last_menu_scale = frame_scale;

        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.82f, 0.45f, 1.0f));
        draw_text_wrapped("SPACE STATION SILICON VALLEY - SSSV-NX");
        ImGui::PopStyleColor();
        ImGui::Separator();

        const bool diag = cvar_int(kCvarShowDiag, 0) != 0;
        std::string footer;
        char diag_line[512];
        if (diag) {
            std::snprintf(diag_line, sizeof(diag_line),
                          "Build %s | assets %u | archive v%u | ROM %s",
                          SSSVNX_BUILD_ID, (unsigned)g_ui.data.asset_count,
                          (unsigned)g_ui.data.archive_version,
                          g_ui.data.rom_sha[0] ? g_ui.data.rom_sha : "unverified");
            footer = diag_line;
            footer += "\n";
            footer += "R3: close/cancel dialog | B: back | A: select | D-Pad: navigate";
        } else {
            footer = "R3: close menu  |  B: back/cancel  |  A: select  |  D-Pad: navigate";
        }
        const ImVec2 header_avail = ImGui::GetContentRegionAvail();
        const float footer_wrap_w = std::max(8.0f, header_avail.x - 2.0f);
        const float footer_text_h =
            ImGui::CalcTextSize(footer.c_str(), nullptr, false, footer_wrap_w).y;
        const float footer_reserved =
            footer_text_h + ImGui::GetStyle().ItemSpacing.y * 4.0f + 4.0f;

        const float body_h = std::max(header_avail.y - footer_reserved, 1.0f);

        const ImGuiStyle& st = ImGui::GetStyle();
        float max_cat_w = 0.0f;
        for (int i = 0; i < kCategoryCount; ++i) {
            max_cat_w = std::max(max_cat_w, ImGui::CalcTextSize(kCategories[i]).x);
        }
        const float outline_pad = 4.0f;
        float sidebar_w = max_cat_w + st.FramePadding.x * 2.0f + outline_pad +
                          st.WindowPadding.x * 2.0f + st.ItemSpacing.x;
        sidebar_w = std::min(sidebar_w, std::max(80.0f, header_avail.x * 0.42f));
        sidebar_w = std::max(sidebar_w,
                             std::min(header_avail.x * 0.25f, 90.0f));
        sidebar_w = std::min(sidebar_w, std::max(40.0f, header_avail.x - 40.0f));

        ImGui::BeginChild("##sidebar", ImVec2(sidebar_w, body_h),
                          ImGuiChildFlags_Border,
                          ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar);
        for (int i = 0; i < kCategoryCount; ++i) {
            const bool selected = (g_ui.category == i);
            const bool focused = g_ui.focus_region == 0 && selected;
            if (selected) {
                ImGui::PushStyleColor(ImGuiCol_Button,
                                      ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            }
            char id[24];
            std::snprintf(id, sizeof(id), "sssv_cat_%d", i);
            const bool clicked =
                draw_wrapped_button(kCategories[i], id, true, true);
            if (selected) ImGui::PopStyleColor();
            if (clicked) {
                if (g_ui.category != i) {
                    g_ui.category = i;
                    g_ui.content_index[i] = 0;
                    g_ui.content_scroll_reset = true;
                }
                g_ui.focus_region = 0;
                g_ui.scroll_to_focus = true;
            }
            if (focused) {
                if (g_ui.scroll_to_focus) {
                    ensure_last_item_visible();
                    g_ui.scroll_to_focus = false;
                }
                draw_focus_outline();
            }
        }
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("##content", ImVec2(0.0f, body_h),
                          ImGuiChildFlags_Border, ImGuiWindowFlags_NoNav);
        if (g_ui.content_scroll_reset) {
            ImGui::SetScrollY(0.0f);
            g_ui.content_scroll_reset = false;
        }
        handle_content_navigation();
        g_in_content_panel = true;
        draw_category();
        g_in_content_panel = false;
        g_ui.content_scroll_y = ImGui::GetScrollY();
        if (g_ui.focus_region == 1 && g_ui.confirm == CONFIRM_NONE &&
            !g_ui.open_confirm) {
            const ImVec2 wp = ImGui::GetWindowPos();
            const ImVec2 ws = ImGui::GetWindowSize();
            ImGui::GetWindowDrawList()->AddRect(
                ImVec2(wp.x + 3.0f, wp.y + 3.0f),
                ImVec2(wp.x + ws.x - 3.0f, wp.y + ws.y - 3.0f),
                IM_COL32(255, 205, 80, 180), st.ChildRounding, 0,
                std::max(1.5f, st.FramePadding.y * 0.22f));
        }
        ImGui::EndChild();

        ImGui::Separator();
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + footer_wrap_w);
        ImGui::TextUnformatted(footer.c_str());
        ImGui::PopTextWrapPos();
        draw_confirm_popup();
        if (g_ui.dirty && !ImGui::IsAnyItemActive() && !any_adjust_key_down()) {
            mark_saved();
        }
        ImGui::End();
        emit_gui_state();
        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar(9);
    }

    static void finish_content_item(bool focused) {
        if (!focused) return;
        if (g_ui.scroll_to_focus) {
            ensure_last_item_visible();
            g_ui.scroll_to_focus = false;
        }
        draw_focus_outline();
    }

    static void draw_category() {
        Ship::ConsoleVariable* c = cvars();
        if (c == nullptr) {
            draw_text_wrapped("Settings subsystem unavailable.");
            return;
        }
        switch (g_ui.category) {
            case 0: { /* AUDIO */
                draw_section_heading("AUDIO");
                {
                    const bool focused = content_focused(0);
                    int master = clamp_int(c->GetInteger(kCvarAudioMaster, 100), 0, 100);
                    int value = master;
                    if (focused && take_left()) value = value > 0 ? value - 1 : 0;
                    if (focused && take_right()) value = value < 100 ? value + 1 : 100;
                    const bool widget_changed =
                        draw_slider_row("Master volume", "master", &value, 0, 100, "%d%%",
                                        focused);
                    if (value != master || widget_changed) {
                        const int clamped = clamp_int(value, 0, 100);
                        if (clamped != master) {
                            c->SetInteger(kCvarAudioMaster, clamped);
                            apply_audio_gains_now();
                            mark_dirty();
                        }
                    }
                    finish_content_item(focused);
                }
                {
                    const bool focused = content_focused(1);
                    int music = clamp_int(c->GetInteger(kCvarAudioMusic, 100), 0, 100);
                    int value = music;
                    if (focused && take_left()) value = value > 0 ? value - 1 : 0;
                    if (focused && take_right()) value = value < 100 ? value + 1 : 100;
                    const bool widget_changed =
                        draw_slider_row("Music volume", "music", &value, 0, 100, "%d%%",
                                        focused);
                    if (value != music || widget_changed) {
                        const int clamped = clamp_int(value, 0, 100);
                        if (clamped != music) {
                            c->SetInteger(kCvarAudioMusic, clamped);
                            apply_audio_gains_now();
                            mark_dirty();
                        }
                    }
                    finish_content_item(focused);
                }
                {
                    const bool focused = content_focused(2);
                    int sfx = clamp_int(c->GetInteger(kCvarAudioSfx, 100), 0, 100);
                    int value = sfx;
                    if (focused && take_left()) value = value > 0 ? value - 1 : 0;
                    if (focused && take_right()) value = value < 100 ? value + 1 : 100;
                    const bool widget_changed =
                        draw_slider_row("Sound effects volume", "sfx", &value, 0, 100,
                                        "%d%%", focused);
                    if (value != sfx || widget_changed) {
                        const int clamped = clamp_int(value, 0, 100);
                        if (clamped != sfx) {
                            c->SetInteger(kCvarAudioSfx, clamped);
                            apply_audio_gains_now();
                            mark_dirty();
                        }
                    }
                    finish_content_item(focused);
                }
                {
                    const bool focused = content_focused(3);
                    int muted = clamp_int(c->GetInteger(kCvarAudioMuted, 0), 0, 1);
                    bool mute_bool = muted != 0;
                    bool toggled = false;
                    if (focused && take_accept()) {
                        mute_bool = !mute_bool;
                        toggled = true;
                    }
                    const bool before_widget = mute_bool;
                    const bool checked = draw_checkbox_row("Mute all audio", "mute",
                                                           &mute_bool, focused);
                    if (checked || mute_bool != before_widget) toggled = true;
                    if (toggled && (mute_bool ? 1 : 0) != muted) {
                        c->SetInteger(kCvarAudioMuted, mute_bool ? 1 : 0);
                        apply_audio_gains_now();
                        mark_saved();
                    }
                    finish_content_item(focused);
                }
                {
                    const bool focused = content_focused(4);
                    const bool clicked =
                        draw_content_button("Restore audio defaults...", "restore_audio");
                    if (clicked || (focused && take_accept())) {
                        open_confirm_action(CONFIRM_RESTORE_AUDIO);
                    }
                    finish_content_item(focused);
                }
                ImGui::Spacing();
                draw_text_wrapped("Sound effects volume also controls voices.");
#if !defined(SSSVNX_NATIVE_AUDIO) || !SSSVNX_NATIVE_AUDIO
                draw_text_wrapped("Audio playback is disabled in this build.");
#endif
                break;
            }
            case 1: { /* GRAPHICS */
                draw_section_heading("GRAPHICS");
                {
                    const bool focused = content_focused(0);
                    int show_fps = clamp_int(c->GetInteger(kCvarShowFps, 0), 0, 1);
                    bool fps_bool = show_fps != 0;
                    bool toggled = false;
                    if (focused && take_accept()) {
                        fps_bool = !fps_bool;
                        toggled = true;
                    }
                    const bool before_widget = fps_bool;
                    const bool checked = draw_checkbox_row("Show FPS counter", "show_fps",
                                                           &fps_bool, focused);
                    if (checked || fps_bool != before_widget) toggled = true;
                    if (toggled && (fps_bool ? 1 : 0) != show_fps) {
                        c->SetInteger(kCvarShowFps, fps_bool ? 1 : 0);
                        mark_saved();
                    }
                    finish_content_item(focused);
                }
                ImGui::Spacing();
                draw_text_wrapped("Internal render resolution");
                int mode = clamp_int(c->GetInteger(kCvarRenderMode, 0), 0, 3);
                static const char* const kModes[] = {
                    "Native / automatic (recommended)",
                    "N64 320x240",
                    "240p widescreen",
                    "480p widescreen",
                };
                for (int i = 0; i < 4; ++i) {
                    const bool focused = content_focused(1 + i);
                    char id[24];
                    std::snprintf(id, sizeof(id), "render_mode_%d", i);
                    const bool clicked = draw_radio_row(kModes[i], id, mode == i, focused);
                    if (clicked || (focused && take_accept())) {
                        if (mode != i) {
                            mode = i;
                            c->SetInteger(kCvarRenderMode, mode);
                            apply_graphics_now();
                            mark_saved();
                        }
                    }
                    finish_content_item(focused);
                }
                ImGui::Spacing();
                draw_text_wrapped("Internal resolution sets how many pixels the game renders "
                                   "before scaling to the display. Native / automatic is recommended; "
                                   "lower modes can run faster but look softer. "
                                   "Changes apply immediately.");
                break;
            }
            case 2: { /* CONTROLS */
                draw_section_heading("CONTROLS");
                {
                    const bool focused = content_focused(0);
                    int dz = clamp_int(c->GetInteger(kCvarDeadzone, 20), 0, 50);
                    int value = dz;
                    if (focused && take_left()) value = value > 0 ? value - 1 : 0;
                    if (focused && take_right()) value = value < 50 ? value + 1 : 50;
                    const bool widget_changed =
                        draw_slider_row("Stick deadzone", "deadzone", &value, 0, 50,
                                        "%d%%", focused);
                    if (value != dz || widget_changed) {
                        const int clamped = clamp_int(value, 0, 50);
                        if (clamped != dz) {
                            c->SetInteger(kCvarDeadzone, clamped);
                            apply_deadzone_now();
                            mark_dirty();
                        }
                    }
                    finish_content_item(focused);
                }
                ImGui::Spacing();
                draw_text_wrapped("Left stick: Move");
                draw_text_wrapped("A / B: N64 A / B");
                draw_text_wrapped("X / Y: C-Right / C-Left");
                draw_text_wrapped("R: C-Down");
                draw_text_wrapped("L3 (left stick click): C-Up");
                draw_text_wrapped("L / ZL / ZR: N64 L / Z / R");
                draw_text_wrapped("+: Start");
                draw_text_wrapped("R3 (right stick click): Open or close settings");
                draw_text_wrapped("Hold Minus and ZR together: Exit the game");
                ImGui::Spacing();
                draw_text_wrapped("Stick deadzone sets how far the stick must move before it "
                                   "registers. Navigate with the D-pad or left stick; A selects, "
                                   "left/right adjusts and B goes back. Changes save automatically.");
                ImGui::Spacing();
                {
                    const bool focused = content_focused(1);
                    const bool clicked =
                        draw_content_button("Restore control defaults...", "restore_controls");
                    if (clicked || (focused && take_accept())) {
                        open_confirm_action(CONFIRM_RESTORE_CONTROLS);
                    }
                    finish_content_item(focused);
                }
                break;
            }
            case 3: { /* INTERFACE */
                draw_section_heading("INTERFACE");
                {
                    const bool focused = content_focused(0);
                    int scale = clamp_int(c->GetInteger(kCvarMenuScale, 100), 75, 150);
                    int value = scale;
                    if (focused && take_left()) value = value > 75 ? value - 1 : 75;
                    if (focused && take_right()) value = value < 150 ? value + 1 : 150;
                    const bool widget_changed =
                        draw_slider_row("Menu scale", "menu_scale", &value, 75, 150,
                                        "%d%%", focused);
                    if (value != scale || widget_changed) {
                        const int clamped = clamp_int(value, 75, 150);
                        if (clamped != scale) {
                            c->SetInteger(kCvarMenuScale, clamped);
                            mark_dirty();
                        }
                    }
                    finish_content_item(focused);
                }
                {
                    const bool focused = content_focused(1);
                    int opacity = clamp_int(c->GetInteger(kCvarMenuOpacity, 92), 50, 100);
                    int value = opacity;
                    if (focused && take_left()) value = value > 50 ? value - 1 : 50;
                    if (focused && take_right()) value = value < 100 ? value + 1 : 100;
                    const bool widget_changed =
                        draw_slider_row("Panel opacity", "menu_opacity", &value, 50, 100,
                                        "%d%%", focused);
                    if (value != opacity || widget_changed) {
                        const int clamped = clamp_int(value, 50, 100);
                        if (clamped != opacity) {
                            c->SetInteger(kCvarMenuOpacity, clamped);
                            mark_dirty();
                        }
                    }
                    finish_content_item(focused);
                }
                {
                    const bool focused = content_focused(2);
                    int diag = clamp_int(c->GetInteger(kCvarShowDiag, 0), 0, 1);
                    bool diag_bool = diag != 0;
                    bool toggled = false;
                    if (focused && take_accept()) {
                        diag_bool = !diag_bool;
                        toggled = true;
                    }
                    const bool before_widget = diag_bool;
                    const bool checked = draw_checkbox_row("Show diagnostics footer",
                                                           "show_diag", &diag_bool, focused);
                    if (checked || diag_bool != before_widget) toggled = true;
                    if (toggled && (diag_bool ? 1 : 0) != diag) {
                        c->SetInteger(kCvarShowDiag, diag_bool ? 1 : 0);
                        mark_saved();
                    }
                    finish_content_item(focused);
                }
                ImGui::Spacing();
                draw_text_wrapped("Menu scale and opacity apply immediately. Changes save "
                                   "automatically to sssv-native.json.");
                break;
            }
            case 4: { /* GAME DATA */
                draw_section_heading("GAME DATA");
                const bool diag = cvar_int(kCvarShowDiag, 0) != 0;
                const bool converted =
                    g_ui.data.rom_order[0] &&
                    std::strcmp(g_ui.data.rom_order, "z64") != 0;
                draw_text_wrapped("ROM: %s",
                                   g_ui.data.rom_sha[0]
                                       ? (converted
                                              ? "verified US 1.0 (8 MiB, byte order converted in memory)"
                                              : "verified US 1.0 (8 MiB)")
                                       : "not verified");
                const char* cache_status = !g_ui.data.archive_valid
                    ? "not validated"
                    : (g_ui.data.rebuilt
                           ? "ready (rebuilt from ROM this launch)"
                           : (g_ui.data.recovered_backup
                                  ? "ready (recovered from backup)"
                                  : "ready (loaded from cache)"));
                draw_text_wrapped("Game data cache: %s", cache_status);
                if (!g_ui.data.archive_valid) {
                    draw_text_wrapped("The game data cache needs to be rebuilt. Use Rebuild archive on next startup below.");
                }
                if (diag) {
                    ImGui::Spacing();
                    draw_text_wrapped("ROM path: %s",
                                       g_ui.data.rom_path[0] ? g_ui.data.rom_path
                                                             : "(unknown)");
                    draw_text_wrapped("ROM byte order: %s",
                                       g_ui.data.rom_order[0] ? g_ui.data.rom_order
                                                              : "canonical z64");
                    draw_text_wrapped("Verified SHA-256:\n%s",
                                       g_ui.data.rom_sha[0] ? g_ui.data.rom_sha
                                                            : "(unavailable)");
                    draw_text_wrapped("Archive path: %s",
                                       g_ui.data.archive_path[0] ? g_ui.data.archive_path
                                                                 : "(unavailable)");
                    draw_text_wrapped("Archive format version: %u (binary manifest %s)",
                                       (unsigned)g_ui.data.archive_version,
                                       SSSVNX_ARCHIVE_MAGIC);
                    draw_text_wrapped("SDK manifest: %s (version %s)",
                                       SSSVNX_ARCHIVE_MANIFEST_NAME,
                                       SSSVNX_ARCHIVE_MANIFEST_VERSION);
                    draw_text_wrapped("Asset descriptors: %u",
                                       (unsigned)g_ui.data.asset_count);
                    draw_text_wrapped("Total archive entries: %u (assets + 2 manifests)",
                                       (unsigned)g_ui.data.archive_entry_count);
                    draw_text_wrapped("Archive file size: %llu bytes (%.2f MiB)",
                                       (unsigned long long)g_ui.data.archive_file_size,
                                       (double)g_ui.data.archive_file_size / (1024.0 * 1024.0));
                    draw_text_wrapped("Extracted payload size: %llu bytes (%.2f MiB)",
                                       (unsigned long long)g_ui.data.payload_bytes,
                                       (double)g_ui.data.payload_bytes / (1024.0 * 1024.0));
                    draw_text_wrapped("Validation: %s%s%s",
                                       g_ui.data.archive_valid
                                           ? "valid (CRC + manifest + ROM identity)"
                                           : "not validated",
                                       g_ui.data.rebuilt ? " | rebuilt from ROM this launch"
                                                         : " | loaded from archive",
                                       g_ui.data.recovered_backup ? " | backup restored" : "");
                }
                ImGui::Spacing();
                const int scheduled = cvar_int(kCvarRebuild, 0);
                if (scheduled) {
                    draw_text_wrapped("Rebuild is scheduled for the next startup.");
                }
                {
                    const bool focused = content_focused(0);
                    const bool clicked = draw_content_button(
                        "Rebuild archive on next startup...", "rebuild_archive");
                    if (clicked || (focused && take_accept())) {
                        open_confirm_action(CONFIRM_REBUILD);
                    }
                    finish_content_item(focused);
                }
                ImGui::Spacing();
                draw_text_wrapped("Rebuilding recreates the game data from your verified ROM "
                                   "on the next launch. Saves and settings are kept.");
                break;
            }
            case 5: { /* ABOUT (read-only; content focus scrolls/pages) */
                draw_section_heading("ABOUT");
                if (g_ui.focus_region == 1) {
                    draw_text_wrapped("Read-only panel: D-Pad Up/Down scrolls, Left/Right changes notices page; B returns to categories.");
                }
                draw_text_wrapped("Space Station Silicon Valley - native Nintendo Switch port");
                draw_text_wrapped("Build: %s", SSSVNX_BUILD_ID);
                draw_text_wrapped("Version: %s", SSSVNX_DISPLAY_VERSION);
                ImGui::Spacing();
                draw_text_wrapped("Developed by DMA Design and published by Take-Two "
                                   "Interactive. Native port by Hellsing, built on the "
                                   "mkst/sssv decompilation and libultraship-nx.");
                draw_text_wrapped("This port includes no ROM or extracted game assets and "
                                   "uses your own US 1.0 ROM for game data.");
                if (cvar_int(kCvarShowDiag, 0) != 0) {
                    draw_text_wrapped("Pinned game source (mkst/sssv): %s", SSSVNX_SSSV_PIN);
                    draw_text_wrapped("Pinned SDK (Hellsing/libultraship-nx): %s",
                                       SSSVNX_LUS_PIN);
                }
                ImGui::Spacing();
                const std::vector<NoticePage>& pages = notice_pages();
                int page = clamp_int(g_ui.notices_page, 0, (int)pages.size() - 1);
                g_ui.notices_page = page;
                draw_text_wrapped("THIRD-PARTY NOTICES - page %d / %d (Left/Right changes page)",
                                  page + 1, (int)pages.size());
                const float avail = menu_content_avail_x();
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() +
                                       std::max(8.0f, avail - 2.0f));
                ImGui::TextUnformatted(pages[(size_t)page].begin,
                                       pages[(size_t)page].end);
                ImGui::PopTextWrapPos();
                break;
            }
            case 6: { /* SETTINGS */
                draw_section_heading("SETTINGS");
                if (cvar_int(kCvarShowDiag, 0) != 0) {
                    draw_text_wrapped("Settings version: %d", c->GetInteger(kCvarVersion, 1));
                }
                {
                    const bool focused = content_focused(0);
                    const bool clicked = draw_content_button(
                        "Restore all settings to defaults...", "restore_all");
                    if (clicked || (focused && take_accept())) {
                        open_confirm_action(CONFIRM_RESTORE_ALL);
                    }
                    finish_content_item(focused);
                }
                ImGui::Spacing();
                draw_text_wrapped("Audio, controls (deadzone), interface scale/opacity, mods "
                                   "and render resolution apply immediately. Archive rebuild runs "
                                   "on the next startup; the current session keeps using the "
                                   "already loaded data.");
                draw_text_wrapped("Restoring defaults cancels a pending rebuild and resets "
                                   "all menu settings. Saves and controller mappings are not "
                                   "changed.");
                break;
            }
            case 7: { /* MODS */
                draw_section_heading("MODS");
                const SssvModsSnapshot mods_now = [&]() {
                    SssvModsSnapshot s{};
                    s.title_buttons = (uint8_t)clamp_int(
                        c->GetInteger(kCvarModTitleButtons, SSSV_MODS_DEFAULT_TITLE_BUTTONS), 0, 1);
                    s.startup_skip = (uint8_t)clamp_int(
                        c->GetInteger(kCvarModSkipStartup, SSSV_MODS_DEFAULT_SKIP_STARTUP), 0, 2);
                    s.animal_detail = (uint8_t)clamp_int(
                        c->GetInteger(kCvarModAnimalDetail, SSSV_MODS_DEFAULT_ANIMAL_DETAIL), 0, 1);
                    const int ff = clamp_int(
                        c->GetInteger(kCvarModFastForward, SSSV_MODS_DEFAULT_FAST_FORWARD_CHOICE), 0, 2);
                    s.fast_forward_rate = ff == 1 ? 2 : (ff == 2 ? 4 : 0);
                    s.fast_forward_mode = (uint8_t)clamp_int(
                        c->GetInteger(kCvarModFastForwardMode, SSSV_MODS_DEFAULT_FAST_FORWARD_MODE), 0, 1);
                    s.fast_forward_binding = (uint8_t)clamp_int(
                        c->GetInteger(kCvarModFastForwardBinding, SSSV_MODS_DEFAULT_FAST_FORWARD_BINDING), 0, 1);
                    s.hd_world = (uint8_t)clamp_int(
                        c->GetInteger(kCvarModHdWorld, SSSV_MODS_DEFAULT_HD), 0, 1);
                    s.hd_interface = (uint8_t)clamp_int(
                        c->GetInteger(kCvarModHdInterface, SSSV_MODS_DEFAULT_HD), 0, 1);
                    s.hd_text = (uint8_t)clamp_int(
                        c->GetInteger(kCvarModHdText, SSSV_MODS_DEFAULT_HD), 0, 1);
                    return s;
                }();
                auto draw_choice = [&](int item, const char* label, const char* id,
                                       const char* cvar, const char* const* choices,
                                       int count, int current) {
                    const bool focused = content_focused(item);
                    int value = current;
                    if (focused && take_left_edge()) value = (value + count - 1) % count;
                    if (focused && take_right_edge()) value = (value + 1) % count;
                    char line[160];
                    std::snprintf(line, sizeof(line), "%s: %s", label, choices[value]);
                    const bool clicked = draw_content_button(line, id);
                    if (clicked || (focused && take_accept())) {
                        value = (value + 1) % count;
                    }
                    if (value != current) {
                        c->SetInteger(cvar, value);
                        apply_mods_now();
                        mark_saved();
                    }
                    finish_content_item(focused);
                };
                {
                    static const char* const kTitle[] = { "+ only", "+, A or B" };
                    draw_choice(0, "Title screen buttons", "mod_title",
                                kCvarModTitleButtons, kTitle, 2,
                                mods_now.title_buttons);
                }
                {
                    static const char* const kSkip[] = { "Original", "+", "+ or A" };
                    draw_choice(1, "Skip startup sequences", "mod_skip",
                                kCvarModSkipStartup, kSkip, 3,
                                mods_now.startup_skip);
                }
                {
                    static const char* const kDetail[] = { "Original", "Extended" };
                    draw_choice(2, "Animal detail distance", "mod_detail",
                                kCvarModAnimalDetail, kDetail, 2,
                                mods_now.animal_detail);
                }
                {
                    static const char* const kFF[] = { "Off", "2x", "4x" };
                    const int ff_choice = mods_now.fast_forward_rate == 2 ? 1
                        : (mods_now.fast_forward_rate == 4 ? 2 : 0);
                    draw_choice(3, "Fast forward", "mod_ff",
                                kCvarModFastForward, kFF, 3, ff_choice);
                }
                {
                    static const char* const kMode[] = { "Hold", "Toggle" };
                    draw_choice(4, "Fast forward activation", "mod_ff_mode",
                                kCvarModFastForwardMode, kMode, 2,
                                mods_now.fast_forward_mode);
                }
                {
                    static const char* const kBind[] = { "Unbound", "Minus" };
                    draw_choice(5, "Fast forward shortcut", "mod_ff_bind",
                                kCvarModFastForwardBinding, kBind, 2,
                                mods_now.fast_forward_binding);
                }
                {
                    static const char* const kOnOff[] = { "Off", "On" };
                    draw_choice(6, "HD world textures", "mod_hd_world",
                                kCvarModHdWorld, kOnOff, 2, mods_now.hd_world);
                    draw_choice(7, "HD HUD, menu & title", "mod_hd_interface",
                                kCvarModHdInterface, kOnOff, 2,
                                mods_now.hd_interface);
                    draw_choice(8, "HD text", "mod_hd_text",
                                kCvarModHdText, kOnOff, 2, mods_now.hd_text);
                }
#if defined(SSSVNX_WITH_LIBULTRASHIP) && SSSVNX_WITH_LIBULTRASHIP
                {
                    SssvHdStatus hd_status{};
                    sssv_native_hd_status(&hd_status);
                    auto hd_group_line = [&](const char* label, uint32_t mask) {
                        bool requested = false;
                        bool missing = false;
                        uint32_t loaded = 0;
                        uint32_t expected = 0;
                        uint64_t hits = 0;
                        char reason[96] = "";
                        for (int i = 0; i < 5; ++i) {
                            if ((mask & (1u << i)) == 0u) continue;
                            const SssvHdCategoryStatus& cat = hd_status.categories[i];
                            hits += cat.hits;
                            if (!cat.requested) continue;
                            requested = true;
                            loaded += cat.loaded_entries;
                            expected += cat.manifest_entries;
                            if (!cat.active) missing = true;
                            if (reason[0] == '\0' && cat.reason[0] != '\0') {
                                std::snprintf(reason, sizeof(reason), "%s", cat.reason);
                            }
                        }
                        char line[224];
                        if (!requested) {
                            std::snprintf(line, sizeof(line), "%s: Off (0 draw hits)", label);
                        } else if (!missing && expected > 0 && loaded == expected) {
                            std::snprintf(line, sizeof(line),
                                          "%s: OK %u/%u loaded, %llu draw hits", label,
                                          (unsigned)loaded, (unsigned)expected,
                                          (unsigned long long)hits);
                        } else if (loaded > 0) {
                            std::snprintf(line, sizeof(line),
                                          "%s: PARTIAL %u/%u loaded, %llu draw hits (%s)",
                                          label, (unsigned)loaded, (unsigned)expected,
                                          (unsigned long long)hits,
                                          reason[0] != '\0' ? reason : "failed");
                        } else {
                            std::snprintf(line, sizeof(line), "%s: FAIL %s (%llu draw hits)",
                                          label, reason[0] != '\0' ? reason : "no-entries",
                                          (unsigned long long)hits);
                        }
                        return std::string(line);
                    };
                    const std::string status_text =
                        hd_group_line("HD world", SSSV_HD_CAT_WORLD) + "\n" +
                        hd_group_line("HD interface",
                                      SSSV_HD_CAT_HUD | SSSV_HD_CAT_MENU |
                                          SSSV_HD_CAT_TITLE) +
                        "\n" + hd_group_line("HD text", SSSV_HD_CAT_FONT);
                    draw_text_wrapped("%s", status_text.c_str());
                }
#endif
                ImGui::Spacing();
                draw_text_wrapped("Title screen buttons and startup skip apply the next time "
                                   "those screens appear. Animal detail distance and fast forward "
                                   "apply immediately.");
                draw_text_wrapped("Optional HD textures load from /switch/sssv-game/Textures/ "
                                   "when switched On and fall back to stock art when missing or "
                                   "invalid. The enhanced default is On; switching applies "
                                   "immediately and Off restores stock art.");
                draw_text_wrapped("Fast forward defaults to 2x Toggle on Minus and starts inactive "
                                   "at 1x; press Minus to toggle it and release before switching "
                                   "modes. While active it temporarily mutes game audio; normal "
                                   "audio and your volume settings return at 1x. Minus is the only "
                                   "offered binding because other buttons are already mapped, and "
                                   "the Minus+ZR exit chord is ignored and never enables fast "
                                   "forward.");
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

void emit_gui_state() {
    if (g_ui.state_markers >= 256) return;
    const bool visible = g_menu && g_menu->IsVisible();
    const char* screen = "hidden";
    if (g_ui.mode == UI_PROGRESS) screen = "progress";
    else if (g_ui.mode == UI_NO_ROM) screen = "no-rom";
    else if (g_ui.mode == UI_ERROR) screen = "error";
    else if (visible && g_ui.game_started) screen = "menu";
    const int item = (g_ui.category >= 0 && g_ui.category < kCategoryCount)
                         ? g_ui.content_index[g_ui.category]
                         : 0;
    char buf[320];
    std::snprintf(buf, sizeof(buf),
                  "SSSV_NATIVE_GUI_STATE visible=%d screen=%s cat=%s region=%s "
                  "item=%d modal=%s modal_focus=%s modal_vertical=%d scale=%d "
                  "diag=%d action=%d scroll=%d",
                  visible ? 1 : 0, screen, category_token(g_ui.category),
                  g_ui.focus_region == 1 ? "content" : "sidebar", item,
                  confirm_token(g_ui.confirm),
                  g_ui.modal_focus_confirm ? "confirm" : "cancel",
                  g_ui.modal_vertical ? 1 : 0,
                  cvar_int(kCvarMenuScale, 100),
                  cvar_int(kCvarShowDiag, 0) ? 1 : 0, g_ui.action,
                  (int)(g_ui.content_scroll_y + 0.5f));
    if (std::strcmp(buf, g_ui.last_state) == 0) return;
    std::snprintf(g_ui.last_state, sizeof(g_ui.last_state), "%s", buf);
    ++g_ui.state_markers;
    std::printf("%s\n", buf);
    std::fflush(stdout);
}


}  // namespace

namespace {
void CloseMenuSafely() {
    if (g_ui.confirm != CONFIRM_NONE || g_ui.open_confirm) {
        emit_gui_confirm(g_ui.confirm, "cancelled",
                         g_ui.modal_focus_confirm != 0);
    }
    g_ui.confirm = CONFIRM_NONE;
    g_ui.open_confirm = false;
    g_ui.modal_focus_confirm = 0;
    g_ui.modal_vertical = false;
    g_ui.focus_region = 0;
    g_ui.nav_left = false;
    g_ui.nav_right = false;
    g_ui.nav_accept = false;
    g_ui.nav_left_edge = false;
    g_ui.nav_right_edge = false;
    g_ui.scroll_to_focus = false;
    if (g_ui.dirty) mark_saved();
    if (g_menu) g_menu->ForceVisible(false);
    /* Keep marker state across close/open within a process, but reset the
       dedup cache when the GUI itself is shut down. */
}
}  // namespace

extern "C" int sssv_gui_init(void) {
    if (g_initialized) return 0;
    Ship::Context* c = ctx();
    if (c == nullptr || c->GetWindow() == nullptr || c->GetWindow()->GetGui() == nullptr) {
        return -1;
    }
    auto gui = c->GetWindow()->GetGui();
    /* Our windows use NoSavedSettings and the layout is fixed by the app;
       disable ImGui's implicit imgui.ini/imgui_log.txt writes so a user file
       with either name can never be overwritten. */
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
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
    g_ui.modal_focus_confirm = 0;
    g_ui.modal_vertical = false;
    g_ui.focus_region = 0;
    g_ui.category = 0;
    g_ui.notices_page = 0;
    g_ui.nav_left = false;
    g_ui.nav_right = false;
    g_ui.nav_accept = false;
    g_ui.nav_left_edge = false;
    g_ui.nav_right_edge = false;
    g_ui.scroll_to_focus = false;
    g_ui.content_scroll_reset = true;
    g_ui.suppress_content_input = false;
    g_ui.startup_focus_pending = false;
    g_ui.last_menu_scale = -1.0f;
    for (int i = 0; i < kCategoryCount; ++i) g_ui.content_index[i] = 0;
    g_ui.dirty = false;
    g_ui.save_pending = false;
    g_ui.data = GameDataView{};
    std::snprintf(g_ui.phase, sizeof(g_ui.phase), "preparing");
    g_ui.detail[0] = '\0';
    g_ui.problem[0] = '\0';
    g_ui.done = 0;
    g_ui.total = 0;
    g_ui.content_scroll_y = 0.0f;
    g_ui.confirm_markers = 0;
    g_ui.settings_markers = 0;
    g_ui.state_markers = 0;
    g_ui.last_state[0] = '\0';
    sssv_native_mods_fast_forward_reset();
    g_initialized = true;
    return 0;
}

extern "C" void sssv_gui_shutdown(void) {
    sssv_native_mods_fast_forward_reset();
    if (!g_initialized) return;
    Ship::Context* c = ctx();
    if ((g_ui.dirty || g_ui.save_pending) && c != nullptr &&
        c->GetConsoleVariables() != nullptr) {
        c->GetConsoleVariables()->Save();
        g_ui.dirty = false;
        g_ui.save_pending = false;
        emit_gui_settings();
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
#if defined(SSSVNX_WITH_LIBULTRASHIP) && SSSVNX_WITH_LIBULTRASHIP
    /* Apply queued HD changes outside the draw callback. */
    sssv_native_hd_process_pending();
#endif
    /* EndDraw consumed any queued SaveConsoleVariablesNextFrame request. */
    g_ui.save_pending = false;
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
    g_ui.startup_focus_pending = false;
    if (g_menu) g_menu->ForceVisible(true);
    emit_gui_state();
}

extern "C" void sssv_gui_show_no_rom(const char* problem) {
    g_ui.mode = UI_NO_ROM;
    copy_text(g_ui.problem, sizeof(g_ui.problem), problem != nullptr ? problem : "ROM not found");
    g_ui.action = 0;
    g_ui.startup_focus_pending = true;
    if (g_menu) g_menu->ForceVisible(true);
    emit_gui_state();
}

extern "C" void sssv_gui_show_error(const char* problem) {
    g_ui.mode = UI_ERROR;
    copy_text(g_ui.problem, sizeof(g_ui.problem), problem != nullptr ? problem : "unknown error");
    g_ui.action = 0;
    g_ui.startup_focus_pending = true;
    if (g_menu) g_menu->ForceVisible(true);
    emit_gui_state();
}

extern "C" void sssv_gui_begin_gameplay(void) {
    g_ui.mode = UI_HIDDEN;
    g_ui.game_started = true;
    g_ui.action = 0;
    g_ui.confirm = CONFIRM_NONE;
    g_ui.open_confirm = false;
    g_ui.modal_focus_confirm = 0;
    g_ui.modal_vertical = false;
    g_ui.focus_region = 0;
    g_ui.notices_page = 0;
    g_ui.nav_left = false;
    g_ui.nav_right = false;
    g_ui.nav_accept = false;
    g_ui.nav_left_edge = false;
    g_ui.nav_right_edge = false;
    g_ui.scroll_to_focus = false;
    g_ui.content_scroll_reset = true;
    g_ui.suppress_content_input = false;
    g_ui.startup_focus_pending = false;
    g_ui.last_menu_scale = -1.0f;
    if (g_menu) g_menu->ForceVisible(false);
    apply_audio_gains_now();
    apply_deadzone_now();
    apply_graphics_now();
    apply_mods_now();
    emit_gui_state();
}

extern "C" int sssv_gui_startup_action(void) {
    return g_ui.action;
}

extern "C" void sssv_gui_clear_startup_action(void) {
    if (g_ui.action != 0) {
        g_ui.action = 0;
        emit_gui_state();
    }
}

extern "C" void sssv_gui_set_game_data(const char* rom_path, const char* rom_sha256,
                                       const char* rom_order, const char* archive_path,
                                       uint32_t archive_version, uint32_t asset_count,
                                       uint32_t archive_entry_count,
                                       uint64_t archive_file_size, uint64_t payload_bytes,
                                       int archive_valid, int rebuilt,
                                       int recovered_backup) {
    copy_text(g_ui.data.rom_path, sizeof(g_ui.data.rom_path), rom_path);
    copy_text(g_ui.data.rom_sha, sizeof(g_ui.data.rom_sha), rom_sha256);
    copy_text(g_ui.data.rom_order, sizeof(g_ui.data.rom_order), rom_order);
    copy_text(g_ui.data.archive_path, sizeof(g_ui.data.archive_path), archive_path);
    g_ui.data.archive_version = archive_version;
    g_ui.data.asset_count = asset_count;
    g_ui.data.archive_entry_count = archive_entry_count;
    g_ui.data.archive_file_size = archive_file_size;
    g_ui.data.payload_bytes = payload_bytes;
    g_ui.data.archive_valid = archive_valid;
    g_ui.data.rebuilt = rebuilt;
    g_ui.data.recovered_backup = recovered_backup;
}

extern "C" int sssv_gui_request_toggle(void) {
    if (!g_initialized || !g_menu) return 0;
    if (!g_ui.game_started || g_ui.mode != UI_HIDDEN) return 0;
    if (g_menu->IsVisible()) {
        /* R3 always leaves the menu predictably; a pending confirmation is
           safely cancelled and never accepted. */
        CloseMenuSafely();
        emit_gui_state();
        return 0;
    }
    /* A stale pending modal must not survive into a newly opened menu. */
    g_ui.confirm = CONFIRM_NONE;
    g_ui.open_confirm = false;
    g_ui.modal_focus_confirm = 0;
    g_ui.modal_vertical = false;
    g_menu->ForceVisible(true);
    g_ui.focus_region = 0;
    g_ui.nav_left_edge = false;
    g_ui.nav_right_edge = false;
    g_ui.scroll_to_focus = true;
    g_ui.content_scroll_reset = true;
    g_ui.suppress_content_input = false;
    emit_gui_state();
    return 1;
}

extern "C" int sssv_gui_menu_visible(void) {
    return g_menu && g_menu->IsVisible() ? 1 : 0;
}

extern "C" int sssv_gui_gameplay_active(void) {
    return g_ui.game_started && g_ui.mode == UI_HIDDEN ? 1 : 0;
}

extern "C" int sssv_gui_game_input_allowed(void) {
    if (!sssv_gui_gameplay_active()) return 0;
    if (g_menu && g_menu->IsVisible()) return 0;
    if (g_ui.confirm != CONFIRM_NONE || g_ui.open_confirm) return 0;
    return 1;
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
        emit_gui_settings();
    }
    return requested;
}
