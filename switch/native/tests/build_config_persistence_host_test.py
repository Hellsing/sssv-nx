#!/usr/bin/env python3
"""Real-SDK configuration persistence and process-relaunch host test.

Compiles the actual pinned SDK Config.cpp + ConsoleVariable.cpp with the real
production ssvv_gui.cpp and real ImGui, then runs separate OS processes for
save, relaunch verification, version migration and interrupted-save recovery.
"""
from __future__ import annotations

import json
import re
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
TESTS = REPO / "switch" / "native" / "tests"
ROOT = REPO / "out" / "native" / "tests" / "config_relaunch"
FIXTURE = TESTS / "fake_gui_lus_realcfg"
PIN_FILE = REPO / "switch" / "native" / "pins.cmake"
COMPILE_TIMEOUT_S = 300
RUN_TIMEOUT_S = 120


def wsl_path(path: Path) -> str:
    text = str(path.resolve())
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def q(path: Path) -> str:
    return shlex.quote(wsl_path(path))


def read_pins() -> tuple[str, str] | None:
    text = PIN_FILE.read_text(encoding="utf-8")
    ss = re.search(r'set\(SSSVNX_SSSV_PIN\s+"([0-9a-f]{40})"', text)
    lus = re.search(r'set\(SSSVNX_LUS_PIN\s+"([0-9a-f]{40})"', text)
    if not ss or not lus:
        return None
    return ss.group(1), lus.group(1)


def imgui_version(imgui: Path) -> tuple[int, int, int] | None:
    try:
        text = (imgui / "imgui.h").read_text(encoding="utf-8", errors="replace")
    except OSError:
        return None
    match = re.search(r'#define\s+IMGUI_VERSION\s+"(\d+)\.(\d+)(?:\.(\d+))?', text)
    if not match:
        return None
    return int(match.group(1)), int(match.group(2)), int(match.group(3) or 0)


def find_dir(candidates):
    for c in candidates:
        if c.is_dir():
            return c
    return None


def find_imgui():
    candidates = [REPO / "out" / "native" / "build-m04a-s57-audio" / "_deps" / "imgui-src"]
    candidates += sorted((REPO / "out" / "native").glob("build-*/_deps/imgui-src"))
    for imgui in candidates:
        required = ("imgui.cpp", "imgui.h", "imgui_draw.cpp", "imgui_tables.cpp",
                    "imgui_widgets.cpp", "imgui_internal.h")
        if not all((imgui / name).is_file() for name in required):
            continue
        version = imgui_version(imgui)
        if version is None or version < (1, 91, 4):
            continue
        return imgui
    return None


def find_json_include():
    candidates = [REPO / "out" / "native" / "build-m04a-s57-audio" / "_deps" /
                  "nlohmann_json-src" / "include"]
    candidates += [p / "include" for p in sorted(
        (REPO / "out" / "native").glob("build-*/_deps/nlohmann_json-src"))]
    for c in candidates:
        if (c / "nlohmann" / "json.hpp").is_file():
            return c
    return None


def find_sdk():
    candidates = [REPO.parent / "sssv-native" / "libultraship-nx-fork"]
    for c in candidates:
        required = (
            c / "src" / "ship" / "config" / "Config.cpp",
            c / "src" / "ship" / "config" / "ConsoleVariable.cpp",
            c / "include" / "ship" / "config" / "Config.h",
            c / "include" / "ship" / "config" / "ConsoleVariable.h",
        )
        if all(path.is_file() for path in required):
            return c
    return None


def verify_sdk_pin(sdk: Path, expected: str) -> str | None:
    head = subprocess.run(
        ["git", "-C", str(sdk), "rev-parse", "HEAD"],
        capture_output=True, text=True, timeout=30)
    if head.returncode != 0 or head.stdout.strip() != expected:
        return f"SDK fork HEAD {head.stdout.strip()!r} != pinned {expected}"
    status = subprocess.run(
        ["git", "-C", str(sdk), "status", "--porcelain", "--untracked-files=all"],
        capture_output=True, text=True, timeout=30)
    if status.returncode != 0 or status.stdout.strip():
        return "SDK fork checkout is dirty against the pin"
    return None


def make_config(version=2, deadzone=20, master=100, music=100, sfx=100, muted=0,
                show_fps=0, render_mode=0, menu_scale=100, menu_opacity=92,
                show_diag=0, rebuild=0):
    return {
        "CVars": {
            "sssv": {
                "settings": {"version": version},
                "audio": {"master": master, "music": music, "sfx": sfx,
                          "muted": muted},
                "graphics": {"showFps": show_fps, "renderMode": render_mode},
                "controls": {"deadzone": deadzone},
                "interface": {"menuScale": menu_scale, "menuOpacity": menu_opacity,
                              "showDiagnostics": show_diag},
                "gameData": {"rebuildNextStartup": rebuild},
            }
        }
    }


