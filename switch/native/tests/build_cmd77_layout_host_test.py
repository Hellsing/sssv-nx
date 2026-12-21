#!/usr/bin/env python3
"""Build and run the CmdType77 little-endian ABI host regression.

Stages a fresh pinned source tree, decodes the local Session-25 INTRO command
section through the production switch/native/src/level_compat.c decoder, and
compiles the real staged include/structs.h and overlay2_725D10.c
execute_entity_command with WSL GCC ASan+UBSan. Only the external camera
consumers func_80343AE0_755190 / func_80343C74_755324 are replaced by recording
interceptors. No ROM-derived bytes are committed; generated fixtures stay under
out/native/tests/cmd77_layout_host.
"""

from __future__ import annotations

import argparse
import hashlib
import shlex
import shutil
import subprocess
import sys
import time
from pathlib import Path

from pin_reader import sssv_pin

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
TESTS = REPO / "switch" / "native" / "tests"
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = sssv_pin(REPO)
DEFAULT_INTRO_DIR = (REPO / "out" / "native" / "evidence" / "session25" /
                     "payloads")
INTRO_COMMANDS_SHA256 = (
    "5867A505D738A202C3B66E7DD7F5CE26021CC643B3D862732EB98F9346851BAF")

OLD_CMD77 = (
    "  /* 0x6 */ struct {\n"
    "                s8  unk0 : 5;\n"
    "                u8  unk5 : 1;\n"
    "                u8  unk6 : 1;\n"
    "                u8  pad7 : 1;\n"
    "            } unk6;\n"
    "  /* 0x7 */ struct {\n"
    "                u8  unk0 : 5;\n"
    "                u8  unk5 : 3;\n"
    "            } unk7;\n"
)
NEW_CMD77 = (
    "  /* 0x6 */ struct {\n"
    "                u8  pad7 : 1;\n"
    "                u8  unk6 : 1;\n"
    "                u8  unk5 : 1;\n"
    "                s8  unk0 : 5;\n"
    "            } unk6;\n"
    "  /* 0x7 */ struct {\n"
    "                u8  unk5 : 3;\n"
    "                u8  unk0 : 5;\n"
    "            } unk7;\n"
)


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


