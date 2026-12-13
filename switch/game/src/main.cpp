// SSSVRecomp-NX 2026-12-11 (T06c/T06d) - native SSSV bootstrap.
//
// Minimum native bootstrap for the real recompiled SSSV runtime:
//   application-mode libnx applet -> nxlink/SD log -> ROM validation through
//   the pinned librecomp hash path -> game registration -> pinned
//   recomp::start() with the Horizon RendererContext -> first VI -> the real
//   recompiled entrypoint.
//
// Audio, input and mods are intentionally absent or fail-closed. Saving uses an
// isolated project path under sdmc:/switch/sssvnx-game and never touches an
// existing desktop save. The watchdog is an explicitly classified diagnostic
// substitute: it requests the normal Runtime quit path and, if the game thread
// does not return, ends the process so the nxlink transaction can complete.

#include <switch.h>

#include <atomic>
#include <cctype>
#include <cinttypes>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <xxHash/xxh3.h>

#include "librecomp/files.hpp"
#include "librecomp/game.hpp"
#include "ultramodern/error_handling.hpp"
#include "ultramodern/events.hpp"
#include "ultramodern/input.hpp"
#include "ultramodern/renderer_context.hpp"
#include "ultramodern/ultramodern.hpp"

#ifdef SSSVNX_T06_TRACE
#include "t06_trace.h"
#endif

#include "mem_probe_core.h"
#include "native_input.h"
#include "nx_log.h"
#include "nx_stage.h"
#include "runtime_adapter.h"
#include "save_path.h"

extern "C" {
    u32 __nx_applet_type = AppletType_Application;
    size_t __nx_heap_size = 0;
}

extern "C" void recomp_entrypoint(uint8_t *rdram, recomp_context *ctx);
extern "C" uint8_t *sssvnx_rdram_allocate(size_t size);
extern "C" int sssvnx_rdram_release(uint8_t *ptr);
extern "C" void osEepromLongWrite_recomp(uint8_t *rdram, recomp_context *ctx);
extern "C" void osEepromLongRead_recomp(uint8_t *rdram, recomp_context *ctx);
extern RspUcodeFunc aspMain;
extern std::atomic_bool exited;
gpr get_entrypoint_address();

// Runtime patch 0005 counters; the host heartbeat keeps reporting them even if
// the guest stops polling, so a freeze still leaves a queue snapshot.
extern "C" int sssvnx_runtime_pending_screen_updates();
extern "C" int sssvnx_runtime_dropped_screen_updates();
extern "C" int sssvnx_runtime_max_pending_screen_updates();
extern "C" bool sssvnx_runtime_screen_update_skip_enabled();

// Runtime patch 0006 transition trace (2026-12-13). Diagnostic only, default
// off: the runtime side is inert until sssvnx_trace_arm is called, and the arm
// is bounded by a line budget and a wall-clock window.
extern "C" void sssvnx_trace_arm(uint32_t capacity, uint32_t base_t_ms);
extern "C" void sssvnx_trace_disarm(const char *reason);
extern "C" void sssvnx_trace_dump(const char *reason);
extern "C" int sssvnx_trace_remaining();
extern "C" void sssvnx_trace_mark(const char *tag, uint32_t a, uint32_t b, uint32_t c, uint32_t d);

namespace sssv {
    void register_overlays();
    void register_patches();
    void restore_runtime_patch_symbols();
}

namespace {
    constexpr const char *kConfigPath = "sdmc:/switch/sssvnx-game";
    constexpr const char *kLogPath = "sdmc:/switch/sssvnx-game/boot.log";
    constexpr uint64_t kDefaultRunSeconds = 120;
    constexpr uint64_t kForcedShutdownGraceMs = 5000;

    std::atomic<uint32_t> g_checks{0};
    std::atomic<uint32_t> g_failures{0};
    std::atomic<uint8_t *> g_rdram{nullptr};
    std::atomic<bool> g_entrypoint_seen{false};
    std::atomic<bool> g_runtime_returned{false};
    std::atomic<bool> g_first_vi{false};
    std::atomic<uint64_t> g_first_task_ns{0};
    std::atomic<bool> g_grace_triggered{false};
    std::atomic<uint32_t> g_poll_count{0};
    std::atomic<uint32_t> g_vi_count{0};
    std::atomic<uint32_t> g_gfx_ticks{0};

    // Transition-trace state. Requested by argv, armed once during the last few
    // title-exit countdown frames, bounded by kTraceCapacity records and
    // kTraceWindowMs of wall time. Marking is I/O-free so the measured frame is
    // not perturbed; the buffer is dumped after the window.
    constexpr uint32_t kTraceCapacity = 4096;
    constexpr uint64_t kTraceWindowMs = 6000;
    std::atomic<bool> g_trace_requested{false};
    std::atomic<bool> g_trace_active{false};
    std::atomic<uint64_t> g_trace_arm_ns{0};
    std::u8string g_game_id = u8"sssv.n64.us.1.0";
    std::string g_isolated_save_folder;
    std::filesystem::path g_isolated_save_folder_path;

    // Defined later in this anonymous namespace (save diagnostics); the isolated
    // save path records the real starting file identity in the entrypoint.
    uint64_t DiagFileHash(const std::filesystem::path &path);
    uintmax_t DiagFileSize(const std::filesystem::path &path);

    std::string ArgValue(int argc, char **argv, const char *prefix) {
        const size_t length = std::strlen(prefix);
        for (int i = 1; i < argc; i++) {
            if (std::strncmp(argv[i], prefix, length) == 0) {
                return argv[i] + length;
            }
        }
        return {};
    }

    // Read-only thread-placement evidence. No priority or affinity is changed:
    // this records what libnx/Horizon actually selected for the named role.
    // libnx 4.12.0 creates pthreads at priority 0x3B and allows the process
    // core mask (nx/source/runtime/newlib.c __syscall_thread_create), so the
    // observation is the input to any later scheduling decision.
    void LogThreadPlacement(const char *role) {
        static std::atomic<uint32_t> loggedMask{0};
        const char *roles[] = {"vi", "guest", "timer", "gfx"};
        uint32_t bit = 0;
        for (uint32_t i = 0; i < 4; i++) {
            if (std::strcmp(role, roles[i]) == 0) {
                bit = 1U << i;
                break;
            }
        }
        if (bit != 0 && (loggedMask.fetch_or(bit, std::memory_order_acq_rel) & bit) != 0) {
            return;
        }

        u64 mask = 0;
        s32 ideal = -1;
        s32 priority = -1;
        const Result mask_rc = svcGetThreadCoreMask(&ideal, &mask, CUR_THREAD_HANDLE);
        const Result prio_rc = svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
        sssvnx_log("[thread] role=%s cpu=%d mask=0x%llX ideal=%d prio=%d rc=%08X/%08X",
            role, int(svcGetCurrentProcessorNumber()),
            static_cast<unsigned long long>(mask), int(ideal), int(priority),
            uint32_t(mask_rc), uint32_t(prio_rc));
    }

    uint64_t ParseSeconds(const std::string &text) {
        if (text.empty()) {
            return kDefaultRunSeconds;
        }
        char *end = nullptr;
        const long requested = std::strtol(text.c_str(), &end, 10);
        if ((end == text.c_str()) || (*end != '\0') || (requested < 0)) {
            return kDefaultRunSeconds;
        }
        // 0 explicitly disables the watchdog for an owner-supervised run.
        // The application still exits on the Minus+ZR combo or on HOME close.
        if (requested == 0) {
            return 0;
        }
        if (requested < 10) {
            return kDefaultRunSeconds;
        }
        if (requested > 600) {
            return 600;
        }
        return uint64_t(requested);
    }

    uint64_t ParseGraceSeconds(const std::string &text) {
        if (text.empty()) {
            return 15;
        }
        char *end = nullptr;
        const long requested = std::strtol(text.c_str(), &end, 10);
        if ((end == text.c_str()) || (*end != '\0') || (requested < 0)) {
            return 15;
        }
        if (requested == 0) {
            return 0;
        }
        if (requested > 600) {
            return 600;
        }
        return uint64_t(requested);
    }

    bool HasFlag(int argc, char **argv, const char *flag) {
        for (int i = 1; i < argc; i++) {
            if (std::strcmp(argv[i], flag) == 0) {
                return true;
            }
        }
        return false;
    }

#ifdef SSSVNX_T06_TRACE
    uint32_t ParseTraceMask(const std::string &text) {
        if (text.empty() || (text == "all")) {
            return SSSVNX_T06_LOG_ALL;
        }
        if (text == "none") {
            return 0;
        }

        uint32_t mask = 0;
        size_t start = 0;
        while (start <= text.size()) {
            const size_t comma = text.find(',', start);
            const std::string part = text.substr(start, (comma == std::string::npos) ? std::string::npos : comma - start);
            if (part == "vi") {
                mask |= SSSVNX_T06_LOG_VI;
            }
            else if (part == "submit") {
                mask |= SSSVNX_T06_LOG_SUBMIT;
            }
            else if (part == "present") {
                mask |= SSSVNX_T06_LOG_PRESENT;
            }
            else if (part == "upload") {
                mask |= SSSVNX_T06_LOG_UPLOAD;
            }
            else if (part == "path") {
                mask |= SSSVNX_T06_LOG_PATH;
            }
            else if (part == "snap") {
                mask |= SSSVNX_T06_LOG_SNAP;
            }
            if (comma == std::string::npos) {
                break;
            }
            start = comma + 1;
        }
        return mask;
    }
#endif

    void SleepMilliseconds(uint64_t millis) {
        svcSleepThread(millis * 1'000'000ULL);
    }

    void FinalResult(const char *how, bool forced) {
        const uint32_t checks = g_checks.load(std::memory_order_acquire);
        const uint32_t failures = g_failures.load(std::memory_order_acquire);
        const bool reached_entrypoint = g_entrypoint_seen.load(std::memory_order_acquire);
        const bool grace = g_grace_triggered.load(std::memory_order_acquire);
        // A forced or first-task-grace exit is never a pass: the game thread
        // did not return naturally and stage H is separate.
        const bool pass = !forced && !grace && (failures == 0) && reached_entrypoint;
        sssvnx_log("RESULT: %s entrypoint=%d checks=%u failures=%u forced=%d grace=%d how=%s",
            pass ? "PASS" : "FAIL", reached_entrypoint ? 1 : 0, checks, failures,
            forced ? 1 : 0, grace ? 1 : 0, how);
    }

    bool IsValidRunId(const std::string &text) {
        if (text.empty() || text.size() > 64) {
            return false;
        }
        for (char c : text) {
            const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                            (c >= '0' && c <= '9') || (c == '.') || (c == '_') || (c == '-');
            if (!ok) {
                return false;
            }
        }
        return true;
    }

