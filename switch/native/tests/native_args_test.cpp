#include "../src/native_args.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>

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

int Parse(std::initializer_list<const char*> args, SssvLaunchConfig* config) {
    const char* argv[16] = { "sdmc:/switch/sssv-game/sssv-nx.nro" };
    int argc = 1;
    for (const char* arg : args) {
        if (argc >= 16) {
            break;
        }
        argv[argc++] = arg;
    }
    return sssv_parse_launch_config(argc, const_cast<char**>(argv), config);
}
}  // namespace

int main() {
    SssvLaunchConfig config;
    std::memset(&config, 0xA5, sizeof(config));

    // No arguments is the normal interactive game: no deadline, no stall window.
    sssv_launch_config_defaults(&config);
    Check(config.mode == SSSV_LAUNCH_NORMAL, "defaults are normal mode");
    Check(config.seconds == 0, "normal mode has no deadline seconds");
    Check(config.stall_seconds == 0, "normal mode has no bounded stall window");
    Check(config.platform_checkpoint == 0, "platform checkpoint defaults off");
    Check(config.run_id[0] == '\0', "run id defaults empty");
    Check(config.rom_path == nullptr && config.asset_dir == nullptr,
          "paths default to build constants");
    Check(config.error[0] == '\0', "defaults have no error");

    Check(sssv_parse_launch_config(1, nullptr, &config) == 0,
          "argc=1 null argv is normal mode");
    Check(config.mode == SSSV_LAUNCH_NORMAL && config.seconds == 0,
          "no argument parse stays normal");

    Check(Parse({}, &config) == 0, "argc=1 parse succeeds");
    Check(config.mode == SSSV_LAUNCH_NORMAL, "argc=1 is normal mode");
    Check(config.seconds == 0 && config.stall_seconds == 0,
          "argc=1 has no bounded test controls");

    // NXLink identity tag alone does not turn the interactive game into a test.
    Check(Parse({ "--run-id=nxlink-normal-1" }, &config) == 0,
          "run-id alone parses");
    Check(config.mode == SSSV_LAUNCH_NORMAL, "run-id alone remains normal mode");
    Check(config.has_run_id == 1 && std::strcmp(config.run_id, "nxlink-normal-1") == 0,
          "run-id alone is preserved");
    Check(config.seconds == 0 && config.stall_seconds == 0,
          "run-id alone does not create a deadline or stall");

    // Explicit HIL shape.
    Check(Parse({ "--seconds=120", "--stall-seconds=30", "--run-id=run_42" }, &config) == 0,
          "standard bounded invocation parses");
    Check(config.mode == SSSV_LAUNCH_BOUNDED, "explicit seconds selects bounded mode");
    Check(config.seconds == 120, "bounded seconds exact");
    Check(config.stall_seconds == 30, "bounded stall exact");
    Check(config.has_run_id == 1 && std::strcmp(config.run_id, "run_42") == 0,
          "bounded run id exact");

    Check(Parse({ "--seconds=60" }, &config) == 0, "seconds without stall parses");
    Check(config.mode == SSSV_LAUNCH_BOUNDED && config.seconds == 60,
          "seconds selects bounded mode");
    Check(config.stall_seconds == 20, "bounded default stall remains 20 seconds");

    Check(Parse({ "--seconds=1" }, &config) == 0, "lower positive bound 1 accepted");
    Check(Parse({ "--seconds=3600" }, &config) == 0, "upper bound 3600 accepted");
    Check(Parse({ "--seconds=0120" }, &config) == 0, "leading zeros parse to positive value");
    Check(config.seconds == 120, "leading-zero positive value is exact");

    const char* bad_seconds[] = {
        "--seconds=", "--seconds", "--seconds=0", "--seconds=00", "--seconds=000",
        "--seconds=+0", "--seconds=-0", "--seconds=+60", "--seconds=-60",
        "--seconds=60x", "--seconds= 60", "--seconds=60 ", "--seconds=0x10",
        "--seconds=1e2", "--seconds=3601", "--seconds=999999999999999999999",
    };
    for (const char* arg : bad_seconds) {
        SssvLaunchConfig c;
        Check(Parse({ arg }, &c) != 0, (std::string("malformed seconds rejected: ") + arg).c_str());
        Check(c.error[0] != '\0', "malformed seconds exposes an error token");
        Check(c.mode != SSSV_LAUNCH_BOUNDED, "malformed seconds is never a bounded run");
        Check(c.seconds == 0, "malformed seconds never gets a deadline value");
    }

    Check(Parse({ "--seconds=60", "--seconds=120" }, &config) != 0,
          "duplicate seconds rejected even with different values");
    Check(Parse({ "--seconds=60", "--seconds=60" }, &config) != 0,
          "duplicate seconds rejected even with equal values");
    Check(std::strcmp(config.error, "duplicate-seconds") == 0,
          "duplicate seconds error token");
    Check(Parse({ "--seconds=60", "--stall-seconds=30", "--stall-seconds=30" }, &config) != 0,
          "duplicate stall rejected");
    Check(std::strcmp(config.error, "duplicate-stall-seconds") == 0,
          "duplicate stall error token");

    const char* bad_stalls[] = {
        "--stall-seconds=", "--stall-seconds", "--stall-seconds=0",
        "--stall-seconds=1", "--stall-seconds=3601", "--stall-seconds=-1",
        "--stall-seconds=+30", "--stall-seconds=30x", "--stall-seconds= 30",
    };
    for (const char* arg : bad_stalls) {
        Check(Parse({ "--seconds=60", arg }, &config) != 0,
              (std::string("malformed stall rejected: ") + arg).c_str());
    }
    Check(Parse({ "--seconds=60", "--stall-seconds=2" }, &config) == 0,
          "minimum stall 2 accepted");
    Check(Parse({ "--seconds=60", "--stall-seconds=3600" }, &config) == 0,
          "maximum stall 3600 accepted");
    Check(Parse({ "--stall-seconds=30" }, &config) != 0,
          "stall without seconds rejected instead of becoming normal mode");
    Check(std::strcmp(config.error, "stall-without-seconds") == 0,
          "stall without seconds error token");

    // Run ID strictness.
    Check(Parse({ "--run-id=" }, &config) != 0, "empty run id rejected");
    Check(Parse({ "--run-id" }, &config) != 0, "bare run-id rejected");
    Check(Parse({ "--run-id=bad id" }, &config) != 0, "space in run id rejected");
    Check(Parse({ "--run-id=.." }, &config) != 0, "dot-leading run id rejected");
    Check(Parse({ "--run-id=a=b" }, &config) != 0, "equals in run id rejected");
    Check(Parse({ "--run-id=a/b" }, &config) != 0, "slash in run id rejected");
    Check(Parse({ "--run-id=run.1_x-2" }, &config) == 0, "valid run id accepted");
    Check(Parse({ "--seconds=60", "--run-id=one", "--run-id=two" }, &config) != 0,
          "duplicate run id rejected");
    Check(std::strcmp(config.error, "duplicate-run-id") == 0,
          "duplicate run id error token");
    std::string too_long = "--run-id=" + std::string(65, 'a');
    Check(Parse({ too_long.c_str() }, &config) != 0, "overlong run id rejected");
    std::string max_run_id = "--run-id=" + std::string(64, 'a');
    Check(Parse({ max_run_id.c_str() }, &config) == 0, "64-char run id accepted");

    // Path overrides and platform checkpoint.
    Check(Parse({ "--rom=sdmc:/switch/sssv-game/rom.z64", "--assets=sdmc:/switch/sssv-game/data" }, &config) == 0,
          "path overrides parse");
    Check(config.mode == SSSV_LAUNCH_NORMAL, "path overrides alone stay normal");
    Check(std::strcmp(config.rom_path, "sdmc:/switch/sssv-game/rom.z64") == 0,
          "rom override stored");
    Check(std::strcmp(config.asset_dir, "sdmc:/switch/sssv-game/data") == 0,
          "asset override stored");
    Check(Parse({ "--rom=" }, &config) != 0, "empty rom override rejected");
    Check(Parse({ "--assets=" }, &config) != 0, "empty asset override rejected");
    Check(Parse({ "--rom=a", "--rom=b" }, &config) != 0, "duplicate rom override rejected");
    Check(Parse({ "--assets=a", "--assets=b" }, &config) != 0, "duplicate asset override rejected");
    std::string long_rom = "--rom=" + std::string(256, 'r');
    std::string long_assets = "--assets=" + std::string(256, 'a');
    Check(Parse({ long_rom.c_str() }, &config) != 0, "overlong rom override rejected");
    Check(Parse({ long_assets.c_str() }, &config) != 0, "overlong asset override rejected");
    Check(Parse({ "--platform-checkpoint" }, &config) == 0, "platform checkpoint accepted");
    Check(config.platform_checkpoint == 1, "platform checkpoint recorded");
    Check(Parse({ "--platform-checkpoint", "--platform-checkpoint" }, &config) != 0,
          "duplicate platform checkpoint rejected");

    // Unknown/typo arguments fail closed instead of silently becoming an
    // unlimited hardware run or a default 5-second manual run.
    const char* unknown_args[] = {
        "--second=120", "--stall=30", "--runid=x", "--unknown", "--", "-s",
        "positional", "",
    };
    for (const char* arg : unknown_args) {
        Check(Parse({ arg }, &config) != 0,
              (std::string("unknown/empty argument rejected: '") + arg + "'").c_str());
    }
    Check(Parse({ "--seconds=60", "--unknown" }, &config) != 0,
          "unknown argument alongside bounded args rejected");

    // Explicit zero/invalid seconds fail closed and never turn into normal mode.
    {
        SssvLaunchConfig bad;
        Check(Parse({ "--seconds=0" }, &bad) != 0, "explicit zero seconds rejected");
        Check(bad.mode != SSSV_LAUNCH_NORMAL, "rejected zero seconds is not normal mode");
    }

    sssv_launch_config_defaults(&config);
    Check(sssv_parse_launch_config(1, nullptr, nullptr) == -1,
          "null output rejected");
    Check(sssv_launch_run_id_valid("abc") == 1, "validator accepts abc");
    Check(sssv_launch_run_id_valid("") == 0, "validator rejects empty");
    Check(sssv_launch_run_id_valid(".abc") == 0, "validator rejects leading dot");
    Check(sssv_launch_run_id_valid("a b") == 0, "validator rejects space");

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