def wsl_path(path: Path) -> str:
    resolved = path.resolve()
    text = str(resolved)
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def c_array(name: str, data: bytes) -> str:
    lines = ["const unsigned char %s[%d] = {" % (name, len(data))]
    for offset in range(0, len(data), 16):
        chunk = data[offset:offset + 16]
        lines.append("    " + ", ".join("0x%02Xu" % b for b in chunk) + ",")
    lines.append("};")
    lines.append("const unsigned long %s_len = %dUL;" % (name, len(data)))
    return "\n".join(lines)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--sssv", default=str(PIN))
    parser.add_argument("--intro-dir", default=str(DEFAULT_INTRO_DIR))
    parser.add_argument(
        "--root",
        default=str(REPO / "out" / "native" / "tests" /
                    "cmd77_layout_host"))
    parser.add_argument(
        "--legacy-cmd77", action="store_true",
        help="replace the staged CmdType77 declarations with the pinned "
             "big-endian-order declaration as a negative control")
    args = parser.parse_args(argv)

    sssv = Path(args.sssv).resolve()
    intro_dir = Path(args.intro_dir).resolve()
    if not (sssv / "src.us").is_dir():
        raise SystemExit("pinned sssv checkout missing: %s" % sssv)
    head = subprocess.run(["git", "-C", str(sssv), "rev-parse", "HEAD"],
                          capture_output=True, text=True)
    if head.returncode != 0 or head.stdout.strip() != PIN_COMMIT:
        raise SystemExit("pinned sssv checkout is not at %s" % PIN_COMMIT)
    diff = subprocess.run(["git", "-C", str(sssv), "diff", "--ignore-cr-at-eol",
                           "--quiet"])
    if diff.returncode != 0:
        raise SystemExit("pinned sssv checkout has tracked modifications")

    commands_path = intro_dir / "sec03_type4.bin"
    if not commands_path.is_file():
        raise SystemExit(
            "local extracted INTRO command evidence missing under %s (expected "
            "sec03_type4.bin from Session 25)" % intro_dir)
    command_bytes = commands_path.read_bytes()
    if sha256_bytes(command_bytes) != INTRO_COMMANDS_SHA256:
        raise SystemExit("INTRO command section SHA-256 mismatch")

    root = Path(args.root).resolve()
    tests_root = (REPO / "out" / "native" / "tests").resolve()
    if (not root.is_relative_to(tests_root)) or root == tests_root:
        raise SystemExit("root must be a strict child of out/native/tests/")
    if root.exists():
        for attempt in range(5):
            try:
                shutil.rmtree(root)
                break
            except OSError:
                if attempt == 4:
                    raise
                time.sleep(0.2)
    root.mkdir(parents=True)
    stage = root / "stage"
    proc = subprocess.run(
        [sys.executable, str(TOOLS / "stage_game_sources.py"),
         "--sssv", str(sssv), "--stage", str(stage),
         "--pin", PIN_COMMIT, "--repo", str(REPO)],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
        encoding="utf-8", errors="replace")
    if proc.returncode != 0:
        print(proc.stdout)
        return proc.returncode

    if args.legacy_cmd77:
        structs_path = stage / "include" / "structs.h"
        text = structs_path.read_text(encoding="utf-8")
        if text.count(NEW_CMD77) == 1:
            text = text.replace(NEW_CMD77, OLD_CMD77, 1)
            structs_path.write_text(text, encoding="utf-8", newline="\n")
            print("structs source: legacy pinned CmdType77 (negative control)")
        elif text.count(OLD_CMD77) == 1:
            print("structs source: legacy pinned CmdType77 (already pinned)")
        else:
            raise SystemExit("cannot build legacy CmdType77 negative control")
    else:
        structs = (stage / "include" / "structs.h").read_text(
            encoding="utf-8")
        if structs.count(NEW_CMD77) == 1:
            print("structs source: staged LE CmdType77")
        elif structs.count(OLD_CMD77) == 1:
            print("structs source: staged pinned CmdType77 (RED expected)")
        else:
            raise SystemExit("staged CmdType77 block not recognized")

    overlay = stage / "src.us" / "overlay2_725D10.c"
    if not overlay.is_file():
        overlay = sssv / "src.us" / "overlay2_725D10.c"
    if "sssv_native_diag_guest_checkpoint" in overlay.read_text(
            encoding="utf-8", errors="replace"):
        raise SystemExit("diagnostic staging leaked into host regression")

    work = root / "work"
    work.mkdir()
    (work / "intro_data.c").write_text(
        "/* Generated at test time from local Session-25 INTRO evidence. */\n"
        "/* sec03_type4.bin SHA-256 %s */\n" % INTRO_COMMANDS_SHA256
        + c_array("sssvnx_test_intro_commands", command_bytes) + "\n",
        encoding="utf-8", newline="\n")

    build_sh = work / "build.sh"
    q = shlex.quote
    build_sh.write_text(
        "#!/usr/bin/env bash\n"
        "set -euo pipefail\n"
        "root=" + q(wsl_path(REPO)) + "\n"
        "stage=" + q(wsl_path(stage)) + "\n"
        "overlay=" + q(wsl_path(overlay)) + "\n"
        "work=" + q(wsl_path(work)) + "\n"
        "cd \"$work\"\n"
        "inc=(-I\"$root/switch/native/compat\"\n"
        "     -I\"$stage/include\"\n"
        "     -I\"$stage/include/2.0I\"\n"
        "     -I\"$stage/include/2.0I/PR\")\n"
        "defs=(-DAVOID_UB -DF3DEX_GBI -DNON_MATCHING -DSSSV -DVERSION_US\n"
        "      -DWIN32 -D_FINALROM -D_LANGUAGE_C -D__SWITCH__\n"
        "      -Drand=sssvnx_game_rand -Dstrcat=sssvnx_game_strcat\n"
        "      -Dstrcmp=sssvnx_game_strcmp -Dstrcpy=sssvnx_game_strcpy\n"
        "      -Dstrncpy=sssvnx_game_strncpy)\n"
        "flags=(-std=gnu17 -O0 -g -fsanitize=address,undefined\n"
        "       -fno-sanitize-recover=all -fno-omit-frame-pointer\n"
        "       -ffunction-sections -fdata-sections -fno-strict-aliasing\n"
        "       -fwrapv -fsigned-char -w)\n"
        "rm -rf obj && mkdir obj\n"
        "cc() { gcc \"${flags[@]}\" \"${defs[@]}\" \"${inc[@]}\" -c \"$1\" -o \"$2\"; }\n"
        "cc \"$root/switch/native/tests/cmd77_layout_host_test.c\" obj/test.o\n"
        "cc \"$work/intro_data.c\" obj/intro_data.o\n"
        "cc \"$overlay\" obj/overlay2_725D10.o\n"
        "cc \"$root/switch/native/src/level_compat.c\" obj/level_compat.o\n"
        "gcc \"${flags[@]}\" -no-pie -Wl,--gc-sections \\\n"
        "    -Wl,--unresolved-symbols=ignore-all obj/*.o -o test.exe\n"
        "ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \\\n"
        "    ./test.exe\n",
        encoding="utf-8", newline="\n")

    try:
        proc = subprocess.run(["wsl", "-e", "bash", wsl_path(build_sh)],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True, encoding="utf-8", errors="replace",
                              timeout=300)
        output = proc.stdout
    except subprocess.TimeoutExpired as exc:
        output = (exc.stdout or "") + "\nbuild/run timed out"
        print(output)
        return 1
    print(output.rstrip())
    return 0 if proc.returncode == 0 and "RESULT: PASS" in output else 1


if __name__ == "__main__":
    raise SystemExit(main())
