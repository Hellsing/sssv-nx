#include "../../smoke/control/control_core.h"

#include <cstdio>
#include <cstring>

namespace {
int g_checks = 0;
int g_failures = 0;
void Check(bool condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}

int Parse(const char* run_id, char* out, size_t cap, unsigned* hold) {
    char arg0[] = "control.nro";
    char arg1[96];
    char arg2[64];
    std::snprintf(arg1, sizeof(arg1), "--run-id=%s", run_id);
    std::snprintf(arg2, sizeof(arg2), "--hold-ms=123");
    char* argv[] = {arg0, arg1, arg2};
    return sssv_control_parse_args(3, argv, out, cap, hold);
}
}  // namespace

int main() {
    char out[SSSV_CONTROL_RUN_ID_MAX + 1];
    unsigned hold = SSSV_CONTROL_HOLD_MS_DEFAULT;
    char arg0[] = "control.nro";
    char* no_args[] = {arg0};
    Check(sssv_control_parse_args(1, no_args, out, sizeof(out), &hold) ==
              SSSV_CONTROL_ARGS_MISSING_RUN_ID, "missing run id rejected");
    Check(std::strcmp(sssv_control_args_reason(SSSV_CONTROL_ARGS_MISSING_RUN_ID),
                      "missing_run_id") == 0, "missing reason stable");

    Check(Parse("m04a-control-c0-20261214-1", out, sizeof(out), &hold) ==
              SSSV_CONTROL_ARGS_OK, "valid run id accepted");
    Check(std::strcmp(out, "m04a-control-c0-20261214-1") == 0, "run id copied");
    Check(hold == 123u, "hold-ms recorded");
    Check(sssv_control_run_id_valid("a") == 1, "one char run id valid");
    Check(sssv_control_run_id_valid("A_b-9.z") == 1, "allowed chars valid");
    Check(sssv_control_run_id_valid("") == 0, "empty invalid");
    Check(sssv_control_run_id_valid("-bad") == 1, "leading dash allowed by regex");
    Check(sssv_control_run_id_valid(".bad") == 0, "leading dot invalid");
    Check(sssv_control_run_id_valid("bad space") == 0, "space invalid");
    Check(sssv_control_run_id_valid("bad/name") == 0, "slash invalid");

    Check(Parse("bad space", out, sizeof(out), &hold) ==
              SSSV_CONTROL_ARGS_INVALID_RUN_ID, "invalid run id rejected");
    Check(std::strcmp(sssv_control_args_reason(SSSV_CONTROL_ARGS_INVALID_RUN_ID),
                      "invalid_run_id") == 0, "invalid reason stable");

    char long_id[80];
    std::memset(long_id, 'a', sizeof(long_id) - 1);
    long_id[sizeof(long_id) - 1] = '\0';
    Check(Parse(long_id, out, sizeof(out), &hold) ==
              SSSV_CONTROL_ARGS_INVALID_RUN_ID, "65-char run id rejected");

    char too_small[4];
    Check(Parse("abcd", too_small, sizeof(too_small), &hold) ==
              SSSV_CONTROL_ARGS_INVALID_RUN_ID, "undersized output rejected");

    char dup1[] = "--run-id=one";
    char dup2[] = "--run-id=two";
    char* dup_args[] = {arg0, dup1, dup2};
    Check(sssv_control_parse_args(3, dup_args, out, sizeof(out), &hold) ==
              SSSV_CONTROL_ARGS_DUPLICATE_RUN_ID, "duplicate run id rejected");

    char bad_hold1[] = "--run-id=ok";
    char bad_hold2[] = "--hold-ms=2001";
    char* bad_hold_args[] = {arg0, bad_hold1, bad_hold2};
    Check(sssv_control_parse_args(3, bad_hold_args, out, sizeof(out), &hold) ==
              SSSV_CONTROL_ARGS_INVALID_HOLD, "out-of-range hold rejected");

    char bad_hold3[] = "--hold-ms=+5";
    char* bad_hold_args2[] = {arg0, bad_hold1, bad_hold3};
    Check(sssv_control_parse_args(3, bad_hold_args2, out, sizeof(out), &hold) ==
              SSSV_CONTROL_ARGS_INVALID_HOLD, "signed hold rejected");

    char bad_hold4[] = "--hold-ms=2000";
    char* bad_hold_args3[] = {arg0, bad_hold1, bad_hold4};
    Check(sssv_control_parse_args(3, bad_hold_args3, out, sizeof(out), &hold) ==
              SSSV_CONTROL_ARGS_OK && hold == 2000u, "upper hold accepted");

    Check(sssv_control_selftest_ok(SSSV_CONTROL_ARGS_OK, 0) == 1,
          "selftest passes for valid args/application");
    Check(sssv_control_selftest_ok(SSSV_CONTROL_ARGS_OK, -1) == 0,
          "selftest rejects unknown applet type");
    Check(sssv_control_selftest_ok(SSSV_CONTROL_ARGS_INVALID_RUN_ID, 0) == 0,
          "selftest fails for invalid run id");

    SssvControlResources res;
    sssv_control_resources_init(&res);
    Check(res.nxlink_fd == -1 && !res.socket_owned && !res.nxlink_owned, "resources start empty");
    Check(sssv_control_resource_note_socket(&res, 1) == 0, "socket failure not owned");
    Check(sssv_control_resource_take_socket_exit(&res) == 0, "failed socket not exited");
    Check(sssv_control_resource_note_socket(&res, 0) == 1, "socket success owned");
    Check(sssv_control_resource_note_socket(&res, 0) == 1, "repeat socket note idempotent");
    Check(sssv_control_resource_note_nxlink(&res, -1, 111) == 0, "failed nxlink not owned");
    Check(res.nxlink_attempts == 1 && res.nxlink_errno == 111, "nxlink failure recorded");
    Check(sssv_control_resource_note_nxlink(&res, 7, 0) == 1, "successful nxlink owned");
    Check(res.nxlink_attempts == 2 && res.nxlink_fd == 7 && res.nxlink_errno == 0,
          "nxlink success recorded");
    Check(sssv_control_resource_note_nxlink(&res, 8, 0) == 1 &&
              res.nxlink_fd == 7, "owning fd is not replaced");
    Check(sssv_control_resource_take_close_fd(&res) == 7, "owned fd closed first");
    Check(sssv_control_resource_take_close_fd(&res) == -1, "fd close idempotent");
    Check(sssv_control_resource_take_socket_exit(&res) == 1, "socket exit once");
    Check(sssv_control_resource_take_socket_exit(&res) == 0, "socket exit idempotent");

    SssvControlResources res2;
    sssv_control_resources_init(&res2);
    Check(sssv_control_resource_note_auto_sleep(&res2, 1) == 0, "auto-sleep failure not owned");
    Check(sssv_control_resource_take_auto_sleep_restore(&res2) == 0, "failed auto-sleep not restored");
    Check(sssv_control_resource_note_auto_sleep(&res2, 0) == 1, "auto-sleep owned");
    Check(sssv_control_resource_take_auto_sleep_restore(&res2) == 1, "auto-sleep restored once");
    Check(sssv_control_resource_take_auto_sleep_restore(&res2) == 0, "auto-sleep restore idempotent");

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
