// SSSVRecomp-NX 2026-12-12 (M04-T01) - native controller input adapter.

#include "native_input.h"

#include <switch.h>

#include <atomic>
#include <cinttypes>
#include <mutex>

#include "native_input_map.h"
#include "nx_log.h"

// The Runtime's existing normalized-axis -> N64-stick conversion. Used only to
// log the exact guest stick bytes the next osContGetReadData will produce; the
// Runtime still performs the conversion on the real controller path.
void convert_to_n64_range(float x, float y, int8_t& stick_x, int8_t& stick_y);

namespace sssvnx::input {
namespace {
    // The mapping header carries libnx's button bits without including libnx.
    // Fail the build if the installed headers disagree.
    static_assert(uint64_t(HidNpadButton_A) == kHidA, "libnx A bit changed");
    static_assert(uint64_t(HidNpadButton_B) == kHidB, "libnx B bit changed");
    static_assert(uint64_t(HidNpadButton_X) == kHidX, "libnx X bit changed");
    static_assert(uint64_t(HidNpadButton_Y) == kHidY, "libnx Y bit changed");
    static_assert(uint64_t(HidNpadButton_StickL) == kHidStickL, "libnx StickL bit changed");
    static_assert(uint64_t(HidNpadButton_StickR) == kHidStickR, "libnx StickR bit changed");
    static_assert(uint64_t(HidNpadButton_L) == kHidL, "libnx L bit changed");
    static_assert(uint64_t(HidNpadButton_R) == kHidR, "libnx R bit changed");
    static_assert(uint64_t(HidNpadButton_ZL) == kHidZL, "libnx ZL bit changed");
    static_assert(uint64_t(HidNpadButton_ZR) == kHidZR, "libnx ZR bit changed");
    static_assert(uint64_t(HidNpadButton_Plus) == kHidPlus, "libnx Plus bit changed");
    static_assert(uint64_t(HidNpadButton_Minus) == kHidMinus, "libnx Minus bit changed");
    static_assert(uint64_t(HidNpadButton_Left) == kHidLeft, "libnx Left bit changed");
    static_assert(uint64_t(HidNpadButton_Up) == kHidUp, "libnx Up bit changed");
    static_assert(uint64_t(HidNpadButton_Right) == kHidRight, "libnx Right bit changed");
    static_assert(uint64_t(HidNpadButton_Down) == kHidDown, "libnx Down bit changed");

    constexpr uint32_t kMaxEventLogs = 160;
    constexpr uint32_t kMaxAxisLogs = 120;

    struct Sample {
        bool connected = false;
        uint16_t buttons = 0;
        float x = 0.0f;
        float y = 0.0f;
        uint64_t hid_buttons = 0;
        int32_t raw_left_x = 0;
        int32_t raw_left_y = 0;
        int32_t raw_right_x = 0;
        int32_t raw_right_y = 0;
        uint32_t style_set = 0;
        uint32_t attributes = 0;
        bool handheld = false;
        bool npad1_active = false;
    };

    std::mutex g_mutex;
    PadState g_pad{};
    bool g_pad_ready = false;
    Sample g_sample{};
    std::atomic<bool> g_quit_requested{false};

    int g_combo_polls = 0;
    uint32_t g_event_logs = 0;
    uint32_t g_axis_logs = 0;
    bool g_logged_first_get = false;
    bool g_last_reported_connected = false;
    bool g_reported_init_once = false;

    const char* SourceName(const Sample& sample) {
        if (sample.handheld && sample.npad1_active) {
            return "handheld+npad1";
        }
        if (sample.handheld) {
            return "handheld";
        }
        if (sample.npad1_active) {
            return "npad1";
        }
        return "none";
    }

    void LogSampleLocked(const Sample& sample, bool force) {
        const bool buttons_changed =
            (sample.hid_buttons != g_sample.hid_buttons) ||
            (sample.buttons != g_sample.buttons);
        const bool axis_active = (sample.x != 0.0f) || (sample.y != 0.0f);
        const bool previous_axis_active =
            (g_sample.x != 0.0f) || (g_sample.y != 0.0f);
        const bool axis_changed =
            (sample.raw_left_x != g_sample.raw_left_x) ||
            (sample.raw_left_y != g_sample.raw_left_y) ||
            (sample.raw_right_x != g_sample.raw_right_x) ||
            (sample.raw_right_y != g_sample.raw_right_y);

        if (!force && !buttons_changed &&
            !(axis_changed && (axis_active || previous_axis_active))) {
            return;
        }

        bool allow = false;
        if (buttons_changed || force) {
            if (g_event_logs < kMaxEventLogs) {
                g_event_logs++;
                allow = true;
            }
        }
        if (!allow && axis_changed && (axis_active || previous_axis_active)) {
            if (g_axis_logs < kMaxAxisLogs) {
                g_axis_logs++;
                allow = true;
            }
        }
        if (!allow) {
            return;
        }

        int8_t stick_x = 0;
        int8_t stick_y = 0;
        convert_to_n64_range(sample.x, sample.y, stick_x, stick_y);

        sssvnx_log(
            "[input] sample source=%s connected=%d hid=0x%016" PRIX64
            " n64=0x%04X raw_l=(%d,%d) raw_r=(%d,%d) norm=(%.4f,%.4f)"
            " n64_stick=(%d,%d) style=0x%08" PRIX32 " attr=0x%08" PRIX32,
            SourceName(sample), sample.connected ? 1 : 0, sample.hid_buttons,
            sample.buttons, sample.raw_left_x, sample.raw_left_y,
            sample.raw_right_x, sample.raw_right_y, sample.x, sample.y,
            stick_x, stick_y, sample.style_set, sample.attributes);
    }