    void OnVi() {
        g_vi_count.fetch_add(1, std::memory_order_relaxed);
        LogThreadPlacement("vi");
        if (!g_first_vi.exchange(true, std::memory_order_acq_rel)) {
            sssvnx_stage("first-vi");
        }
    }

    void OnGfxInit() {
        sssvnx_stage("gfx-init");
    }

    RspUcodeFunc *GetRspMicrocode(const OSTask *task) {
        if (task->t.type == M_AUDTASK) {
            return aspMain;
        }
        sssvnx_log("[rsp] unsupported task type: %" PRIu32, uint32_t(task->t.type));
        return nullptr;
    }

    ultramodern::input::connected_device_info_t GetConnectedDeviceInfo(int controller_num) {
        return sssvnx::input::GetConnectedDeviceInfo(controller_num);
    }

    // Narrow, read-only guest diagnostic. These are the actual US 1.0 symbols
    // from SSSVRecompSyms (gControllerConnected 0x802912D8, gControllerPads
    // 0x802910E8). The MEM_* macros apply the Runtime's big-endian guest layout;
    // nothing is written and no gameplay state is patched.
    constexpr uint32_t kGuestControllerConnected = 0x802912D8;
    constexpr uint32_t kGuestControllerPads = 0x802910E8;

    // Overlay-owned guest state. These addresses are verified against the
    // pinned matching decompilation (mkst/sssv e02cd903) and the US 1.0
    // datasyms. The intro variables belong to overlay1 data
    // (0x80299730..0x80302D20); the game/menu variables belong to overlay2 BSS
    // (0x803C0420..0x803FDEC0). A read is only meaningful while that overlay is
    // the loaded one, so every read below is gated on the active overlay.
    // Reading either set after the other overlay replaced it yields stale or
    // unrelated bytes, which is exactly the error the previous diagnostic made.
    constexpr uint32_t kGuestIntroSceneState = 0x80299DFC;        // u8
    constexpr uint32_t kGuestIntroSceneFrame = 0x80299E08;        // u16
    constexpr uint32_t kGuestIntroTitleTimer = 0x80299E1C;        // u16
    constexpr uint32_t kGuestIntroReentryGuard = 0x80299E04;      // u8
    constexpr uint32_t kGuestIntroLogoSkip = 0x80299FF8;          // s8
    constexpr uint32_t kGuestIntroTransitionPending = 0x80299E24; // s8
    constexpr uint32_t kGuestIntroTransitionCountdown = 0x8029A00C; // u8
    constexpr uint32_t kGuestIntroBootSpin = 0x8029A020;          // u8
    constexpr uint32_t kGuestOverlayState = 0x80204284;           // s16 (main)
    constexpr uint32_t kGuestAttractModeState = 0x80204288;       // s8 (main)
    constexpr uint32_t kGuestCurrentOverlay = 0x80152E90;         // s8 (main)
    constexpr uint32_t kGuestTransitionTimer = 0x80152E9C;        // s16 (main)
    constexpr uint32_t kGuestPendingFrames = 0x80152EBC;          // u16 (main)
    constexpr uint32_t kGuestEepromGlobal = 0x8023F2A0;           // main
    constexpr uint32_t kGuestMenuState = 0x803F6680;              // overlay2 BSS
    constexpr uint32_t kGuestInitialisationState = 0x803C0422;    // u8 overlay2
    constexpr uint32_t kGuestMenuTransition = 0x803C0426;         // s16 overlay2
    constexpr uint32_t kGuestMenuTransitionAlt = 0x803C042A;      // s16 overlay2
    constexpr uint32_t kGuestInputMode = 0x803E1BC0;              // s16 overlay2
    constexpr uint32_t kGuestGameState = 0x803F2D30;              // overlay2
    constexpr uint32_t kGuestUiFlowState = 0x803F2D10;            // overlay2

    uint16_t GuestReadU16(uint8_t *rdram, uint32_t address) {
        const gpr reg = static_cast<gpr>(static_cast<int64_t>(static_cast<int32_t>(address)));
        return MEM_HU(0, reg);
    }

    uint8_t GuestReadU8(uint8_t *rdram, uint32_t address) {
        const gpr reg = static_cast<gpr>(static_cast<int64_t>(static_cast<int32_t>(address)));
        return MEM_BU(0, reg);
    }

    int8_t GuestReadS8(uint8_t *rdram, uint32_t address) {
        const gpr reg = static_cast<gpr>(static_cast<int64_t>(static_cast<int32_t>(address)));
        return MEM_B(0, reg);
    }

    int16_t GuestReadS16(uint8_t *rdram, uint32_t address) {
        const gpr reg = static_cast<gpr>(static_cast<int64_t>(static_cast<int32_t>(address)));
        return static_cast<int16_t>(MEM_HU(0, reg));
    }

    int32_t GuestReadS32(uint8_t *rdram, uint32_t address) {
        const gpr reg = static_cast<gpr>(static_cast<int64_t>(static_cast<int32_t>(address)));
        return MEM_W(0, reg);
    }

    // Arms the runtime transition trace once. The original predicate covered
    // only the final countdown frames, which starts after the title-exit drain in
    // func_8012A400 has already run. The decisive window for the counter reset is
    // the open title gate (intro==3, count==0, spin==0) plus the Start press, so
    // arm there as well; the countdown predicate is kept for compatibility. The
    // predicates are raw guest values (not the overlay-gated diagnostic values),
    // so arming cannot be confused by a stale overlay window.
    void MaybeArmTransitionTrace(uint8_t *rdram, uint64_t t_ms) {
        if (!g_trace_requested.load(std::memory_order_relaxed) ||
            g_trace_active.load(std::memory_order_acquire)) {
            return;
        }

        const int raw_intro = GuestReadU8(rdram, kGuestIntroSceneState);
        const int raw_count = GuestReadU8(rdram, kGuestIntroTransitionCountdown);
        const int raw_spin = GuestReadU8(rdram, kGuestIntroBootSpin);
        const int16_t raw_connected = GuestReadS16(rdram, kGuestControllerConnected);
        // Same predicate the runner uses for TITLE_GATE_OPEN, without the button,
        // so arming happens on the gate frame and not after the Start drain.
        const bool gate_open = (raw_intro == 3) && (raw_count == 0) &&
                               (raw_spin == 0) && (raw_connected != 0);
        // Arm a few frames before the final countdown frame. The observed stall
        // can strike on the frame that renders count 2 -> 1 or count 1 -> 0, so a
        // predicate that only covers count <= 1 misses it.
        const bool countdown_tail = (raw_intro == 10) && (raw_count <= 3);
        if (!gate_open && !countdown_tail) {
            return;
        }

        g_trace_arm_ns.store(armTicksToNs(armGetSystemTick()), std::memory_order_release);
        g_trace_active.store(true, std::memory_order_release);
        sssvnx_trace_arm(kTraceCapacity, static_cast<uint32_t>(t_ms));
        sssvnx_log("[tr] host arm t_ms=%llu intro=%d count=%d spin=%d gate=%d capacity=%u window_ms=%llu",
            static_cast<unsigned long long>(t_ms), raw_intro, raw_count, raw_spin,
            gate_open ? 1 : 0, kTraceCapacity,
            static_cast<unsigned long long>(kTraceWindowMs));
    }

    // 60 Hz raw guest-state timeline while the trace is armed. Reads only; the
    // guest is never touched. One line per observed change.
    void SampleTransitionTrace() {
        const uint64_t now_ns = armTicksToNs(armGetSystemTick());
        const uint64_t arm_ns = g_trace_arm_ns.load(std::memory_order_relaxed);
        uint8_t *rdram = g_rdram.load(std::memory_order_acquire);
        if (rdram != nullptr) {
            const uint32_t intro = GuestReadU8(rdram, kGuestIntroSceneState);
            const uint32_t count = GuestReadU8(rdram, kGuestIntroTransitionCountdown);
            const uint32_t pending = static_cast<uint32_t>(GuestReadS8(rdram, kGuestIntroTransitionPending)) & 0xFFu;
            const uint32_t current = static_cast<uint32_t>(GuestReadS8(rdram, kGuestCurrentOverlay)) & 0xFFu;
            const uint32_t overlay = static_cast<uint32_t>(GuestReadS16(rdram, kGuestOverlayState)) & 0xFFFFu;
            const uint32_t outstanding = GuestReadU16(rdram, kGuestPendingFrames);
            const uint32_t framebuffer = GuestReadU16(rdram, 0x80152EB8); // D_80152EB8
            const uint32_t statePack = intro | (count << 8) | (pending << 16) | (current << 24);
            static uint32_t lastPack = 0xFFFFFFFFu;
            static uint32_t lastOverlay = 0xFFFFFFFFu;
            static uint32_t lastOutstanding = 0xFFFFFFFFu;
            static uint32_t lastFramebuffer = 0xFFFFFFFFu;
            if ((statePack != lastPack) || (overlay != lastOverlay) ||
                (outstanding != lastOutstanding) || (framebuffer != lastFramebuffer)) {
                sssvnx_trace_mark("GSTATE", statePack, overlay, outstanding, framebuffer);
                lastPack = statePack;
                lastOverlay = overlay;
                lastOutstanding = outstanding;
                lastFramebuffer = framebuffer;
            }
        }

        if (((now_ns - arm_ns) >= (kTraceWindowMs * 1'000'000ULL)) ||
            (sssvnx_trace_remaining() <= 0)) {
            g_trace_active.store(false, std::memory_order_release);
            sssvnx_trace_dump("window");
        }
    }

    void LogGuestControllerSample() {
        static uint32_t guest_logs = 0;
        static uint16_t last_connected = 0xFFFF;
        static uint16_t last_button = 0xFFFF;
        static int8_t last_x = 0;
        static int8_t last_y = 0;
        static uint8_t last_err = 0xFF;

        uint8_t *rdram = g_rdram.load(std::memory_order_acquire);
        if (rdram == nullptr) {
            return;
        }

        const uint16_t connected = GuestReadU16(rdram, kGuestControllerConnected);
        const uint16_t button = GuestReadU16(rdram, kGuestControllerPads);
        const int8_t x = GuestReadS8(rdram, kGuestControllerPads + 2);
        const int8_t y = GuestReadS8(rdram, kGuestControllerPads + 3);
        const uint8_t err = GuestReadU8(rdram, kGuestControllerPads + 4);

        if (connected == last_connected && button == last_button &&
            x == last_x && y == last_y && err == last_err) {
            return;
        }
        if (guest_logs >= 160) {
            return;
        }
        guest_logs++;
        last_connected = connected;
        last_button = button;
        last_x = x;
        last_y = y;
        last_err = err;
        sssvnx_log("[input] guest controller: connected=%u pad0 button=0x%04X "
                   "stick=(%d,%d) err=%u",
                   unsigned(connected), unsigned(button), int(x), int(y),
                   unsigned(err));
    }

