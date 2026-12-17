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
    Check(config.has_run_id == 0, "defaults have no parsed run id");
    Check(config.run_id[0] == '\0', "run id defaults empty");
    Check(config.has_save_id == 0, "defaults have no isolated save id");
    Check(config.save_id[0] == '\0', "save id defaults empty");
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
        std::memset(&c, 0xA5, sizeof(c));
        Check(Parse({ arg }, &c) != 0, (std::string("malformed seconds rejected: ") + arg).c_str());
        Check(c.mode == SSSV_LAUNCH_INVALID, "malformed seconds sets INVALID mode");
        Check(std::strcmp(c.error, "invalid-seconds") == 0,
              "malformed seconds exposes invalid-seconds token");
        Check(c.seconds == 0, "malformed seconds never gets a deadline value");
        Check(c.stall_seconds == 0, "malformed seconds never gets a stall window");
        Check(c.has_run_id == 0 && c.run_id[0] == '\0',
              "malformed seconds carries no run id");
        Check(c.rom_path == nullptr && c.asset_dir == nullptr,
              "malformed seconds carries no path override");
        Check(c.platform_checkpoint == 0, "malformed seconds clears checkpoint flag");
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
        std::memset(&config, 0xA5, sizeof(config));
        Check(Parse({ "--seconds=60", arg }, &config) != 0,
              (std::string("malformed stall rejected: ") + arg).c_str());
        Check(config.mode == SSSV_LAUNCH_INVALID,
              "malformed stall sets INVALID mode");
        Check(std::strcmp(config.error, "invalid-stall-seconds") == 0,
              "malformed stall exposes invalid-stall-seconds token");
        Check(config.seconds == 0 && config.stall_seconds == 0,
              "malformed stall clears timing values");
        Check(config.has_run_id == 0 && config.rom_path == nullptr &&
                  config.asset_dir == nullptr && config.platform_checkpoint == 0,
              "malformed stall clears parsed fields");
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
    for (const char* bad_id : {"--run-id=", "--run-id", "--run-id=bad id",
                               "--run-id=..", "--run-id=.", "--run-id=a=b",
                               "--run-id=a/b", "--run-id=a\nb"}) {
        Check(Parse({ bad_id }, &config) != 0,
              (std::string("bad run id rejected: ") + bad_id).c_str());
        Check(config.mode == SSSV_LAUNCH_INVALID,
              "bad run id sets INVALID mode");
        Check(std::strcmp(config.error, "invalid-run-id") == 0,
              "bad run id exposes invalid-run-id token");
        Check(config.has_run_id == 0 && config.run_id[0] == '\0',
              "bad run id clears stored id");
    }
    Check(Parse({ "--run-id=-leading-dash" }, &config) == 0,
          "leading dash run id accepted");
    Check(Parse({ "--run-id=_leading_under" }, &config) == 0,
          "leading underscore run id accepted");
    Check(Parse({ "--run-id=run.1_x-2" }, &config) == 0, "valid run id accepted");
    Check(Parse({ "--run-id=trailing." }, &config) == 0,
          "trailing dot run id accepted");
    Check(Parse({ "--seconds=60", "--run-id=one", "--run-id=two" }, &config) != 0,
          "duplicate run id rejected");
    Check(std::strcmp(config.error, "duplicate-run-id") == 0,
          "duplicate run id error token");
    Check(config.mode == SSSV_LAUNCH_INVALID && config.has_run_id == 0 &&
              config.run_id[0] == '\0' && config.seconds == 0,
          "duplicate run id clears all parsed fields");
    std::string too_long = "--run-id=" + std::string(65, 'a');
    Check(Parse({ too_long.c_str() }, &config) != 0, "overlong run id rejected");
    Check(std::strcmp(config.error, "invalid-run-id") == 0,
          "overlong run id error token");
    std::string max_run_id = "--run-id=" + std::string(64, 'a');
    Check(Parse({ max_run_id.c_str() }, &config) == 0, "64-char run id accepted");
    Check(sssv_launch_run_id_valid("a") == 1, "direct validator accepts one char");
    Check(sssv_launch_run_id_valid("-a") == 1, "direct validator accepts leading dash");
    Check(sssv_launch_run_id_valid("_a") == 1,
          "direct validator accepts leading underscore");
    Check(sssv_launch_run_id_valid(std::string(64, 'a').c_str()) == 1,
          "direct validator accepts 64 chars");
    Check(sssv_launch_run_id_valid(std::string(65, 'a').c_str()) == 0,
          "direct validator rejects 65 chars");
    Check(sssv_launch_run_id_valid("a.b_c-D9") == 1,
          "direct validator accepts full alphabet");

    // Path overrides and platform checkpoint.
    Check(Parse({ "--rom=sdmc:/switch/sssv-game/rom.z64", "--assets=sdmc:/switch/sssv-game/data" }, &config) == 0,
          "path overrides parse");
    Check(config.mode == SSSV_LAUNCH_NORMAL, "path overrides alone stay normal");
    Check(std::strcmp(config.rom_path, "sdmc:/switch/sssv-game/rom.z64") == 0,
          "rom override stored");
    Check(std::strcmp(config.asset_dir, "sdmc:/switch/sssv-game/data") == 0,
          "asset override stored");
    for (const char* bad_path :
         {"--rom=", "--rom", "--assets=", "--assets"}) {
        Check(Parse({ bad_path }, &config) != 0,
              (std::string("malformed path override rejected: ") + bad_path).c_str());
        Check(config.mode == SSSV_LAUNCH_INVALID,
              "malformed path override sets INVALID mode");
        Check(std::strcmp(config.error,
                          std::string(bad_path).rfind("--rom", 0) == 0
                              ? "invalid-rom"
                              : "invalid-assets") == 0,
              "malformed path override exposes stable token");
        Check(config.rom_path == nullptr && config.asset_dir == nullptr,
              "malformed path override clears paths");
    }
    const char* bad_paths[] = {
        "--rom=relative.z64",
        "--rom=/switch/sssv-game/rom.z64",
        "--rom=sdmc:rom.z64",
        "--rom=sdmc:/switch/../rom.z64",
        "--rom=sdmc:/switch/sssv-game/../rom.z64",
        "--rom=sdmc:/switch\\sssv-game\\rom.z64",
        "--rom=sdmc:/switch/sssv-game/rom\n.z64",
        "--rom=sdmc:/switch/sssv-game/rom\x7f.z64",
        "--assets=relative",
        "--assets=/switch/sssv-game/data",
        "--assets=sdmc:data",
        "--assets=sdmc:/switch/../data",
        "--assets=sdmc:/switch\\data",
        "--assets=sdmc:/switch/data\n",
    };
    for (const char* bad_path : bad_paths) {
        const bool is_rom = std::string(bad_path).rfind("--rom=", 0) == 0;
        std::memset(&config, 0xA5, sizeof(config));
        Check(Parse({ bad_path }, &config) != 0,
              (std::string("unsafe path override rejected: ") + bad_path).c_str());
        Check(config.mode == SSSV_LAUNCH_INVALID &&
                  std::strcmp(config.error,
                              is_rom ? "invalid-rom" : "invalid-assets") == 0,
              "unsafe path override reports stable token");
        Check(config.rom_path == nullptr && config.asset_dir == nullptr,
              "unsafe path override clears both paths");
    }
    Check(Parse({ "--rom=sdmc:/switch/sssv-game/rom.z64",
                  "--rom=sdmc:/switch/sssv-game/rom-alt.z64" },
                &config) != 0,
          "duplicate rom override rejected");
    Check(config.mode == SSSV_LAUNCH_INVALID && config.rom_path == nullptr &&
              std::strcmp(config.error, "duplicate-rom") == 0,
          "duplicate rom clears override and reports token");
    Check(Parse({ "--assets=sdmc:/switch/sssv-game/data",
                  "--assets=sdmc:/switch/sssv-game/data-alt" },
                &config) != 0,
          "duplicate asset override rejected");
    Check(config.mode == SSSV_LAUNCH_INVALID && config.asset_dir == nullptr &&
              std::strcmp(config.error, "duplicate-assets") == 0,
          "duplicate assets clears override and reports token");
    const std::string rom_prefix = "--rom=sdmc:/";
    const std::string assets_prefix = "--assets=sdmc:/";
    const std::string max_rom_value =
        "sdmc:/" + std::string(255 - 6, 'r');
    const std::string long_rom_value =
        "sdmc:/" + std::string(256 - 6, 'r');
    const std::string max_assets_value =
        "sdmc:/" + std::string(255 - 6, 'a');
    const std::string long_assets_value =
        "sdmc:/" + std::string(256 - 6, 'a');
    std::string max_rom = "--rom=" + max_rom_value;
    std::string long_rom = "--rom=" + long_rom_value;
    std::string max_assets = "--assets=" + max_assets_value;
    std::string long_assets = "--assets=" + long_assets_value;
    Check(max_rom_value.size() == 255 && long_rom_value.size() == 256 &&
              max_assets_value.size() == 255 && long_assets_value.size() == 256,
          "path boundary fixtures are exact value lengths");
    Check(Parse({ max_rom.c_str() }, &config) == 0,
          "255-char rom override accepted");
    Check(Parse({ long_rom.c_str() }, &config) != 0, "overlong rom override rejected");
    Check(Parse({ max_assets.c_str() }, &config) == 0,
          "255-char asset override accepted");
    Check(Parse({ long_assets.c_str() }, &config) != 0, "overlong asset override rejected");
    // Isolated-save selector (--save-id): strict m04-* identifier only.
    Check(Parse({ "--save-id=m04-s43-gameplay" }, &config) == 0,
          "valid save id parses");
    Check(config.mode == SSSV_LAUNCH_NORMAL && config.has_save_id == 1 &&
              std::strcmp(config.save_id, "m04-s43-gameplay") == 0,
          "valid save id stored in normal mode");
    Check(Parse({ "--seconds=120", "--stall-seconds=30",
                  "--save-id=m04-s43-gameplay" }, &config) == 0,
          "save id parses with bounded mode");
    Check(config.mode == SSSV_LAUNCH_BOUNDED && config.has_save_id == 1 &&
              std::strcmp(config.save_id, "m04-s43-gameplay") == 0,
          "save id stored in bounded mode");
    const std::string max_save_id = "m04-" + std::string(32, 'a');
    Check(Parse({ ("--save-id=" + max_save_id).c_str() }, &config) == 0,
          "36-char save id accepted");
    Check(config.has_save_id == 1 &&
              std::strcmp(config.save_id, max_save_id.c_str()) == 0,
          "36-char save id stored");
    const char* bad_save_ids[] = {
        "--save-id=", "--save-id", "--save-id=m04-", "--save-id=m04-.x",
        "--save-id=m04-..", "--save-id=m04-a..b", "--save-id=m04-a/b",
        "--save-id=m04-a\\b", "--save-id=m04-a b", "--save-id=m04-trail.",
        "--save-id=s43-gameplay", "--save-id=M04-upper", "--save-id=../m04-x",
        "--save-idm04-x",
    };
    for (const char* arg : bad_save_ids) {
        std::memset(&config, 0xA5, sizeof(config));
        Check(Parse({ arg }, &config) != 0,
              (std::string("bad save id rejected: ") + arg).c_str());
        Check(config.mode == SSSV_LAUNCH_INVALID,
              "bad save id sets INVALID mode");
        Check(std::strcmp(config.error, "invalid-save-id") == 0,
              "bad save id exposes invalid-save-id token");
        Check(config.has_save_id == 0 && config.save_id[0] == '\0',
              "bad save id clears stored id");
    }
    std::string long_save_id = "--save-id=m04-" + std::string(33, 'a');
    Check(Parse({ long_save_id.c_str() }, &config) != 0,
          "overlong save id rejected");
    Check(std::strcmp(config.error, "invalid-save-id") == 0,
          "overlong save id error token");
    Check(Parse({ "--save-id=m04-one", "--save-id=m04-one" }, &config) != 0,
          "duplicate save id rejected");
    Check(config.mode == SSSV_LAUNCH_INVALID && config.has_save_id == 0 &&
              config.save_id[0] == '\0' &&
              std::strcmp(config.error, "duplicate-save-id") == 0,
          "duplicate save id clears stored id and reports token");
    Check(Parse({ "--save-id=m04-one", "--save-id=m04-two" }, &config) != 0,
          "duplicate save id with different value rejected");
    Check(sssv_launch_save_id_valid("m04-a") == 1,
          "direct save-id validator accepts minimal id");
    Check(sssv_launch_save_id_valid("m04-") == 0,
          "direct save-id validator rejects empty suffix");
    Check(sssv_launch_save_id_valid("m04-a.") == 0,
          "direct save-id validator rejects trailing dot");

    Check(Parse({ "--platform-checkpoint" }, &config) == 0, "platform checkpoint accepted");
    Check(config.platform_checkpoint == 1, "platform checkpoint recorded");
    Check(Parse({ "--platform-checkpoint", "--platform-checkpoint" }, &config) != 0,
          "duplicate platform checkpoint rejected");
    Check(config.mode == SSSV_LAUNCH_INVALID && config.platform_checkpoint == 0 &&
              std::strcmp(config.error, "duplicate-platform-checkpoint") == 0,
          "duplicate platform checkpoint clears flag and reports token");

    // Order independence and combined arguments.
    Check(Parse({ "--stall-seconds=30", "--seconds=60" }, &config) == 0,
          "stall before seconds accepted");
    Check(config.mode == SSSV_LAUNCH_BOUNDED && config.seconds == 60 &&
              config.stall_seconds == 30,
          "stall-before-seconds values exact");
    Check(Parse({ "--run-id=ordered", "--seconds=60", "--stall-seconds=30",
                  "--platform-checkpoint" },
                &config) == 0,
          "combined argument order accepted");
    Check(config.has_run_id == 1 && config.platform_checkpoint == 1 &&
              config.seconds == 60 && config.stall_seconds == 30,
          "combined argument fields exact");

    // Unknown/typo arguments fail closed instead of silently becoming an
    // unlimited hardware run or a default 5-second manual run.
    const char* unknown_args[] = {
        "--second=120", "--stall=30", "--runid=x", "--unknown", "--", "-s",
        "positional", "",
    };
    for (const char* arg : unknown_args) {
        std::memset(&config, 0xA5, sizeof(config));
        Check(Parse({ arg }, &config) != 0,
              (std::string("unknown/empty argument rejected: '") + arg + "'").c_str());
        Check(config.mode == SSSV_LAUNCH_INVALID,
              "unknown/empty argument sets INVALID mode");
        Check(std::strcmp(config.error,
                          *arg == '\0' ? "empty-argument" : "unknown-argument") == 0,
              "unknown/empty argument exposes stable token");
        Check(config.seconds == 0 && config.stall_seconds == 0 &&
                  config.has_run_id == 0 && config.run_id[0] == '\0' &&
                  config.rom_path == nullptr && config.asset_dir == nullptr &&
                  config.platform_checkpoint == 0,
              "unknown/empty argument clears parsed fields");
    }
    Check(Parse({ "--seconds=60", "--run-id=stale", "--rom=sdmc:/x",
                  "--assets=sdmc:/y", "--save-id=m04-stale",
                  "--platform-checkpoint", "--unknown" },
                &config) != 0,
          "unknown argument after valid fields rejected");
    Check(config.mode == SSSV_LAUNCH_INVALID &&
              std::strcmp(config.error, "unknown-argument") == 0 &&
              config.seconds == 0 && config.stall_seconds == 0 &&
              config.has_run_id == 0 && config.run_id[0] == '\0' &&
              config.rom_path == nullptr && config.asset_dir == nullptr &&
              config.has_save_id == 0 && config.save_id[0] == '\0' &&
              config.platform_checkpoint == 0,
          "unknown argument clears all previously parsed fields");

    // Explicit zero/invalid seconds fail closed and never turn into normal mode.
    {
        SssvLaunchConfig bad;
        std::memset(&bad, 0xA5, sizeof(bad));
        Check(Parse({ "--seconds=0" }, &bad) != 0, "explicit zero seconds rejected");
        Check(bad.mode == SSSV_LAUNCH_INVALID,
              "rejected zero seconds is INVALID mode, not normal");
        Check(bad.seconds == 0 && bad.stall_seconds == 0,
              "rejected zero seconds leaves no timing state");
    }

    sssv_launch_config_defaults(&config);
    Check(sssv_parse_launch_config(1, nullptr, nullptr) == -1,
          "null output rejected");
    Check(sssv_parse_launch_config(2, nullptr, &config) == -1,
          "argc>1 null argv rejected");
    Check(config.mode == SSSV_LAUNCH_INVALID &&
              std::strcmp(config.error, "invalid-argv") == 0,
          "null argv reports invalid-argv");
    {
        char* argv_null[] = { nullptr, nullptr };
        Check(sssv_parse_launch_config(2, argv_null, &config) == -1,
              "null argv element rejected");
        Check(config.mode == SSSV_LAUNCH_INVALID &&
                  std::strcmp(config.error, "empty-argument") == 0,
              "null argv element reports empty-argument");
    }
    {
        char argv0[] = "sdmc:/switch/sssv-game/sssv-nx.nro";
        char flag0[] = "--seconds=60";
        char* argv[] = { flag0, nullptr };
        Check(sssv_parse_launch_config(1, argv, &config) == 0,
              "argv[0] is ignored as a flag");
        Check(config.mode == SSSV_LAUNCH_NORMAL && config.seconds == 0,
              "argv[0] flag-shaped text does not arm bounded mode");
        (void)argv0;
    }
    Check(sssv_launch_run_id_valid("abc") == 1, "validator accepts abc");
    Check(sssv_launch_run_id_valid("") == 0, "validator rejects empty");
    Check(sssv_launch_run_id_valid(".abc") == 0, "validator rejects leading dot");
    Check(sssv_launch_run_id_valid("a b") == 0, "validator rejects space");

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
