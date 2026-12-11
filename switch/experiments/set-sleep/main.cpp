// One-shot dev-console setup: set handheld and console sleep plans to Never.
//
// This is a normal user setting (System Settings -> Sleep Mode), applied through
// set:sys so autonomous HIL sessions do not lose the console to sleep before the
// network is usable. No boot files, Atmosphere config or clocks are touched.

#include <switch.h>

#include <cstdarg>
#include <cstdio>

namespace {
std::FILE *g_log = nullptr;

void logf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::vprintf(fmt, ap);
    va_end(ap);
    std::printf("\n");
    std::fflush(stdout);
    if (g_log) {
        va_start(ap, fmt);
        std::vfprintf(g_log, fmt, ap);
        va_end(ap);
        std::fputc('\n', g_log);
        std::fflush(g_log);
    }
}
} // namespace

int main(void) {
    g_log = std::fopen("sdmc:/set-sleep.log", "w");
    consoleInit(nullptr);
    logf("SSSVNX sleep-plan setter");

    Result rc = setsysInitialize();
    logf("setsysInitialize rc=0x%08X", rc);
    if (R_FAILED(rc)) {
        logf("RESULT: FAIL init");
        if (g_log) std::fclose(g_log);
        consoleExit(nullptr);
        return 1;
    }

    SetSysSleepSettings settings{};
    Result get_rc = setsysGetSleepSettings(&settings);
    logf("BEFORE get_rc=0x%08X handheld=%d console=%d flags=0x%X",
         get_rc, settings.handheld_sleep_plan, settings.console_sleep_plan, settings.flags);
    if (R_FAILED(get_rc)) {
        settings = {};
    }

    settings.handheld_sleep_plan = SetSysHandheldSleepPlan_Never;
    settings.console_sleep_plan = SetSysConsoleSleepPlan_Never;
    rc = setsysSetSleepSettings(&settings);
    logf("SET rc=0x%08X handheld=%d console=%d",
         rc, settings.handheld_sleep_plan, settings.console_sleep_plan);

    SetSysSleepSettings verify{};
    Result verify_rc = setsysGetSleepSettings(&verify);
    logf("AFTER get_rc=0x%08X handheld=%d console=%d",
         verify_rc, verify.handheld_sleep_plan, verify.console_sleep_plan);
    setsysExit();

    const bool ok = R_SUCCEEDED(rc) && R_SUCCEEDED(verify_rc) &&
                    verify.handheld_sleep_plan == SetSysHandheldSleepPlan_Never &&
                    verify.console_sleep_plan == SetSysConsoleSleepPlan_Never;
    logf("RESULT: %s", ok ? "PASS" : "FAIL");
    if (g_log) std::fclose(g_log);
    consoleExit(nullptr);
    return ok ? 0 : 1;
}
