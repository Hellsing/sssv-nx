// SSSVRecomp-NX native nxlink acceptance probe.
//
// Purpose: prove the owner-mandated deployment path end to end:
//   devkitPro nxlink -> Sphaira NXLink receiver -> on-card NRO -> launch ->
//   libnx nxlink live stdout -> unique RUN_ID marker -> clean app exit.
//
// This artifact is deliberately tiny, links no game code, and is a NEW identity
// separate from the frozen M01/memory/V01/V02/V03 probes.

#include <switch.h>
#include <switch/crypto/sha256.h>

#include <arpa/inet.h>
#include <unistd.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

std::FILE *g_log = nullptr;
int g_checks = 0;
int g_failures = 0;
int g_nxlink_socket = -1;

void emit(const char *fmt, ...) {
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

void check(bool ok, const char *name, const std::string &detail) {
    ++g_checks;
    if (!ok) ++g_failures;
    emit("[%s] %s %s", ok ? "PASS" : "FAIL", name, detail.c_str());
}

const char *applet_name(AppletType type) {
    switch (type) {
    case AppletType_Application: return "Application";
    case AppletType_SystemApplet: return "SystemApplet";
    case AppletType_LibraryApplet: return "LibraryApplet";
    case AppletType_OverlayApplet: return "OverlayApplet";
    case AppletType_SystemApplication: return "SystemApplication";
    case AppletType_Default: return "Default";
    case AppletType_None: return "None";
    default: return "Unknown";
    }
}

std::string arg_value(int argc, char **argv, const char *prefix) {
    const size_t n = std::strlen(prefix);
    for (int i = 1; i < argc; ++i) {
        if (std::strncmp(argv[i], prefix, n) == 0) return argv[i] + n;
    }
    return {};
}

bool valid_id(const std::string &s) {
    if (s.empty() || s.size() > 64) return false;
    for (char c : s) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}

bool hash_file(const char *path, char out[65]) {
    std::FILE *f = std::fopen(path, "rb");
    if (!f) return false;
    Sha256Context ctx;
    sha256ContextCreate(&ctx);
    unsigned char buf[65536];
    size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        sha256ContextUpdate(&ctx, buf, n);
    }
    const bool ok = std::ferror(f) == 0;
    std::fclose(f);
    if (!ok) return false;
    unsigned char digest[32];
    sha256ContextGetHash(&ctx, digest);
    for (int i = 0; i < 32; ++i) {
        std::snprintf(out + i * 2, 3, "%02x", digest[i]);
    }
    out[64] = '\0';
    return true;
}

bool iequals(const std::string &a, const std::string &b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = static_cast<char>(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = static_cast<char>(y - 'A' + 'a');
        if (x != y) return false;
    }
    return true;
}

int parse_int(const std::string &s, int fallback) {
    if (s.empty()) return fallback;
    char *end = nullptr;
    long v = std::strtol(s.c_str(), &end, 10);
    if (end == s.c_str() || v < 0 || v > 60000) return fallback;
    return static_cast<int>(v);
}

int connect_nxlink_with_retry() {
    // Sphaira writes the NRO and only then launches it; nxlink binds its log
    // server after the upload. Retry briefly so startup order is not a race.
    for (int i = 0; i < 24; ++i) {
        const int fd = nxlinkConnectToHost(true, true);
        if (fd >= 0) return fd;
        svcSleepThread(250'000'000ULL);
    }
    return -1;
}

} // namespace

int main(int argc, char **argv) {
    consoleInit(nullptr);
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    /* Keep the panel on for the duration of the run: the console sleeps at
     * HOME within ~1 minute, and a sleeping panel makes the required capture
     * fail. This is an app-scoped request, not a system sleep-setting change. */
    const Result auto_sleep_rc = appletSetAutoSleepDisabled(true);

    const int sock_rc = socketInitializeDefault();
    g_nxlink_socket = sock_rc == 0 ? connect_nxlink_with_retry() : -1;

    const std::string run_id = arg_value(argc, argv, "--run-id=");
    const std::string test_id = arg_value(argc, argv, "--test=");
    const std::string mode = arg_value(argc, argv, "--mode=");

    g_log = std::fopen("sdmc:/nxlink-accept.log", "w");
    if (g_log) {
        std::setvbuf(g_log, nullptr, _IONBF, 0);
    }

    emit("SSSVNX nxlink acceptance probe");
    emit("RUN_ID=%s", run_id.c_str());
    emit("TEST_ID=%s", test_id.c_str());
    emit("MODE=%s", mode.c_str());
    emit("AUTO_SLEEP_DISABLED=%d", R_SUCCEEDED(auto_sleep_rc) ? 1 : 0);
    emit("NXLINK_SOCKET=%d", g_nxlink_socket);
    emit("NXLINK_HOST_SET=%d", __nxlink_host.s_addr != 0 ? 1 : 0);
    emit("SD_LOG=%s", g_log ? "open" : "unavailable");
    for (int i = 0; i < argc; ++i) {
        emit("ARGV[%d]=%s", i, argv[i] ? argv[i] : "(null)");
    }

    const AppletType applet_type = appletGetAppletType();
    emit("APPLET_TYPE=%d", static_cast<int>(applet_type));
    emit("APPLET_NAME=%s", applet_name(applet_type));

    check(valid_id(run_id), "run_id_present", run_id);
    check(valid_id(test_id), "test_id_present", test_id);
    check(g_log != nullptr, "durable_sd_log", "sdmc:/nxlink-accept.log");
    check(g_nxlink_socket >= 0, "nxlink_connected", std::to_string(g_nxlink_socket));
    check(applet_type == AppletType_Application, "application_mode",
          std::string(applet_name(applet_type)) + " (" +
              std::to_string(static_cast<int>(applet_type)) + ")");

    const std::string expect_sha = arg_value(argc, argv, "--expect-sha256=");
    const int hold_ms = parse_int(arg_value(argc, argv, "--hold-ms="), 3000);
    char self_sha[65] = {};
    const bool self_ok = hash_file(argv[0], self_sha);
    check(self_ok, "self_hash_read", argv[0]);
    if (self_ok) {
        emit("SELF_SHA256=%s", self_sha);
        if (!expect_sha.empty()) {
            check(iequals(self_sha, expect_sha), "on_card_identity",
                  std::string(self_sha) + " vs " + expect_sha);
        }
    }

    // Prove the live channel delivers ordered markers after the unique id.
    emit("MARKER_AFTER_RUN_ID=%s", run_id.c_str());
    emit("RESULT: %s checks=%d failures=%d",
         g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    emit("HOLD_START=%d", hold_ms);
    if (hold_ms > 0) {
        svcSleepThread(static_cast<u64>(hold_ms) * 1000000ULL);
    }
    emit("HOLD_END");
    emit("APP_EXIT=clean");

    if (g_log) {
        std::fclose(g_log);
        g_log = nullptr;
    }
    if (g_nxlink_socket >= 0) {
        close(g_nxlink_socket);
        g_nxlink_socket = -1;
    }
    if (sock_rc == 0) socketExit();
    appletSetAutoSleepDisabled(false);
    consoleExit(nullptr);
    return g_failures == 0 ? 0 : 1;
}