    // Corrected title-state oracle. The previous diagnostic read the u8
    // gIntroSceneState as an s16 and treated gOverlayState==4 as the menu
    // signal. Both are wrong:
    //   * gIntroSceneState is u8; state 3 is the PRESS START title scene.
    //   * thread6_loop consumes gOverlayState==4 in the same iteration and
    //     rewrites it to 2, so 4 is normally unobservable from outside.
    //   * the overlay request is D_80152E90, and the title-exit sequence is
    //     intro 3 -> 10 -> gIntroTransitionPending -> D_80152E90=0.
    // The original Start gate (overlay1_6384F0.c, render_title_screen_frame)
    // requires START, intro==3, D_8029A00C==0 and D_8029A020==0. The gate flag
    // below is that predicate without the button, so the host can press Start
    // while the gate is genuinely open.
    void LogTitleDiagnostics(uint8_t *rdram) {
        static uint64_t start_ns = 0;
        static uint32_t log_count = 0;
        static bool last_gate_open = false;
        static bool skip_ready_logged = false;
        static bool menu_entered_logged = false;
        static int last_intro = -2;
        static int last_countdown = -2;
        static int last_spin = -2;
        static int last_reentry = -2;
        static int last_skip = -2;
        static int last_pending = -2;
        static int last_overlay = -2;
        static int last_current = -2;
        static int last_attract = -2;
        static int last_pad = -2;
        static int last_gate = -2;
        static int last_menu0 = -2;
        static int last_init = -2;
        static int last_d426 = -2;
        static int last_level = -2;
        static int last_connected = -2;

        if (start_ns == 0) {
            start_ns = armTicksToNs(armGetSystemTick());
        }
        const uint64_t t_ms = (armTicksToNs(armGetSystemTick()) - start_ns) / 1'000'000ULL;
        const uint32_t polls = g_poll_count.load(std::memory_order_relaxed);
        const uint32_t vis = g_vi_count.load(std::memory_order_relaxed);

        const int16_t overlay = GuestReadS16(rdram, kGuestOverlayState);
        const int8_t current = GuestReadS8(rdram, kGuestCurrentOverlay);
        const int16_t transition = GuestReadS16(rdram, kGuestTransitionTimer);
        const int8_t attract = GuestReadS8(rdram, kGuestAttractModeState);
        const uint16_t pending_frames = GuestReadU16(rdram, kGuestPendingFrames);
        const int16_t connected = GuestReadS16(rdram, kGuestControllerConnected);
        const uint16_t pad = GuestReadU16(rdram, kGuestControllerPads);
        const int32_t eeprom_unk8 = GuestReadS32(rdram, kGuestEepromGlobal + 8);
        const int8_t language = GuestReadS8(rdram, kGuestEepromGlobal + 0x0E);

        const bool running = ((overlay == 1) || (overlay == 2) ||
                              (overlay == 5) || (overlay == 8)) &&
                             (transition == 0);
        const bool intro_valid = running && (current == 1);
        const bool menu_valid = running && (current == 0);

        const int intro = intro_valid ? GuestReadU8(rdram, kGuestIntroSceneState) : -1;
        const int scene = intro_valid ? GuestReadU16(rdram, kGuestIntroSceneFrame) : -1;
        const int title = intro_valid ? GuestReadU16(rdram, kGuestIntroTitleTimer) : -1;
        const int reentry = intro_valid ? GuestReadU8(rdram, kGuestIntroReentryGuard) : -1;
        const int skip = intro_valid ? GuestReadS8(rdram, kGuestIntroLogoSkip) : -1;
        const int pending = intro_valid ? GuestReadS8(rdram, kGuestIntroTransitionPending) : -1;
        const int countdown = intro_valid ? GuestReadU8(rdram, kGuestIntroTransitionCountdown) : -1;
        const int spin = intro_valid ? GuestReadU8(rdram, kGuestIntroBootSpin) : -1;

        const bool gate = intro_valid && (intro == 3) && (countdown == 0) &&
                          (spin == 0) && (connected != 0);

        const int menu0 = menu_valid ? GuestReadU8(rdram, kGuestMenuState) : -1;
        const int menu26 = menu_valid ? GuestReadU8(rdram, kGuestMenuState + 0x26) : -1;
        const int menu2d = menu_valid ? GuestReadU8(rdram, kGuestMenuState + 0x2D) : -1;
        const int init = menu_valid ? GuestReadU8(rdram, kGuestInitialisationState) : -1;
        const int d426 = menu_valid ? GuestReadS16(rdram, kGuestMenuTransition) : -1;
        const int d42a = menu_valid ? GuestReadS16(rdram, kGuestMenuTransitionAlt) : -1;
        const int input_mode = menu_valid ? GuestReadS16(rdram, kGuestInputMode) : -1;
        const int level = menu_valid ? GuestReadS16(rdram, kGuestGameState + 8) : -1;
        const int unk4 = menu_valid ? GuestReadS16(rdram, kGuestGameState + 4) : -1;
        const int ui0 = menu_valid ? GuestReadS8(rdram, kGuestUiFlowState) : -1;

        const bool changed =
            (intro != last_intro) || (countdown != last_countdown) ||
            (spin != last_spin) || (reentry != last_reentry) ||
            (skip != last_skip) || (pending != last_pending) ||
            (overlay != last_overlay) || (current != last_current) ||
            (attract != last_attract) || (pad != last_pad) ||
            (gate != last_gate) || (menu0 != last_menu0) ||
            (init != last_init) || (d426 != last_d426) ||
            (level != last_level) || (connected != last_connected);
        const bool heartbeat = (polls % 60U) == 0U;

        if ((changed || heartbeat) && (log_count < 1200)) {
            log_count++;
            sssvnx_log("TITLE_DIAG: t_ms=%llu polls=%u vi=%u ov=%d cur=%d tr=%d ebc=%u "
                       "intro=%d scene=%d title=%d count=%d spin=%d reentry=%d skip=%d "
                       "pend=%d pad=%04X gate=%d conn=%d menu=%d m26=%d m2d=%d init=%d "
                       "d426=%d d42a=%d imode=%d level=%d unk4=%d ui0=%d unk8=%d lang=%d",
                static_cast<unsigned long long>(t_ms), polls, vis,
                int(overlay), int(current), int(transition), unsigned(pending_frames),
                intro, scene, title, countdown, spin, reentry, skip,
                pending, unsigned(pad), gate ? 1 : 0, int(connected),
                menu0, menu26, menu2d, init, d426, d42a, input_mode, level, unk4, ui0,
                int(eeprom_unk8), int(language));
        }

        if (gate && !last_gate_open) {
            sssvnx_log("TITLE_GATE_OPEN: t_ms=%llu polls=%u intro=%d count=%d spin=%d "
                       "conn=%d pad=%04X title=%d",
                static_cast<unsigned long long>(t_ms), polls, intro, countdown, spin,
                int(connected), unsigned(pad), title);
        }
        last_gate_open = gate;

        if (intro_valid && (intro == 0) && (scene >= 300) &&
            ((eeprom_unk8 & 1) == 0) && !skip_ready_logged) {
            skip_ready_logged = true;
            sssvnx_log("INTRO_SKIP_READY: t_ms=%llu polls=%u intro=%d scene=%d unk8=%d",
                static_cast<unsigned long long>(t_ms), polls, intro, scene,
                int(eeprom_unk8));
        }

        if (intro_valid && (intro != last_intro) && (last_intro >= 0)) {
            sssvnx_log("INTRO_SCENE: t_ms=%llu polls=%u %d -> %d scene=%d title=%d count=%d "
                       "spin=%d reentry=%d skip=%d",
                static_cast<unsigned long long>(t_ms), polls, last_intro, intro, scene,
                title, countdown, spin, reentry, skip);
        }
        if (pending > 0 && last_pending <= 0) {
            sssvnx_log("TITLE_EXIT_PENDING: t_ms=%llu polls=%u intro=%d count=%d scene=%d",
                static_cast<unsigned long long>(t_ms), polls, intro, countdown, scene);
        }
        if (current != last_current) {
            sssvnx_log("TITLE_OVERLAY: t_ms=%llu polls=%u cur=%d ov=%d tr=%d ebc=%u "
                       "pending=%d intro=%d gate=%d",
                static_cast<unsigned long long>(t_ms), polls, int(current), int(overlay),
                int(transition), unsigned(pending_frames), pending, intro, gate ? 1 : 0);
        }
        if (menu_valid && (menu0 != 0) && !menu_entered_logged) {
            menu_entered_logged = true;
            sssvnx_log("MENU_ENTERED: t_ms=%llu polls=%u menu=%d m26=%d m2d=%d init=%d "
                       "d426=%d imode=%d level=%d",
                static_cast<unsigned long long>(t_ms), polls, menu0, menu26, menu2d, init,
                d426, input_mode, level);
        }

        last_intro = intro;
        last_countdown = countdown;
        last_spin = spin;
        last_reentry = reentry;
        last_skip = skip;
        last_pending = pending;
        last_overlay = overlay;
        last_current = current;
        last_attract = attract;
        last_pad = pad;
        last_gate = gate;
        last_menu0 = menu0;
        last_init = init;
        last_d426 = d426;
        last_level = level;
        last_connected = connected;

        MaybeArmTransitionTrace(rdram, t_ms);
    }

    void PollInput() {
        g_poll_count.fetch_add(1, std::memory_order_relaxed);
        LogThreadPlacement("guest");
        sssvnx::input::Poll();
        LogGuestControllerSample();

        uint8_t *rdram = g_rdram.load(std::memory_order_acquire);
        if (rdram != nullptr) {
            LogTitleDiagnostics(rdram);
        }
    }

    bool GetInput(int controller_num, uint16_t *buttons, float *x, float *y) {
        return sssvnx::input::GetInput(controller_num, buttons, x, y);
    }

    // Returned when the real adapter throws before it can signal its own
    // failure. init_events checks valid()/get_setup_result() on the gfx thread,
    // so an exception here must never escape a std::thread entry point.
    class FailedRendererContext final : public ultramodern::renderer::RendererContext {
        public:
            FailedRendererContext() {
                setup_result = ultramodern::renderer::SetupResult::GraphicsDeviceNotFound;
                chosen_api = ultramodern::renderer::GraphicsApi::Auto;
            }

