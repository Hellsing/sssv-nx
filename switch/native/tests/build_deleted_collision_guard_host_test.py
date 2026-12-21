#!/usr/bin/env python3
"""Build and run the deleted-entity collision-grid sentinel regression.

This is a focused production-path host regression for the Overlay-2 frame-562
root cause: after INTRO script 33 executes opcode 0x13 and deletes its own DOG
entity, the post-script movement/collision consumer reaches
check_collision_against_animals_6C8C7C with the deleted entity. The US 1.0
source omits the EU 1.1 0x7FFF guard in that function, so the deleted entity's
collisionGridCells[0] sentinel is used as an index into the 40-entry
gCollisionGridHeads array.

The harness stages a fresh pinned source tree, decodes the actual locally
extracted INTRO command and animal sections through the production
switch/native/src/level_compat.c decoder, and compiles the real production
translation units (overlay2_725D10.c interpreter, overlay2_6D9330.c deletion,
ssv/collist2.c grid lists and staged ssv/collision.c collision lookup) with
WSL GCC AddressSanitizer + UndefinedBehaviorSanitizer. Only unrelated external
game dependencies that are not reached on this path are left unresolved or
provided as small test containers; see deleted_collision_guard_host_test.c.

Scope: the test proves the guarded collision-lookup contract after the real
interpreter/delete path; the uninstrumented post-return caller chain
(resolve_movement_and_collision / func_8030E208_71F8B8) is established by the
source audit, not compiled here. The script starts from the Session-34 mid-script
state (base 33, count 9) and the decoded animal section supplies fixture fields
rather than the full spawn/command setup.

The extracted INTRO section bytes are read from local Session-25 evidence at
out/native/evidence/session25/payloads/ and copied into the untracked test
build directory; no ROM-derived bytes are embedded in tracked source.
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
INTRO_CAN_SHA256 = (
    "75D9E4970A00C28DEC923D791D6C8CE1C1426F91017D7680261E0E99AE16D155")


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
                    "deleted_collision_guard_host"))
    parser.add_argument(
        "--legacy-pinned", action="store_true",
        help="compile the pinned (unguarded) ssv/collision.c as a RED "
             "negative control and require the sanitizer failure")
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
    can_path = intro_dir / "sec05_type1.bin"
    if not commands_path.is_file() or not can_path.is_file():
        raise SystemExit(
            "local extracted INTRO evidence missing under %s (expected "
            "sec03_type4.bin and sec05_type1.bin from Session 25)" % intro_dir)
    command_bytes = commands_path.read_bytes()
    can_bytes = can_path.read_bytes()
    if sha256_bytes(command_bytes) != INTRO_COMMANDS_SHA256:
        raise SystemExit("INTRO command section SHA-256 mismatch")
    if sha256_bytes(can_bytes) != INTRO_CAN_SHA256:
        raise SystemExit("INTRO can section SHA-256 mismatch")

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

    def staged_or_pinned(rel: str) -> Path:
        staged = stage / "src.us" / rel
        if staged.is_file():
            text = staged.read_text(encoding="utf-8", errors="replace")
            if "sssv_native_diag_guest_checkpoint" in text:
                raise SystemExit(
                    "diagnostic staging leaked into the host regression: " +
                    rel)
            return staged
        return sssv / "src.us" / rel

    overlay725_src = staged_or_pinned("overlay2_725D10.c")
    overlay6d_src = staged_or_pinned("overlay2_6D9330.c")
    collist2_src = staged_or_pinned("sssv/collist2.c")

    staged_collision = stage / "src.us" / "sssv" / "collision.c"
    pinned_collision = sssv / "src.us" / "sssv" / "collision.c"
    if args.legacy_pinned:
        collision_src = pinned_collision
        print("collision source: pinned (negative control)")
    elif staged_collision.is_file():
        staged_text = staged_collision.read_text(
            encoding="utf-8", errors="replace")
        if "sssv-nx N08 deleted-entity collision-cell guard" not in staged_text:
            raise SystemExit(
                "staged ssv/collision.c is missing the deleted-entity guard")
        if "SSSV_DIAG_STAGE_GUEST_COLLISION" in staged_text:
            raise SystemExit(
                "production staged collision.c contains diagnostic markers")
        collision_src = staged_collision
        print("collision source: staged (guarded)")
    else:
        collision_src = pinned_collision
        print("collision source: pinned (staged guard absent; RED expected)")

    work = root / "work"
    work.mkdir()
    intro_data = work / "intro_data.c"
    intro_data.write_text(
        "/* Generated at test time from local Session-25 INTRO evidence. */\n"
        "/* sec03_type4.bin SHA-256 %s */\n"
        "/* sec05_type1.bin SHA-256 %s */\n"
        % (INTRO_COMMANDS_SHA256, INTRO_CAN_SHA256)
        + c_array("sssvnx_test_intro_commands", command_bytes) + "\n"
        + c_array("sssvnx_test_intro_can", can_bytes) + "\n",
        encoding="utf-8", newline="\n")

    build_sh = work / "build.sh"
    q = shlex.quote
    build_sh.write_text(
        "#!/usr/bin/env bash\n"
        "set -euo pipefail\n"
        "root=" + q(wsl_path(REPO)) + "\n"
        "pin=" + q(wsl_path(sssv)) + "\n"
        "stage=" + q(wsl_path(stage)) + "\n"
        "collision=" + q(wsl_path(collision_src)) + "\n"
        "ov725=" + q(wsl_path(overlay725_src)) + "\n"
        "ov6d=" + q(wsl_path(overlay6d_src)) + "\n"
        "collist2=" + q(wsl_path(collist2_src)) + "\n"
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
        "cc \"$root/switch/native/tests/deleted_collision_guard_host_test.c\" obj/test.o\n"
        "cc \"$work/intro_data.c\" obj/intro_data.o\n"
        "cc \"$collision\" obj/collision.o\n"
        "cc \"$ov725\" obj/overlay2_725D10.o\n"
        "cc \"$ov6d\" obj/overlay2_6D9330.o\n"
        "cc \"$collist2\" obj/collist2.o\n"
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
        raw = exc.stdout or ""
        if isinstance(raw, bytes):
            raw = raw.decode("utf-8", "replace")
        print(raw.rstrip())
        print("HOST_TEST_TIMEOUT: exceeded 300 s")
        return 1
    print(output.rstrip())
    ubsan_signature = (
        "collision.c:862" in output and
        "index 32767 out of bounds for type 'CollisionNode [40]'" in output)
    asan_signature = (
        "AddressSanitizer: global-buffer-overflow" in output and
        "gCollisionGridHeads" in output)
    red_signature = ubsan_signature or asan_signature
    if args.legacy_pinned:
        if proc.returncode != 0 and red_signature:
            print("NEGATIVE_CONTROL: PASS (pinned US 1.0 source triggers "
                  "out-of-bounds collisionGridCells[0] read)")
            return 0
        print("NEGATIVE_CONTROL: FAIL (expected sanitizer failure did not occur)")
        return 1
    if proc.returncode != 0 or "RESULT: PASS" not in output:
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
