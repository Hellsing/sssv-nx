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
#include <memory>
#include <string>
#include <thread>

#include <sys/stat.h>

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
#include "nx_log.h"
#include "nx_stage.h"
#include "runtime_adapter.h"

extern "C" {
    u32 __nx_applet_type = AppletType_Application;
    size_t __nx_heap_size = 0;
}

extern "C" void recomp_entrypoint(uint8_t *rdram, recomp_context *ctx);
extern "C" uint8_t *sssvnx_rdram_allocate(size_t size);
extern "C" int sssvnx_rdram_release(uint8_t *ptr);
extern RspUcodeFunc aspMain;
extern std::atomic_bool exited;
gpr get_entrypoint_address();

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
    std::atomic<bool> g_entrypoint_seen{false};
    std::atomic<bool> g_runtime_returned{false};
    std::atomic<bool> g_first_vi{false};
    std::atomic<uint64_t> g_first_task_ns{0};
    std::atomic<bool> g_grace_triggered{false};

    std::string ArgValue(int argc, char **argv, const char *prefix) {
        const size_t length = std::strlen(prefix);
        for (int i = 1; i < argc; i++) {
            if (std::strncmp(argv[i], prefix, length) == 0) {
                return argv[i] + length;
            }
        }
        return {};
    }

    uint64_t ParseSeconds(const std::string &text) {
        if (text.empty()) {
            return kDefaultRunSeconds;
        }
        char *end = nullptr;
        const long requested = std::strtol(text.c_str(), &end, 10);
        if ((end == text.c_str()) || (*end != '\0') || (requested < 10)) {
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
        (void)controller_num;
        // Input is not part of the startup scope. Report no controller rather
        // than fabricating button data.
        return ultramodern::input::connected_device_info_t{
            .connected_device = ultramodern::input::Device::None,
            .connected_pak = ultramodern::input::Pak::None,
        };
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
        static PadState pad{};
        static bool pad_ready = false;
        static uint32_t tick = 0;

        if (!pad_ready) {
            padConfigureInput(1, HidNpadStyleSet_NpadStandard);
            padInitializeDefault(&pad);
            pad_ready = true;
        }

        // Poll at roughly 16 ms instead of on every 1 ms Runtime tick.
        if ((++tick % 16U) != 0U) {
            return;
        }

        padUpdate(&pad);
        if ((padGetButtonsDown(&pad) & HidNpadButton_Plus) != 0) {
            sssvnx_log("[input] plus pressed; requesting quit");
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
        g_entrypoint_seen.store(true, std::memory_order_release);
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
    std::u8string game_id = u8"sssv.n64.us.1.0";

    recomp::GameEntry game{};
    game.rom_hash = 0x912A068AADB0D0C5ULL;
    game.internal_name = "SILICON VALLEY";
    game.display_name = "Space Station Silicon Valley";
    game.game_id = game_id;
    game.mod_game_id = "sssv";
    game.save_type = recomp::SaveType::Eep4k;
    game.is_enabled = true;
    game.entrypoint_address = get_entrypoint_address();
    game.entrypoint = EntrypointWithStage;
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

    recomp::rsp::callbacks_t rsp_callbacks{};
    rsp_callbacks.get_rsp_microcode = GetRspMicrocode;

    ultramodern::renderer::callbacks_t renderer_callbacks{};
    renderer_callbacks.create_render_context = CreateRendererContext;

    ultramodern::audio_callbacks_t audio_callbacks{};
    // No audio device in the startup scope: queue_samples stays null (discard),
    // get_frames_remaining stays null (Runtime default), set_frequency stays
    // null (the Runtime still records the rate). Nothing reports success.

    ultramodern::input::callbacks_t input_callbacks{};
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

    lifecycle.join();
    watchdog.join();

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