            bool valid() override { return false; }
            ultramodern::renderer::SetupResult get_setup_result() const override { return setup_result; }
            ultramodern::renderer::GraphicsApi get_chosen_api() const override { return chosen_api; }
            bool update_config(const ultramodern::renderer::GraphicsConfig &,
                               const ultramodern::renderer::GraphicsConfig &) override { return false; }
            void enable_instant_present() override {}
            void send_dl(const OSTask *) override {}
            void send_dummy_workload(uint32_t) override {}
            void update_screen() override {}
            void shutdown() override {}
            uint32_t get_display_framerate() const override { return 60; }
            float get_resolution_scale() const override { return 1.0f; }
    };

    std::unique_ptr<ultramodern::renderer::RendererContext> CreateRendererContext(
        uint8_t *rdram, ultramodern::renderer::WindowHandle window_handle, bool developer_mode) {
        try {
            return std::make_unique<sssvnx::SwitchRT64Context>(rdram, window_handle, developer_mode);
        }
        catch (const std::exception &error) {
            sssvnx_log("[renderer] exception during context construction: %s", error.what());
            sssvnx_stage_failure("renderer-exception");
            return std::make_unique<FailedRendererContext>();
        }
        catch (...) {
            sssvnx_log("[renderer] unknown exception during context construction");
            sssvnx_stage_failure("renderer-exception");
            return std::make_unique<FailedRendererContext>();
        }
    }