    // Caller holds g_mutex.
    void PollLocked() {
        if (!g_pad_ready) {
            return;
        }

        padUpdate(&g_pad);

        Sample sample{};
        sample.style_set = padGetStyleSet(&g_pad);
        sample.attributes = padGetAttributes(&g_pad);
        sample.handheld = padIsHandheld(&g_pad);
        sample.npad1_active = padIsNpadActive(&g_pad, HidNpadIdType_No1);
        sample.connected = StyleSetConnected(sample.style_set);

        if (sample.connected) {
            sample.hid_buttons = padGetButtons(&g_pad);
            const HidAnalogStickState left = padGetStickPos(&g_pad, 0);
            const HidAnalogStickState right = padGetStickPos(&g_pad, 1);
            sample.raw_left_x = left.x;
            sample.raw_left_y = left.y;
            sample.raw_right_x = right.x;
            sample.raw_right_y = right.y;

            const MappedInput mapped = MapNativePad(
                sample.hid_buttons, left.x, left.y, right.x, right.y);
            sample.buttons = mapped.buttons;
            sample.x = mapped.x;
            sample.y = mapped.y;
        }

        const bool combo = IsExitCombo(sample.hid_buttons);
        g_combo_polls = StepComboPolls(g_combo_polls, combo);
        if (combo && g_combo_polls >= kExitComboPolls &&
            !g_quit_requested.exchange(true)) {
            sssvnx_log("[input] exit combo Minus+ZR held; requesting quit");
        }

        LogSampleLocked(sample, false);
        g_sample = sample;
    }
}

void Initialize() {
    std::lock_guard lock(g_mutex);
    if (g_pad_ready) {
        return;
    }

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&g_pad);
    g_pad_ready = true;

    PollLocked();
    sssvnx_log(
        "[input] native adapter initialized: connected=%d source=%s style=0x%08" PRIX32
        " attr=0x%08" PRIX32 " handheld=%d npad1=%d",
        g_sample.connected ? 1 : 0, SourceName(g_sample), g_sample.style_set,
        g_sample.attributes, g_sample.handheld ? 1 : 0,
        g_sample.npad1_active ? 1 : 0);
    sssvnx_log("[input] mapping A=%04X B=%04X Z=%04X Start=%04X L=%04X R=%04X "
               "C=%04X/%04X/%04X/%04X dpad=0x%04X axis=left-stick "
               "c-buttons=right-stick threshold=%.2f deadzone=%.2f",
               kN64A, kN64B, kN64Z, kN64Start, kN64L, kN64R,
               kN64CUp, kN64CDown, kN64CLeft, kN64CRight,
               0x0F00u, kCButtonThreshold, kStickDeadzone);
    sssvnx_log("[input] application exit shortcut: Minus+ZR held (%d polls); "
               "Plus is unmodified N64 Start; Minus and ZR are not game controls",
               kExitComboPolls);
}

void Poll() {
    std::lock_guard lock(g_mutex);
    PollLocked();
}

bool GetInput(int controller_num, uint16_t* buttons, float* x, float* y) {
    std::lock_guard lock(g_mutex);
    if (controller_num != 0 || buttons == nullptr || x == nullptr || y == nullptr) {
        return false;
    }

    if (!g_sample.connected) {
        // Port 0 is the one port SSSV caches at boot. If the pad disappears
        // after that query, a false return would leave the last successful
        // guest sample in place and cause stuck input, because the Runtime
        // wrapper only writes on a successful read (librecomp/src/cont.cpp).
        // Publish a coherent neutral sample instead; presence is still owned by
        // get_connected_device_info and is not fabricated.
        *buttons = 0;
        *x = 0.0f;
        *y = 0.0f;
        if (!g_logged_first_get) {
            g_logged_first_get = true;
            sssvnx_log("[input] runtime get_input controller=0 no pad; neutral sample served");
        }
        return true;
    }

    *buttons = g_sample.buttons;
    *x = g_sample.x;
    *y = g_sample.y;

    if (!g_logged_first_get) {
        g_logged_first_get = true;
        sssvnx_log("[input] runtime get_input controller=0 served n64=0x%04X "
                   "norm=(%.4f,%.4f)", g_sample.buttons, g_sample.x, g_sample.y);
    }
    return true;
}

ultramodern::input::connected_device_info_t GetConnectedDeviceInfo(int controller_num) {
    using ultramodern::input::Device;
    using ultramodern::input::Pak;

    if (controller_num != 0) {
        return ultramodern::input::connected_device_info_t{
            .connected_device = Device::None,
            .connected_pak = Pak::None,
        };
    }

    bool connected = false;
    bool log_transition = false;
    {
        std::lock_guard lock(g_mutex);
        PollLocked();
        connected = g_sample.connected;
        log_transition =
            !g_reported_init_once || connected != g_last_reported_connected;
        if (log_transition) {
            g_reported_init_once = true;
            g_last_reported_connected = connected;
        }
    }

    if (log_transition) {
        sssvnx_log("[input] connected_device_info controller=0 -> %s pak=None "
                   "(ports 1-3 unassigned)", connected ? "Controller" : "None");
    }

    return ultramodern::input::connected_device_info_t{
        .connected_device = connected ? Device::Controller : Device::None,
        .connected_pak = Pak::None,
    };
}

bool ConsumeQuitRequest() {
    return g_quit_requested.exchange(false);
}

void Shutdown() {
    std::lock_guard lock(g_mutex);
    g_pad_ready = false;
    g_sample = Sample{};
    g_quit_requested.store(false, std::memory_order_release);
    g_combo_polls = 0;
    g_event_logs = 0;
    g_axis_logs = 0;
    g_logged_first_get = false;
    g_last_reported_connected = false;
    g_reported_init_once = false;
}

} // namespace sssvnx::input