def run_exe(exe, cwd, args):
    cmd = "cd " + shlex.quote(wsl_path(cwd)) + " && " + \
          " ".join(shlex.quote(str(a)) for a in [wsl_path(exe)] + args)
    try:
        proc = subprocess.run(["wsl", "bash", "-lc", cmd], capture_output=True,
                              text=True, timeout=RUN_TIMEOUT_S)
    except subprocess.TimeoutExpired:
        print(f"FAIL: process timed out: {args}", file=sys.stderr)
        return 124
    if proc.stdout:
        lines = [line for line in proc.stdout.splitlines()
                 if not line.startswith("SSSV_NATIVE_GUI_")]
        if lines:
            print("\n".join(lines))
    if proc.stderr:
        print(proc.stderr, end="", file=sys.stderr)
    return proc.returncode


def main() -> int:
    pins = read_pins()
    if pins is None:
        print("ERROR: unable to read pins from switch/native/pins.cmake",
              file=sys.stderr)
        return 1
    sssv_pin, lus_pin = pins
    imgui = find_imgui()
    json_inc = find_json_include()
    sdk = find_sdk()
    if imgui is None or json_inc is None or sdk is None:
        missing = []
        if imgui is None:
            missing.append("cached ImGui >= 1.91.4 sources")
        if json_inc is None:
            missing.append("nlohmann/json headers")
        if sdk is None:
            missing.append("pinned libultraship-nx-fork checkout")
        print("SKIP: missing " + ", ".join(missing))
        return 77
    pin_error = verify_sdk_pin(sdk, lus_pin)
    if pin_error:
        print(f"ERROR: {pin_error}", file=sys.stderr)
        return 1
    if ROOT.exists():
        shutil.rmtree(ROOT)
    ROOT.mkdir(parents=True)
    exe = ROOT / "config_relaunch_host_test"
    sources = [
        SRC / "sssv_gui.cpp",
        SRC / "mods.c",
        sdk / "src" / "ship" / "config" / "Config.cpp",
        sdk / "src" / "ship" / "config" / "ConsoleVariable.cpp",
        imgui / "imgui.cpp",
        imgui / "imgui_draw.cpp",
        imgui / "imgui_tables.cpp",
        imgui / "imgui_widgets.cpp",
        TESTS / "config_relaunch_host_test.cpp",
    ]
    includes = [
        FIXTURE,
        SRC,
        COMPAT,
        sdk / "include",
        json_inc,
        imgui,
    ]
    inc_flags = " ".join("-I" + q(p) for p in includes)
    src_flags = " ".join(q(p) for p in sources)
    defines = [
        "-DSSSVNX_NATIVE_AUDIO=1",
        '-DSSSVNX_BUILD_ID="m04a-s58-config-host"',
        '-DSSSVNX_DISPLAY_VERSION="0.1.0-preview.1-host"',
        f'-DSSSVNX_SSSV_PIN="{sssv_pin}"',
        f'-DSSSVNX_LUS_PIN="{lus_pin}"',
    ]
    def_flags = " ".join(shlex.quote(d) for d in defines)
    compile_cmd = (
        "g++ -std=c++17 -O1 -g -Wall -Wextra -Wno-unused-parameter "
        "-fsanitize=address,undefined -fno-sanitize-recover=undefined "
        f"{def_flags} {inc_flags} {src_flags} -o {q(exe)}"
    )
    try:
        build = subprocess.run(["wsl", "bash", "-lc", compile_cmd],
                               capture_output=True, text=True,
                               timeout=COMPILE_TIMEOUT_S)
    except subprocess.TimeoutExpired:
        print("ERROR: config persistence compile timed out", file=sys.stderr)
        return 1
    if build.stdout:
        print(build.stdout, end="")
    if build.stderr:
        print(build.stderr, end="", file=sys.stderr)
    if build.returncode != 0:
        return build.returncode

    work = ROOT / "work"
    failures = 0

    def run(args):
        nonlocal failures
        print(f"--- {' '.join(args)} ---")
        rc = run_exe(exe, ROOT, args)
        if rc != 0:
            failures += 1

    # 1. Full save -> process exit -> relaunch -> verify -> cleared relaunch.
    write_dir = work / "write"
    write_dir.mkdir(parents=True)
    run(["write", wsl_path(write_dir)])
    run(["verify", wsl_path(write_dir)])
    run(["verify-cleared", wsl_path(write_dir)])

    # 2. Settings version 1 -> 2 migration across a real process boundary.
    for name, dz_old, dz_new in (("migrate_default_25", 25, 20),
                                 ("migrate_explicit_33", 33, 33)):
        d = work / name
        d.mkdir(parents=True)
        (d / "sssv-native.json").write_text(
            json.dumps(make_config(version=1, deadzone=dz_old, master=73,
                                   music=81, sfx=67, muted=0, show_fps=1,
                                   render_mode=2, menu_scale=120,
                                   menu_opacity=80, show_diag=1, rebuild=1),
                       indent=2),
            encoding="utf-8")
        run(["migrate", wsl_path(d), str(dz_new)])
        run(["verify-migration", wsl_path(d), str(dz_new)])
        data = json.loads((d / "sssv-native.json").read_text(encoding="utf-8"))
        cv = data["CVars"]["sssv"]
        ok = (cv["settings"]["version"] == 2 and
              cv["controls"]["deadzone"] == dz_new and
              cv["audio"]["master"] == 73 and
              cv.get("mods", {}) == {
                  "titleScreenButtons": 1,
                  "skipStartup": 2,
                  "animalDetail": 1,
                  "fastForward": 1,
                  "fastForwardMode": 1,
                  "fastForwardBinding": 1,
                  "hdWorld": 1,
                  "hdInterface": 1,
                  "hdText": 1,
              })
        print(f"{'PASS' if ok else 'FAIL'}: migration {name} disk values")
        if not ok:
            failures += 1

    # 3. Interrupted save: primary missing + valid backup (SDK atomic-rename
    #    crash window) restored through the app path on the next launch.
    d = work / "recover_missing"
    d.mkdir(parents=True)
    (d / "sssv-native.json.bak.123.1").write_text(
        json.dumps(make_config(version=2, deadzone=31, master=64, music=55,
                               sfx=44, menu_scale=111, menu_opacity=77),
                   indent=2),
        encoding="utf-8")
    run(["recover-missing", wsl_path(d)])
    if not (d / "sssv-native.json").is_file():
        print("FAIL: recover_missing primary not restored")
        failures += 1

    # 4. Corrupt JSON-shaped primary + valid backup: SDK Config quarantines the
    #    unreadable bytes and restores previous data.
    d = work / "recover_corrupt"
    d.mkdir(parents=True)
    (d / "sssv-native.json").write_text("{truncated-or-interrupted-primary",
                                        encoding="utf-8")
    (d / "sssv-native.json.bak.124.1").write_text(
        json.dumps(make_config(version=2, deadzone=20, master=77, music=66,
                               sfx=55), indent=2),
        encoding="utf-8")
    run(["recover-corrupt", wsl_path(d)])

    # 5. Invalid backup is never promoted or deleted.
    d = work / "invalid_backup"
    d.mkdir(parents=True)
    (d / "sssv-native.json.bak.1.1").write_text("NOT-A-VALID-BACKUP-SENTINEL",
                                                encoding="utf-8")
    run(["invalid-backup", wsl_path(d)])

    # 6. Out-of-range mod values fall back to enhanced defaults while
    #    valid existing user settings remain untouched and persist.
    d = work / "clamp_invalid"
    d.mkdir(parents=True)
    cfg = make_config(version=2, deadzone=33, master=88, render_mode=2,
                      menu_scale=120)
    cfg["CVars"]["sssv"]["mods"] = {
        "titleScreenButtons": 99,
        "skipStartup": -4,
        "animalDetail": 7,
        "fastForward": 3,
        "fastForwardMode": 9,
        "fastForwardBinding": 5,
        "hdWorld": 9,
        "hdInterface": -2,
        "hdText": 7,
    }
    (d / "sssv-native.json").write_text(json.dumps(cfg, indent=2),
                                        encoding="utf-8")
    run(["clamp-invalid", wsl_path(d)])
    data = json.loads((d / "sssv-native.json").read_text(encoding="utf-8"))
    mods = data["CVars"]["sssv"]["mods"]
    expected_mods = {
        "titleScreenButtons": 1,
        "skipStartup": 2,
        "animalDetail": 1,
        "fastForward": 1,
        "fastForwardMode": 1,
        "fastForwardBinding": 1,
        "hdWorld": 1,
        "hdInterface": 1,
        "hdText": 1,
    }
    ok = (mods == expected_mods and
          data["CVars"]["sssv"]["audio"]["master"] == 88 and
          data["CVars"]["sssv"]["controls"]["deadzone"] == 33)
    print(f"{'PASS' if ok else 'FAIL'}: clamp-invalid disk values")
    if not ok:
        failures += 1

    print(f"CONFIG_RELAUNCH: {'PASS' if failures == 0 else 'FAIL'} "
          f"failed_processes={failures}")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