    void UpdateGfx(void *) {
        static uint32_t tick = 0;

        // Poll at roughly 16 ms instead of on every 1 ms Runtime tick. The
        // PadState is owned and updated by the game-thread input callbacks;
        // this thread only consumes the published quit request.
        if ((++tick % 16U) != 0U) {
            return;
        }

        g_gfx_ticks.fetch_add(1, std::memory_order_relaxed);
        LogThreadPlacement("timer");

        // Host-side liveness heartbeat. It reads only atomics, so it remains
        // valid when the guest input callback has stopped being called. A
        // frozen `polls` with a growing `vi`/`gfx` is the signature of a
        // blocked guest game thread rather than a stopped application.
        static uint64_t host_start_ns = 0;
        static uint64_t last_beat_ns = 0;
        const uint64_t now_ns = armTicksToNs(armGetSystemTick());
        if (host_start_ns == 0) {
            host_start_ns = now_ns;
        }

        if (g_trace_active.load(std::memory_order_acquire)) {
            SampleTransitionTrace();
        }

        if ((last_beat_ns == 0) || ((now_ns - last_beat_ns) >= 5'000'000'000ULL)) {
            last_beat_ns = now_ns;
            // The raw guest fields are ungated: they stay meaningful after the
            // overlay request even though the overlay-gated diagnostic values
            // become -1. They are read-only.
            int rawIntro = -1;
            int rawCount = -1;
            int rawPending = -1;
            int rawCurrent = -1;
            int rawOverlay = -1;
            int rawOutstanding = -1;
            uint8_t *rdram = g_rdram.load(std::memory_order_acquire);
            if (rdram != nullptr) {
                rawIntro = GuestReadU8(rdram, kGuestIntroSceneState);
                rawCount = GuestReadU8(rdram, kGuestIntroTransitionCountdown);
                rawPending = GuestReadS8(rdram, kGuestIntroTransitionPending);
                rawCurrent = GuestReadS8(rdram, kGuestCurrentOverlay);
                rawOverlay = GuestReadS16(rdram, kGuestOverlayState);
                rawOutstanding = GuestReadU16(rdram, kGuestPendingFrames);
            }
            sssvnx_log("[diag] host t_ms=%llu polls=%u vi=%u gfx=%u pend=%d pmax_t=%d drop_t=%d skip=%d "
                       "tr=%d rintro=%d rcount=%d rpend=%d rcur=%d rov=%d rebc=%d",
                static_cast<unsigned long long>((now_ns - host_start_ns) / 1'000'000ULL),
                g_poll_count.load(std::memory_order_relaxed),
                g_vi_count.load(std::memory_order_relaxed),
                g_gfx_ticks.load(std::memory_order_relaxed),
                sssvnx_runtime_pending_screen_updates(),
                sssvnx_runtime_max_pending_screen_updates(),
                sssvnx_runtime_dropped_screen_updates(),
                sssvnx_runtime_screen_update_skip_enabled() ? 1 : 0,
                g_trace_active.load(std::memory_order_relaxed) ? 1 : 0,
                rawIntro, rawCount, rawPending, rawCurrent, rawOverlay, rawOutstanding);
        }

        if (sssvnx::input::ConsumeQuitRequest()) {
            sssvnx_log("[input] app exit combo accepted; requesting quit");
            ultramodern::quit();
            return;
        }

        if (!appletMainLoop()) {
            sssvnx_log("[applet] exit requested");
            ultramodern::quit();
        }
    }

    void ShowError(const char *msg) {
        // A message box is a notification, not a controllable shutdown. Log it
        // and count the known failures that affect the evidence; never claim
        // success on its behalf.
        const char *text = msg != nullptr ? msg : "(null)";
        sssvnx_log("[error] message_box: %s", text);
        if (std::strstr(text, "save file") != nullptr) {
            sssvnx_stage_failure("save-write-failed");
        }
    }

    void EntrypointWithStage(uint8_t *rdram, recomp_context *ctx) {
        sssvnx_stage("entrypoint");
        g_rdram.store(rdram, std::memory_order_release);
        g_entrypoint_seen.store(true, std::memory_order_release);

        // Diagnostic isolation: switch the Runtime save path before the game's
        // single EEPROM read. Without --save-folder this is a no-op and the
        // production save is used exactly as before. With it, all reads and
        // writes go to saves/<folder>/ and the owner save is never touched.
        //
        // R33 fail-closed: the folder is created and proven writable during
        // argument validation (before recomp::start). This block re-checks the
        // path the Runtime actually selected; a mismatch aborts before the
        // game's EEPROM read instead of continuing on an invalid destination.
        if (!g_isolated_save_folder.empty()) {
            static bool applied = false;
            if (!applied) {
                applied = true;
                const std::u8string folder_u8(g_isolated_save_folder.begin(),
                                              g_isolated_save_folder.end());
                ultramodern::change_save_file(folder_u8, g_game_id);

                const std::filesystem::path actual = ultramodern::get_save_file_path();
                const std::u8string expected_name = g_game_id + u8".bin";
                const bool path_ok =
                    actual.parent_path().lexically_normal() ==
                    g_isolated_save_folder_path.lexically_normal();
                const bool name_ok = actual.filename().u8string() == expected_name;
                if (!path_ok || !name_ok) {
                    // Do not hash a path that failed the check: a mismatch must
                    // not read the production save even for metadata.
                    sssvnx_log("[save] FAIL isolated path mismatch actual=%s expected_dir=%s; not entering the game",
                        actual.string().c_str(),
                        g_isolated_save_folder_path.string().c_str());
                    sssvnx_stage_failure("isolated-save-path-mismatch");
                    ultramodern::quit();
                    return;
                }
                sssvnx_log("[save] isolated folder=%s path=%s size=%llu xxh3=%016llX",
                    g_isolated_save_folder.c_str(), actual.string().c_str(),
                    static_cast<unsigned long long>(DiagFileSize(actual)),
                    static_cast<unsigned long long>(DiagFileHash(actual)));
            }
        }

        recomp_entrypoint(rdram, ctx);
        sssvnx_stage("entrypoint-return");
    }

    std::filesystem::path FindRom(const std::filesystem::path &directory) {
        static const char *preferred[] = {
            "rom.z64",
            "sssv.us.z64",
            "sssv.n64.us.1.0.z64",
        };

        for (const char *name : preferred) {
            std::error_code ec;
            const auto candidate = directory / name;
            if (std::filesystem::is_regular_file(candidate, ec) && !ec) {
                return candidate;
            }
        }

        std::error_code ec;
        for (const auto &entry : std::filesystem::directory_iterator(directory, ec)) {
            if (ec) {
                break;
            }
            if (!entry.is_regular_file(ec) || ec) {
                continue;
            }
            std::string extension = entry.path().extension().string();
            for (char &c : extension) {
                c = char(std::tolower(static_cast<unsigned char>(c)));
            }
            if (extension == ".z64") {
                return entry.path();
            }
        }
        return {};
    }

    const char *ValidationName(recomp::RomValidationError error) {
        switch (error) {
            case recomp::RomValidationError::Good: return "good";
            case recomp::RomValidationError::FailedToOpen: return "failed-to-open";
            case recomp::RomValidationError::NotARom: return "not-a-rom";
            case recomp::RomValidationError::IncorrectRom: return "incorrect-rom";
            case recomp::RomValidationError::NotYet: return "not-yet";
            case recomp::RomValidationError::IncorrectVersion: return "incorrect-version";
            case recomp::RomValidationError::OtherError: return "other-error";
        }
        return "unknown";
    }

    uint32_t g_fixture_checks = 0;
    uint32_t g_fixture_failures = 0;

    void MemoryFixtureLine(const char *line, void *) {
        if (line == nullptr) {
            return;
        }
        if (std::strstr(line, "[PASS]") != nullptr) {
            g_fixture_checks++;
        }
        else if (std::strstr(line, "[FAIL]") != nullptr) {
            g_fixture_checks++;
            g_fixture_failures++;
        }
        sssvnx_log("%s", line);
    }

    int RunMemoryFixture() {
        // Reuse the hardware-validated T05a 78-check fixture against the exact
        // allocator the Runtime uses. This mode does not execute the game.
        sssvnx_log("[memfixture] allocate/selftest/release begin");
        uint8_t *rdram = sssvnx_rdram_allocate(64ULL * 1024ULL * 1024ULL);
        if (rdram == nullptr) {
            sssvnx_log("[memfixture] allocation failed");
            g_fixture_failures++;
            return 1;
        }

        const int failures = sssv::memprobe::run_mem_probe(
            rdram, 64ULL * 1024ULL * 1024ULL, MemoryFixtureLine, nullptr);
        const int release_result = sssvnx_rdram_release(rdram);
        if (release_result != 0) {
            g_fixture_failures++;
        }
        sssvnx_log("[memfixture] release result=%d", release_result);
        return failures;
    }

    // -----------------------------------------------------------------------
    // Isolated Runtime persistence diagnostic (2026-12-12).
    //
    // This mode replaces the game entrypoint with a disposable Runtime save
    // round trip. It uses the actual registered save type, the actual save
    // buffer, the actual saving thread, the actual EEPROM entry points and the
    // actual finalize helper. It never touches the production save file: the
    // Runtime save path is switched to a run-id subfolder under the isolated
    // project saves directory before any write.
    // -----------------------------------------------------------------------
    enum class SaveDiagPhase { None, First, Verify };
    SaveDiagPhase g_save_diag_phase = SaveDiagPhase::None;
    std::string g_save_diag_folder;
    constexpr size_t kSaveDiagSize = 0x200; // EEPROM 4 kbit = 512 bytes
    constexpr uint32_t kSaveDiagWriteOffset = 0x1000;
    constexpr uint32_t kSaveDiagReadOffset = 0x2000;
    // The recompiled EEPROM entry points take a guest KSEG0 address; MEM_B
    // subtracts 0xFFFFFFFF80000000. Passing a raw RDRAM offset here addresses
    // 2 GiB past the allocation.
    constexpr gpr kSaveDiagWriteAddress = 0xFFFFFFFF80000000ULL + kSaveDiagWriteOffset;
    constexpr gpr kSaveDiagReadAddress = 0xFFFFFFFF80000000ULL + kSaveDiagReadOffset;

    uint64_t DiagHash(const std::vector<uint8_t> &data) {
        return XXH3_64bits(data.data(), data.size());
    }

    std::vector<uint8_t> MakeDiagPayload(char tag) {
        std::vector<uint8_t> data(kSaveDiagSize, 0);
        const char magic[] = "SSSVNX-SAVE-DIAG-";
        std::memcpy(data.data(), magic, sizeof(magic) - 1);
        data[sizeof(magic) - 1] = static_cast<uint8_t>(tag);
        for (size_t i = sizeof(magic); i < data.size(); i++) {
            data[i] = static_cast<uint8_t>((i * 37u + static_cast<uint8_t>(tag) * 11u) & 0xFFu);
        }
        return data;
    }

    void DiagCheck(const char *name, bool ok, const char *detail = "") {
        if (!ok) {
            g_failures.fetch_add(1, std::memory_order_acq_rel);
        }
        g_checks.fetch_add(1, std::memory_order_acq_rel);
        sssvnx_log("SAVE_DIAG: %s %s%s%s", ok ? "PASS" : "FAIL", name,
            detail[0] != '\0' ? " " : "", detail);
    }

    // Platform-behavior observations (ENOSYS/rename semantics). They are
    // recorded but do not fail the run if a future firmware/libnx changes them.
    void DiagObserve(const char *name, bool expected, const char *detail = "") {
        g_checks.fetch_add(1, std::memory_order_acq_rel);
        sssvnx_log("SAVE_DIAG: %s %s%s%s", expected ? "OBSERVED" : "UNEXPECTED", name,
            detail[0] != '\0' ? " " : "", detail);
    }

    bool DiagTempExists(const std::filesystem::path &primary) {
        std::error_code ec;
        const bool exists = std::filesystem::exists(primary.string() + ".temp", ec);
        return exists && !ec;
    }

    bool DiagReadFile(const std::filesystem::path &path, std::vector<uint8_t> &out) {
        std::ifstream file{path, std::ios::binary};
        if (!file.good()) {
            return false;
        }
        out.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        return !file.bad();
    }

    bool DiagFileEquals(const std::filesystem::path &path, const std::vector<uint8_t> &expected) {
        std::vector<uint8_t> actual;
        return DiagReadFile(path, actual) && actual == expected;
    }

    uint64_t DiagFileHash(const std::filesystem::path &path) {
        std::vector<uint8_t> actual;
        if (!DiagReadFile(path, actual) || actual.empty()) {
            return 0;
        }
        return XXH3_64bits(actual.data(), actual.size());
    }

    uintmax_t DiagFileSize(const std::filesystem::path &path) {
        std::error_code ec;
        const uintmax_t size = std::filesystem::file_size(path, ec);
        return ec ? uintmax_t(-1) : size;
    }

    bool WaitForDiagFile(const std::filesystem::path &path, const std::vector<uint8_t> &expected,
                         uint64_t timeout_ms) {
        const uint64_t deadline = armTicksToNs(armGetSystemTick()) + timeout_ms * 1'000'000ULL;
        while (armTicksToNs(armGetSystemTick()) < deadline) {
            if (DiagFileEquals(path, expected)) {
                return true;
            }
            SleepMilliseconds(50);
        }
        const bool ok = DiagFileEquals(path, expected);
        if (!ok) {
            sssvnx_log("[save-diag] wait failed path=%s size=%llu xxh3=%016llX expected_xxh3=%016llX",
                path.string().c_str(),
                static_cast<unsigned long long>(DiagFileSize(path)),
                static_cast<unsigned long long>(DiagFileHash(path)),
                static_cast<unsigned long long>(DiagHash(expected)));
        }
        return ok;
    }

    void DiagWriteGuest(uint8_t *rdram, uint32_t offset, const std::vector<uint8_t> &data) {
        std::memcpy(rdram + offset, data.data(), data.size());
    }

    void DiagReadGuest(uint8_t *rdram, uint32_t offset, std::vector<uint8_t> &data) {
        data.assign(rdram + offset, rdram + offset + kSaveDiagSize);
    }

    // MEM_B applies the N64 big-endian byte order (^3 within each word). The
    // save file stores the guest byte sequence, so the staging buffer must be
    // word-reversed on write and the read result reversed back. The transform
    // is its own inverse.
    std::vector<uint8_t> SwapWords(const std::vector<uint8_t> &in) {
        std::vector<uint8_t> out(in.size());
        for (size_t i = 0; i < in.size(); i++) {
            out[i] = in[(i & ~size_t{3}) + 3 - (i & 3)];
        }
        return out;
    }

    void DiagEepromWrite(uint8_t *rdram, const std::vector<uint8_t> &payload, char tag) {
        DiagWriteGuest(rdram, kSaveDiagWriteOffset, SwapWords(payload));
        recomp_context ctx{};
        ctx.r5 = 0; // EEPROM address 0
        ctx.r6 = kSaveDiagWriteAddress;
        ctx.r7 = static_cast<gpr>(kSaveDiagSize);
        osEepromLongWrite_recomp(rdram, &ctx);
        sssvnx_log("[save-diag] eeprom-write tag=%c size=%zu xxh3=%016llX",
            tag, payload.size(), static_cast<unsigned long long>(DiagHash(payload)));
    }

    void DiagEepromRead(uint8_t *rdram, std::vector<uint8_t> &payload) {
        recomp_context ctx{};
        ctx.r5 = 0;
        ctx.r6 = kSaveDiagReadAddress;
        ctx.r7 = static_cast<gpr>(kSaveDiagSize);
        osEepromLongRead_recomp(rdram, &ctx);
        std::vector<uint8_t> guest;
        DiagReadGuest(rdram, kSaveDiagReadOffset, guest);
        payload = SwapWords(guest);
        sssvnx_log("[save-diag] eeprom-read size=%zu xxh3=%016llX",
            payload.size(), static_cast<unsigned long long>(DiagHash(payload)));
    }

    void RunSaveDiagHelperTests(const std::filesystem::path &dir) {
        std::error_code ec;
        const auto manual = dir / "manual.bin";
        const auto manual_temp = dir / "manual.bin.temp";
        const auto manual_backup = dir / "manual.bin.bak";
        std::filesystem::remove(manual, ec);
        std::filesystem::remove(manual_temp, ec);
        std::filesystem::remove(manual_backup, ec);

        const std::vector<uint8_t> payload_m = MakeDiagPayload('M');
        {
            std::ofstream file = recomp::open_output_file_with_backup(manual, std::ios::binary);
            file.write(reinterpret_cast<const char *>(payload_m.data()), payload_m.size());
            file.close();
        }
        const bool first_ok = recomp::finalize_output_file_with_backup(manual, kSaveDiagSize);
        DiagCheck("helper-first-save", first_ok && DiagFileEquals(manual, payload_m));

        {
            std::ofstream file = recomp::open_output_file_with_backup(manual, std::ios::binary);
            file.write(reinterpret_cast<const char *>(payload_m.data()), 100);
            file.close();
        }
        const bool short_ok = recomp::finalize_output_file_with_backup(manual, kSaveDiagSize);
        DiagCheck("short-temp-rejected",
            !short_ok && DiagFileEquals(manual, payload_m) && DiagFileSize(manual_temp) == 100);

        // Establish a valid backup with no primary and verify the Runtime read
        // helper falls back to it instead of returning an empty buffer.
        const auto fallback_primary = dir / "fallback.bin";
        const auto fallback_backup = dir / "fallback.bin.bak";
        std::filesystem::remove(fallback_primary, ec);
        std::filesystem::remove(fallback_backup, ec);
        {
            std::ofstream file = recomp::open_output_file_with_backup(fallback_primary, std::ios::binary);
            file.write(reinterpret_cast<const char *>(payload_m.data()), payload_m.size());
            file.close();
        }
        bool fallback_setup = recomp::finalize_output_file_with_backup(fallback_primary, kSaveDiagSize);
        std::filesystem::rename(fallback_primary, fallback_backup, ec);
        fallback_setup = fallback_setup && !ec;

        std::vector<uint8_t> fallback_read(kSaveDiagSize, 0);
        {
            std::ifstream file = recomp::open_input_file_with_backup(fallback_primary, std::ios::binary);
            if (file.good()) {
                file.read(reinterpret_cast<char *>(fallback_read.data()), fallback_read.size());
                fallback_read.resize(static_cast<size_t>(file.gcount()));
            }
        }
        DiagCheck("backup-read-fallback",
            fallback_setup && fallback_read == payload_m);

        // Reproduce the exact libstdc++/libnx interaction on disposable files:
        // copy_file opens the destination with O_TRUNC, then fchmod fails.
        const auto copy_src = dir / "copy-src.bin";
        const auto copy_dst = dir / "copy-dst.bin";
        {
            std::ofstream file{copy_src, std::ios::binary};
            file.write(reinterpret_cast<const char *>(payload_m.data()), payload_m.size());
        }
        {
            std::ofstream file{copy_dst, std::ios::binary};
            const char old_data[8] = { 'O', 'L', 'D', 'D', 'A', 'T', 'A', '\0' };
            file.write(old_data, sizeof(old_data));
        }
        std::error_code copy_ec;
        std::filesystem::copy_file(copy_src, copy_dst,
            std::filesystem::copy_options::overwrite_existing, copy_ec);
        char copy_detail[192] = {};
        std::snprintf(copy_detail, sizeof(copy_detail), "ec=%d category=%s message=%s dest_size=%llu",
            copy_ec.value(), copy_ec.category().name(), copy_ec.message().c_str(),
            static_cast<unsigned long long>(DiagFileSize(copy_dst)));
        sssvnx_log("[save-diag] copy_file %s", copy_detail);
        DiagObserve("copy-file-reports-error", static_cast<bool>(copy_ec), copy_detail);
        DiagObserve("copy-file-truncates-dest", DiagFileSize(copy_dst) == 0);

        const auto perm_path = dir / "perm.bin";
        {
            std::ofstream file{perm_path, std::ios::binary};
            file.write("perm", 4);
        }
        errno = 0;
        const int chmod_result = ::chmod(perm_path.string().c_str(), 0644);
        const int chmod_errno = errno;
        char chmod_detail[128] = {};
        std::snprintf(chmod_detail, sizeof(chmod_detail), "result=%d errno=%d (%s)",
            chmod_result, chmod_errno, std::strerror(chmod_errno));
        sssvnx_log("[save-diag] chmod %s", chmod_detail);
        DiagObserve("chmod-enosys", chmod_result == -1 && chmod_errno == ENOSYS, chmod_detail);

        const int perm_fd = ::open(perm_path.string().c_str(), O_RDONLY);
        errno = 0;
        const int fchmod_result = perm_fd >= 0 ? ::fchmod(perm_fd, 0644) : -1;
        const int fchmod_errno = errno;
        if (perm_fd >= 0) {
            ::close(perm_fd);
        }
        char fchmod_detail[128] = {};
        std::snprintf(fchmod_detail, sizeof(fchmod_detail), "result=%d errno=%d (%s)",
            fchmod_result, fchmod_errno, std::strerror(fchmod_errno));
        sssvnx_log("[save-diag] fchmod %s", fchmod_detail);
        DiagObserve("fchmod-enosys", fchmod_result == -1 && fchmod_errno == ENOSYS, fchmod_detail);

        // Record the filesystem's own rename-with-existing-destination
        // behavior; the finalize path removes the backup first either way.
        const auto rename_a = dir / "rename-a.bin";
        const auto rename_b = dir / "rename-b.bin";
        {
            std::ofstream file{rename_a, std::ios::binary};
            file.write("NEW", 3);
        }
        {
            std::ofstream file{rename_b, std::ios::binary};
            file.write("OLD", 3);
        }
        std::error_code rename_ec;
        std::filesystem::rename(rename_a, rename_b, rename_ec);
        char rename_detail[160] = {};
        std::snprintf(rename_detail, sizeof(rename_detail),
            "ec=%d category=%s dest_size=%llu source_exists=%d",
            rename_ec.value(), rename_ec.category().name(),
            static_cast<unsigned long long>(DiagFileSize(rename_b)),
            std::filesystem::exists(rename_a) ? 1 : 0);
        sssvnx_log("[save-diag] rename-existing-destination %s", rename_detail);
        DiagObserve("rename-existing-reported", true, rename_detail);
    }

    void RunSaveDiagFirst(uint8_t *rdram, const std::filesystem::path &primary,
                          const std::filesystem::path &backup) {
        const std::vector<uint8_t> payload_a = MakeDiagPayload('A');
        const std::vector<uint8_t> payload_b = MakeDiagPayload('B');
        const std::vector<uint8_t> payload_c = MakeDiagPayload('C');

        DiagEepromWrite(rdram, payload_a, 'A');
        DiagCheck("first-save", WaitForDiagFile(primary, payload_a, 10000));

        DiagEepromWrite(rdram, payload_b, 'B');
        const bool replacement_ok = WaitForDiagFile(primary, payload_b, 10000);
        const bool backup_ok = WaitForDiagFile(backup, payload_a, 10000);
        DiagCheck("replacement-save", replacement_ok);
        DiagCheck("previous-generation-backup", backup_ok);
        DiagCheck("no-temp-after-success", !DiagTempExists(primary));

        // Exercise the actual read path with a truncated primary and a valid
        // backup. Without the short-read fallback the Runtime would zero-fill
        // the buffer instead of loading the available backup.
        {
            std::error_code ec;
            const std::filesystem::path saves_root = primary.parent_path().parent_path();
            const std::string fallback_folder = g_save_diag_folder + "-fb";
            const std::filesystem::path fallback_dir = saves_root / fallback_folder;
            std::filesystem::create_directories(fallback_dir, ec);
            const std::filesystem::path fallback_primary = fallback_dir / "sssv.n64.us.1.0.bin";
            const std::filesystem::path fallback_backup = fallback_dir / "sssv.n64.us.1.0.bin.bak";
            const std::vector<uint8_t> payload_k = MakeDiagPayload('K');
            {
                std::ofstream file{fallback_primary, std::ios::binary};
                file.close();
            }
            {
                std::ofstream file{fallback_backup, std::ios::binary};
                file.write(reinterpret_cast<const char *>(payload_k.data()), payload_k.size());
                file.close();
            }
            const std::u8string fallback_name(fallback_folder.begin(), fallback_folder.end());
            ultramodern::change_save_file(fallback_name, u8"sssv.n64.us.1.0");
            std::vector<uint8_t> loaded_k;
            DiagEepromRead(rdram, loaded_k);
            DiagCheck("runtime-short-primary-fallback", loaded_k == payload_k,
                "the Runtime read path loaded the valid backup after a short primary");

            const std::u8string main_name(g_save_diag_folder.begin(), g_save_diag_folder.end());
            ultramodern::change_save_file(main_name, u8"sssv.n64.us.1.0");
        }

        RunSaveDiagHelperTests(primary.parent_path());

        // Leave one write pending across the controlled quit. The saving
        // thread must finish it before join_saving_thread returns. This is a
        // best-effort exercise: the thread may process C before quit() is
        // called, so final content alone does not prove the drain path won the
        // race; the code removes that race by construction.
        DiagEepromWrite(rdram, payload_c, 'C');
        sssvnx_log("[save-diag] controlled quit requested with a pending final write");
    }

    void RunSaveDiagVerify(uint8_t *rdram, const std::filesystem::path &primary,
                           const std::filesystem::path &backup) {
        const std::vector<uint8_t> payload_b = MakeDiagPayload('B');
        const std::vector<uint8_t> payload_c = MakeDiagPayload('C');

        std::vector<uint8_t> loaded(kSaveDiagSize, 0);
        DiagEepromRead(rdram, loaded);
        DiagCheck("cross-process-runtime-load", loaded == payload_c,
            "the EEPROM read path returns the persisted primary contents");
        DiagCheck("cross-process-file-primary", DiagFileEquals(primary, payload_c));
        DiagCheck("cross-process-file-backup", DiagFileEquals(backup, payload_b));
    }

    void SaveDiagEntrypoint(uint8_t *rdram, recomp_context *) {
        sssvnx_stage("entrypoint");
        const std::u8string folder(g_save_diag_folder.begin(), g_save_diag_folder.end());
        ultramodern::change_save_file(folder, u8"sssv.n64.us.1.0");
        const std::filesystem::path primary = ultramodern::get_save_file_path();
        std::filesystem::path backup = primary;
        backup += ".bak";
        sssvnx_log("[save-diag] phase=%s path=%s",
            g_save_diag_phase == SaveDiagPhase::First ? "first" : "verify",
            primary.string().c_str());

        if (g_save_diag_phase == SaveDiagPhase::First) {
            RunSaveDiagFirst(rdram, primary, backup);
        }
        else {
            RunSaveDiagVerify(rdram, primary, backup);
        }

        ultramodern::quit();
    }

    void SaveDiagAfterRuntime() {
        if (g_save_diag_phase == SaveDiagPhase::None) {
            const std::filesystem::path primary = ultramodern::get_save_file_path();
            std::filesystem::path backup = primary;
            backup += ".bak";
            sssvnx_log("[save] primary_size=%llu backup_size=%llu temp_exists=%d",
                static_cast<unsigned long long>(DiagFileSize(primary)),
                static_cast<unsigned long long>(DiagFileSize(backup)),
                DiagTempExists(primary) ? 1 : 0);
            return;
        }

        const std::u8string folder(g_save_diag_folder.begin(), g_save_diag_folder.end());
        (void)folder;
        // The saving thread has already been joined, so the Runtime still holds
        // the isolated path (change_save_file would wait for that dead thread).
        const std::filesystem::path primary = ultramodern::get_save_file_path();
        std::filesystem::path backup = primary;
        backup += ".bak";
        const std::vector<uint8_t> payload_b = MakeDiagPayload('B');
        const std::vector<uint8_t> payload_c = MakeDiagPayload('C');

        sssvnx_log("[save-diag] final primary_size=%llu backup_size=%llu temp_exists=%d primary_xxh3=%016llX backup_xxh3=%016llX",
            static_cast<unsigned long long>(DiagFileSize(primary)),
            static_cast<unsigned long long>(DiagFileSize(backup)),
            DiagTempExists(primary) ? 1 : 0,
            static_cast<unsigned long long>(DiagFileHash(primary)),
            static_cast<unsigned long long>(DiagFileHash(backup)));

        if (g_save_diag_phase == SaveDiagPhase::First) {
            DiagCheck("shutdown-drained-final-write", DiagFileEquals(primary, payload_c));
            DiagCheck("shutdown-preserved-backup", DiagFileEquals(backup, payload_b));
        }
        else {
            DiagCheck("verify-process-primary", DiagFileEquals(primary, payload_c));
            DiagCheck("verify-process-backup", DiagFileEquals(backup, payload_b));
        }
    }
}

extern "C" void sssvnx_log_thread_placement(const char *role) {
    LogThreadPlacement(role != nullptr ? role : "unknown");
}

extern "C" void sssvnx_stage(const char *name) {
    g_checks.fetch_add(1, std::memory_order_acq_rel);
    if (name != nullptr) {
        if (std::strcmp(name, "entrypoint") == 0) {
            g_entrypoint_seen.store(true, std::memory_order_release);
        }
        else if (std::strcmp(name, "first-send-dl") == 0) {
            g_first_task_ns.store(armTicksToNs(armGetSystemTick()), std::memory_order_release);
        }
    }
    sssvnx_log("STAGE: %s", name != nullptr ? name : "(null)");
}

extern "C" void sssvnx_stage_failure(const char *name) {
    g_failures.fetch_add(1, std::memory_order_acq_rel);
    sssvnx_log("FAIL: %s", name != nullptr ? name : "(null)");
}

int main(int argc, char **argv) {
    appletSetAutoSleepDisabled(true);

    const bool socket_ready = R_SUCCEEDED(socketInitializeDefault());

    mkdir("sdmc:/switch", 0777);
    mkdir(kConfigPath, 0777);
    mkdir("sdmc:/switch/sssvnx-game/saves", 0777);
    if (!sssvnx::log_open(kLogPath)) {
        sssvnx_log("[log] durable log unavailable; live nxlink only");
    }

    {
        u64 process_mask = 0;
        const Result mask_rc = svcGetInfo(&process_mask, InfoType_CoreMask,
                                          CUR_PROCESS_HANDLE, 0);
        sssvnx_log("[thread] process core mask=0x%llX rc=%08X",
            static_cast<unsigned long long>(process_mask), uint32_t(mask_rc));
    }

    const std::string run_id = ArgValue(argc, argv, "--run-id=");
    const std::string seconds_text = ArgValue(argc, argv, "--seconds=");
    const uint64_t run_seconds = ParseSeconds(seconds_text);
    const std::string task_grace_text = ArgValue(argc, argv, "--task-grace=");
    const uint64_t task_grace_seconds = ParseGraceSeconds(task_grace_text);

    if (!run_id.empty() && !IsValidRunId(run_id)) {
        sssvnx_log("[i] invalid --run-id (expected [A-Za-z0-9._-]{1,64}); refusing to continue");
        sssvnx::log_close();
        if (socket_ready) {
            socketExit();
        }
        appletSetAutoSleepDisabled(false);
        return EXIT_FAILURE;
    }

    const std::string save_diag = ArgValue(argc, argv, "--save-diag=");
    if (!save_diag.empty()) {
        if (run_id.empty()) {
            sssvnx_log("[save-diag] --save-diag requires a unique --run-id; refusing to continue");
            sssvnx::log_close();
            if (socket_ready) {
                socketExit();
            }
            appletSetAutoSleepDisabled(false);
            return EXIT_FAILURE;
        }
        if (save_diag == "first") {
            g_save_diag_phase = SaveDiagPhase::First;
        }
        else if (save_diag == "verify") {
            g_save_diag_phase = SaveDiagPhase::Verify;
        }
        else {
            sssvnx_log("[save-diag] unknown phase '%s' (expected first|verify); refusing to continue",
                save_diag.c_str());
            sssvnx::log_close();
            if (socket_ready) {
                socketExit();
            }
            appletSetAutoSleepDisabled(false);
            return EXIT_FAILURE;
        }
        g_save_diag_folder = "save-diag-" + run_id;
        const std::string save_diag_folder_arg = ArgValue(argc, argv, "--save-diag-folder=");
        if (!save_diag_folder_arg.empty()) {
            g_save_diag_folder = save_diag_folder_arg;
        }
        if (!IsValidRunId(g_save_diag_folder) || g_save_diag_folder.size() > 64 ||
            g_save_diag_folder == "." || g_save_diag_folder == "..") {
            sssvnx_log("[save-diag] invalid --save-diag-folder (expected [A-Za-z0-9._-]{1,64}, not . or ..); refusing to continue");
            sssvnx::log_close();
            if (socket_ready) {
                socketExit();
            }
            appletSetAutoSleepDisabled(false);
            return EXIT_FAILURE;
        }
        sssvnx_log("[save-diag] enabled phase=%s folder=%s",
            save_diag.c_str(), g_save_diag_folder.c_str());
    }

    // Diagnostic isolation for a disposable save identity. The currently
    // verified progress save is the owner's; this option never changes it.
    g_isolated_save_folder = ArgValue(argc, argv, "--save-folder=");
    if (!g_isolated_save_folder.empty()) {
        if (g_save_diag_phase != SaveDiagPhase::None) {
            sssvnx_log("[save] --save-folder is incompatible with --save-diag; refusing to continue");
            sssvnx::log_close();
            if (socket_ready) {
                socketExit();
            }
            appletSetAutoSleepDisabled(false);
            return EXIT_FAILURE;
        }
        if (!sssvnx::IsValidSaveFolderName(g_isolated_save_folder)) {
            sssvnx_log("[save] invalid --save-folder (expected [A-Za-z0-9._-]{1,64}, not . or ..); refusing to continue");
            sssvnx::log_close();
            if (socket_ready) {
                socketExit();
            }
            appletSetAutoSleepDisabled(false);
            return EXIT_FAILURE;
        }

        // Create and prove the destination before recomp::start. A failure here
        // must not be deferred: change_save_file has no error return, and the
        // Runtime would otherwise read/write an unusable path (R33).
        std::error_code save_ec;
        const sssvnx::SaveFolderResult save_result =
            sssvnx::PrepareIsolatedSaveFolder(kConfigPath, g_isolated_save_folder,
                                              g_isolated_save_folder_path, save_ec);
        if (save_result != sssvnx::SaveFolderResult::Ok) {
            sssvnx_log("[save] FAIL isolated folder=%s result=%s ec=%d; refusing to continue",
                g_isolated_save_folder.c_str(),
                sssvnx::SaveFolderResultName(save_result), save_ec.value());
            sssvnx::log_close();
            if (socket_ready) {
                socketExit();
            }
            appletSetAutoSleepDisabled(false);
            return EXIT_FAILURE;
        }

        sssvnx_log("[save] isolated save folder=%s path=%s (production save untouched)",
            g_isolated_save_folder.c_str(),
            g_isolated_save_folder_path.string().c_str());
    }

    // Reference-derived ScreenUpdateAction backlog control (Runtime patch 0005,
    // MegaMan64Recomp-NX 3970135). Disabled by default: --perf-screen-skip=on
    // runs the same artifact with the stale-update skip, so the baseline and the
    // candidate differ by exactly one controlled variable. It never skips
    // display lists, VI/AI messages or SP/DP completions.
    const std::string screen_skip_text = ArgValue(argc, argv, "--perf-screen-skip=");
    const bool screen_skip = (screen_skip_text == "on") || (screen_skip_text == "1");
    sssvnx::SetScreenUpdateSkipEnabled(screen_skip);

    // M04 controlled diagnostic only. Default is the production RT64 default
    // (render-to-RAM on); --perf-render-to-ram=off is not a production setting
    // because the original title/transition paths read the colour framebuffer.
    const std::string render_to_ram_text = ArgValue(argc, argv, "--perf-render-to-ram=");
    const bool render_to_ram = !((render_to_ram_text == "off") || (render_to_ram_text == "0"));
    sssvnx::SetRenderToRamEnabled(render_to_ram);

    // M04 performance recovery III (2026-12-13) single-pass candidate. Default
    // off (the full renderer). It keeps renderToRAM, keeps the native
    // framebuffer render and removes the secondary full-scene render; the VI is
    // presented from the guest-visible RDRAM framebuffer. The mode is fixed
    // before the render threads start and is rejected for a non-native-quality
    // configuration.
    const std::string single_pass_text = ArgValue(argc, argv, "--perf-single-pass=");
    const bool single_pass = (single_pass_text == "on") || (single_pass_text == "1");
    sssvnx::SetSinglePassEnabled(single_pass);

    // RT64's desktop idle-work workaround. Default on, matching upstream. The
    // Switch integration shares one NVK graphics queue, so the artificial
    // dispatches are measured before any claim is made about them.
    const std::string idle_work_text = ArgValue(argc, argv, "--perf-idle-work=");
    const bool idle_work = !((idle_work_text == "off") || (idle_work_text == "0"));
    sssvnx::SetIdleWorkEnabled(idle_work);

    // M04 title-exit transition trace (2026-12-13). Default off. When requested
    // it arms once, at the title-exit countdown, and stops on its own after a
    // fixed line budget or wall-clock window. Read-only, no guest state change.
    const std::string trace_transition_text = ArgValue(argc, argv, "--trace-transition=");
    const bool trace_transition = (trace_transition_text == "on") || (trace_transition_text == "1");
    g_trace_requested.store(trace_transition, std::memory_order_release);

    const bool no_readback = HasFlag(argc, argv, "--no-readback");
    const bool readback = HasFlag(argc, argv, "--readback");
    if (readback && !no_readback) {
        sssvnx::SetFrameReadbackEnabled(true);
    }
    else {
        sssvnx::SetFrameReadbackEnabled(false);
    }

#ifdef SSSVNX_T06_TRACE
    const std::string trace_mask_text = ArgValue(argc, argv, "--trace=");
    const uint32_t trace_mask = trace_mask_text.empty() ? SSSVNX_T06_LOG_ALL : ParseTraceMask(trace_mask_text);
    sssvnx_t06_set_log_mask(trace_mask);
#endif

    sssvnx_stage("native-entry");
    sssvnx_log("=== SSSVRecomp-NX T06 native SSSV bootstrap ===");
    sssvnx_log("[i] build: %s", SSSVNX_GAME_BUILD_ID);
    sssvnx_log("[i] applet type: %d", int(appletGetAppletType()));
    sssvnx_log("[i] watchdog seconds: %llu", static_cast<unsigned long long>(run_seconds));

    int nxlink_fd = -1;
    if (socket_ready) {
        for (int attempt = 0; attempt < 12; attempt++) {
            nxlink_fd = nxlinkConnectToHost(true, true);
            if (nxlink_fd >= 0) {
                break;
            }
            svcSleepThread(250'000'000ULL);
        }
    }

    // The pre-connection header above only reaches the durable log. Repeat the
    // run identity and build line after the live nxlink stream exists so the
    // host harness can key on the unique marker.
    sssvnx_log("[i] nxlink fd: %d", nxlink_fd);
    if (!run_id.empty()) {
        sssvnx_log("RUN_ID=%s", run_id.c_str());
    }
    sssvnx_log("[i] build: %s applet=%d watchdog=%llu",
        SSSVNX_GAME_BUILD_ID, int(appletGetAppletType()),
        static_cast<unsigned long long>(run_seconds));
    sssvnx_log("[i] stale screen-update skip: %s", screen_skip ? "on" : "off");
    sssvnx_log("[i] single-pass candidate: %s", single_pass ? "requested" : "off");
    sssvnx_log("[i] RT64 idle GPU work: %s", idle_work ? "on" : "off");
    sssvnx_log("[i] transition trace: %s", trace_transition ? "on (diagnostic)" : "off");
    sssvnx_log("[i] frame readback: %s", (readback && !no_readback) ? "enabled (diagnostic)" : "disabled");

    if (HasFlag(argc, argv, "--mem-probe")) {
        sssvnx_log("STAGE: memfixture-mode");
        const int failures = RunMemoryFixture();
        sssvnx_log("MEMFIXTURE: %s checks=%u failures=%u",
            (failures == 0 && g_fixture_failures == 0) ? "PASS" : "FAIL",
            g_fixture_checks, g_fixture_failures);
        sssvnx_log("RESULT: %s stage=memfixture checks=%u failures=%u",
            (failures == 0 && g_fixture_failures == 0) ? "PASS" : "FAIL",
            g_fixture_checks, g_fixture_failures);
        sssvnx_log("APP_EXIT=clean");
        sssvnx::log_close();
        if (socket_ready) {
            socketExit();
        }
        appletSetAutoSleepDisabled(false);
        return (failures == 0 && g_fixture_failures == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    recomp::register_config_path(kConfigPath);

    // select_rom() requires the game id to be registered first (it returns
    // OtherError for an unknown id). Register the real game entry before ROM
    // validation, exactly as the pinned frontend does.
    std::u8string &game_id = g_game_id;

    recomp::GameEntry game{};
    game.rom_hash = 0x912A068AADB0D0C5ULL;
    game.internal_name = "SILICON VALLEY";
    game.display_name = "Space Station Silicon Valley";
    game.game_id = game_id;
    game.mod_game_id = "sssv";
    game.save_type = recomp::SaveType::Eep4k;
    game.is_enabled = true;
    game.entrypoint_address = get_entrypoint_address();
    game.entrypoint = (g_save_diag_phase == SaveDiagPhase::None) ? EntrypointWithStage : SaveDiagEntrypoint;
    game.on_init_callback = [](uint8_t *, recomp_context *) {
        // librecomp clears func_map during init_overlays(); the absolute
        // 0x8Fxxxxxx patch bridges must be restored before game execution.
        sssv::restore_runtime_patch_symbols();
    };

    recomp::register_game(game);
    sssv::register_overlays();
    sssv::register_patches();
    sssvnx_log("[game] registered id=%s entrypoint=0x%08llX save=Eep4k",
        reinterpret_cast<const char *>(game_id.c_str()),
        static_cast<unsigned long long>(game.entrypoint_address));

    const std::filesystem::path rom_path = FindRom(kConfigPath);
    if (rom_path.empty()) {
        sssvnx_stage_failure("rom-missing");
        sssvnx_log("[rom] no .z64 file under %s", kConfigPath);
        FinalResult("rom-missing", false);
        sssvnx::log_close();
        if (socket_ready) {
            socketExit();
        }
        appletSetAutoSleepDisabled(false);
        return EXIT_FAILURE;
    }

    std::error_code size_error;
    const auto rom_size = std::filesystem::file_size(rom_path, size_error);
    sssvnx_log("[rom] path=%s size=%llu", rom_path.string().c_str(),
        static_cast<unsigned long long>(size_error ? 0 : rom_size));

    constexpr uint64_t kMinRomBytes = 0x1000;
    constexpr uint64_t kMaxRomBytes = 64ULL * 1024ULL * 1024ULL;
    if (size_error || rom_size < kMinRomBytes || rom_size > kMaxRomBytes) {
        sssvnx_stage_failure("rom-size");
        sssvnx_log("[rom] rejected size (expected %llu..%llu bytes)",
            static_cast<unsigned long long>(kMinRomBytes),
            static_cast<unsigned long long>(kMaxRomBytes));
        FinalResult("rom-size", false);
        sssvnx::log_close();
        if (socket_ready) {
            socketExit();
        }
        appletSetAutoSleepDisabled(false);
        return EXIT_FAILURE;
    }

    const auto validation = recomp::select_rom(rom_path, game_id);
    if (validation != recomp::RomValidationError::Good) {
        sssvnx_stage_failure("rom-validation");
        sssvnx_log("[rom] validation result=%s expected_xxh3=912A068AADB0D0C5",
            ValidationName(validation));
        FinalResult("rom-invalid", false);
        sssvnx::log_close();
        if (socket_ready) {
            socketExit();
        }
        appletSetAutoSleepDisabled(false);
        return EXIT_FAILURE;
    }
    sssvnx_stage("rom-validated");
    sssvnx_log("[rom] validation result=good expected_xxh3=912A068AADB0D0C5");

    // select_rom writes the stored copy and ignores write_file's result. Verify
    // the stored image is actually present and hash-correct before starting the
    // Runtime, so a full/read-only SD card fails closed here instead of in the
    // boot DMA.
    recomp::check_all_stored_roms();
    if (!recomp::is_rom_valid(game_id)) {
        sssvnx_stage_failure("rom-stored-copy");
        sssvnx_log("[rom] stored copy is missing or hash-invalid");
        FinalResult("rom-stored-copy", false);
        sssvnx::log_close();
        if (socket_ready) {
            socketExit();
        }
        appletSetAutoSleepDisabled(false);
        return EXIT_FAILURE;
    }
    sssvnx_log("[rom] stored copy verified");

    // HID + PadState must be ready before the game thread reaches its single
    // osContInit. SSSV caches the controller bitmap there (thread6
    // init_controllers), so a controller present at this point is required for
    // any later osContStartReadData. libnx aborts on a HID configuration
    // failure, so there is no recoverable false path here.
    sssvnx::input::Initialize();

    recomp::rsp::callbacks_t rsp_callbacks{};
    rsp_callbacks.get_rsp_microcode = GetRspMicrocode;

    ultramodern::renderer::callbacks_t renderer_callbacks{};
    renderer_callbacks.create_render_context = CreateRendererContext;

    ultramodern::audio_callbacks_t audio_callbacks{};
    // No audio device in the startup scope: queue_samples stays null (discard),
    // get_frames_remaining stays null (Runtime default), set_frequency stays
    // null (the Runtime still records the rate). Nothing reports success.

    ultramodern::input::callbacks_t input_callbacks{};
    input_callbacks.poll_input = PollInput;
    input_callbacks.get_input = GetInput;
    input_callbacks.get_connected_device_info = GetConnectedDeviceInfo;

    ultramodern::gfx_callbacks_t gfx_callbacks{};
    gfx_callbacks.update_gfx = UpdateGfx;

    ultramodern::events::callbacks_t events_callbacks{};
    events_callbacks.vi_callback = OnVi;
    events_callbacks.gfx_init_callback = OnGfxInit;

    ultramodern::error_handling::callbacks_t error_callbacks{};
    error_callbacks.message_box = ShowError;

    ultramodern::threads::callbacks_t threads_callbacks{};

    const recomp::Version project_version{0, 1, 2};

    ultramodern::renderer::WindowHandle window_handle{};
    window_handle.window = nwindowGetDefault();

    std::thread lifecycle([&]() {
        // The pinned Runtime needs one VI before start_game: starting earlier
        // lets the VI thread consume null N64 message-queue pointers. This is
        // a readiness predicate, not a sleep.
        constexpr int kViPollMs = 100;
        constexpr int kViMaxPolls = 600; // 60 s
        bool got_vi = false;
        for (int i = 0; i < kViMaxPolls; i++) {
            if (g_first_vi.load(std::memory_order_acquire)) {
                got_vi = true;
                break;
            }
            if (exited.load(std::memory_order_acquire) ||
                g_runtime_returned.load(std::memory_order_acquire)) {
                break;
            }
            SleepMilliseconds(kViPollMs);
        }

        if (g_runtime_returned.load(std::memory_order_acquire)) {
            return;
        }

        if (!got_vi) {
            if (exited.load(std::memory_order_acquire)) {
                // A renderer failure already recorded its own stage failure.
                sssvnx_log("[runtime] first VI aborted because the Runtime exited");
                return;
            }
            sssvnx_stage_failure("first-vi-timeout");
            sssvnx_log("[runtime] no VI observed; requesting quit");
            ultramodern::quit();
            return;
        }

        sssvnx_log("[runtime] first VI ready; starting the game");
        sssvnx_stage("start-game");
        recomp::start_game(game_id, "");
        sssvnx_log("[runtime] start_game returned");
    });

    std::thread watchdog([&]() {
        if (run_seconds == 0) {
            sssvnx_log("[watchdog] disabled by --seconds=0 (owner-supervised run)");
            return;
        }
        const uint64_t first_task_grace_ns = task_grace_seconds * 1'000'000'000ULL;
        const uint64_t ticks = run_seconds * 10;
        bool grace_triggered = false;
        for (uint64_t i = 0; i < ticks; i++) {
            if (g_runtime_returned.load(std::memory_order_acquire)) {
                return;
            }
            const uint64_t task_ns = g_first_task_ns.load(std::memory_order_acquire);
            if ((first_task_grace_ns != 0) && (task_ns != 0)) {
                const uint64_t now_ns = armTicksToNs(armGetSystemTick());
                if (now_ns >= task_ns && (now_ns - task_ns) >= first_task_grace_ns) {
                    grace_triggered = true;
                    g_grace_triggered.store(true, std::memory_order_release);
                    sssvnx_log("[watchdog] first graphics task grace reached; requesting quit");
                    break;
                }
            }
            SleepMilliseconds(100);
        }
        if (g_runtime_returned.load(std::memory_order_acquire)) {
            return;
        }

        if (!grace_triggered) {
            sssvnx_log("[watchdog] run time reached (%llu s); requesting quit",
                static_cast<unsigned long long>(run_seconds));
        }
        ultramodern::quit();

        const uint64_t grace_ticks = kForcedShutdownGraceMs / 100;
        for (uint64_t i = 0; i < grace_ticks; i++) {
            if (g_runtime_returned.load(std::memory_order_acquire)) {
                return;
            }
            SleepMilliseconds(100);
        }

        sssvnx_log("[watchdog] game thread did not return; forcing process exit");
        if (!g_entrypoint_seen.load(std::memory_order_acquire)) {
            sssvnx_stage_failure("entrypoint-not-reached");
        }
        sssvnx_log("SHUTDOWN: forced");
        sssvnx_log("APP_EXIT=forced");
        FinalResult("watchdog-forced", true);
        sssvnx::log_close();
        std::_Exit(EXIT_FAILURE);
    });

    sssvnx_stage("recomp-start");
    sssvnx_log("[runtime] entering recomp::start");

    recomp::start(
        project_version,
        window_handle,
        rsp_callbacks,
        renderer_callbacks,
        audio_callbacks,
        input_callbacks,
        gfx_callbacks,
        events_callbacks,
        error_callbacks,
        threads_callbacks);

    g_runtime_returned.store(true, std::memory_order_release);
    sssvnx_log("[runtime] recomp::start returned");

    // Safety net: if the trace window never elapsed, dump what was recorded.
    // The network and guest threads are idle here, so this cannot perturb them.
    g_trace_active.store(false, std::memory_order_release);
    sssvnx_trace_dump("exit");

    lifecycle.join();
    watchdog.join();

    sssvnx::input::Shutdown();

    SaveDiagAfterRuntime();

    if (g_grace_triggered.load(std::memory_order_acquire)) {
        sssvnx_log("SHUTDOWN: grace");
        sssvnx_log("APP_EXIT=grace");
        FinalResult("grace", false);
    }
    else if (!g_entrypoint_seen.load(std::memory_order_acquire)) {
        sssvnx_stage_failure("entrypoint-not-reached");
        sssvnx_log("SHUTDOWN: start-failed");
        sssvnx_log("APP_EXIT=start-failed");
        FinalResult("start-failed", false);
    }
    else {
        sssvnx_log("SHUTDOWN: clean");
        sssvnx_log("APP_EXIT=clean");
        FinalResult("clean", false);
    }

    sssvnx::log_close();
    if (socket_ready) {
        socketExit();
    }
    appletSetAutoSleepDisabled(false);
    return (g_failures.load() == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
