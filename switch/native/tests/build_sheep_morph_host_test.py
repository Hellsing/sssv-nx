#!/usr/bin/env python3
"""Build and run the S47-V04 sheep wool morph producer-to-translator regression.

Stages a fresh pinned source tree and compiles:
  * the actual staged (or pinned for the RED/negative control)
    src.us/sssv/animals/sheep.c as C,
  * pinned src.us/core/mtx.c for the real gSineTable256,
  * sheep_morph_producer.c against the staged 2.0I GBI headers with the
    production sssvnx_gbi_compat.h force-included,
  * real switch/native/src/gfx_token.c (fake switch.h), run_state.c and
    production switch/native/src/gfx_translate.cpp,
  * sheep_morph_host_test.cpp (synthetic BE vertex fixtures, independent
    morph reference, LE pool control).

Everything is built with WSL GCC/G++ ASan+UBSan and stays under
out/native/tests/sheep_morph_host/{positive,legacy}. No ROM-derived geometry
is embedded or committed.

Pass --legacy-producer to compile the pinned unfixed sheep.c as a controlled
negative control and require the expected RESULT: FAIL failure count.
"""

from __future__ import annotations

import argparse
import re
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
TESTS = REPO / "switch" / "native" / "tests"
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
PIN = REPO.parent / "sssv-native" / "sssv"
LUS = REPO.parent / "sssv-native" / "libultraship-nx-fork"
EXPECTED_CHECKS = 74
EXPECTED_LEGACY_FAILURES = 20
LEGACY_DETAIL_RAW = (
    "DETAIL raw phase=0 vertex=0 expected=(269,-325,19) got=(3330,-18744,29459)")
LEGACY_DETAIL_TRANSLATED = (
    "DETAIL translated phase=0 vertex=0 expected=(269,-325,19) "
    "got=(3330,-18744,29459)")
LEGACY_FAILURE_LABELS = tuple(
    "FAIL: tick %d phase %d: %s" % (tick, phase, label)
    for tick, phase in ((1, 0), (2, 1), (8, 8), (16, 16))
    for label in (
        "all 52 raw target coordinates are BE and match reference",
        "all 52 raw target normal bytes match reference",
        "translated coordinates/flags/tc match reference",
        "translated normals/alpha match reference",
        "observed coordinates stay within derived morph bounds",
    ))


def _read_pins() -> tuple[str, str]:
    text = (REPO / "switch" / "native" / "pins.cmake").read_text(encoding="utf-8")
    sssv = re.search(r'set\(SSSVNX_SSSV_PIN "([0-9a-f]{40})"', text)
    lus = re.search(r'set\(SSSVNX_LUS_PIN "([0-9a-f]{40})"', text)
    if not sssv or not lus:
        raise SystemExit("SSSVNX_SSSV_PIN/SSSVNX_LUS_PIN missing from pins.cmake")
    return sssv.group(1), lus.group(1)


PIN_COMMIT, LUS_PIN = _read_pins()


def wsl_path(path: Path) -> str:
    resolved = path.resolve()
    text = str(resolved)
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def git_head_and_clean(path: Path, expected: str, label: str) -> None:
    head = subprocess.run(["git", "-C", str(path), "rev-parse", "HEAD"],
                          capture_output=True, text=True, timeout=30)
    if head.returncode != 0 or head.stdout.strip() != expected:
        raise SystemExit("%s checkout is not at %s" % (label, expected))
    diff = subprocess.run(["git", "-C", str(path), "diff",
                           "--ignore-cr-at-eol", "--quiet"], timeout=30)
    if diff.returncode != 0:
        raise SystemExit("%s checkout has tracked modifications" % label)
    status = subprocess.run(
        ["git", "-C", str(path), "status", "--porcelain",
         "--untracked-files=all"],
        capture_output=True, text=True, timeout=30)
    if status.returncode != 0 or status.stdout.strip():
        raise SystemExit("%s checkout has untracked or modified files" % label)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--sssv", default=str(PIN))
    parser.add_argument("--lus", default=str(LUS))
    parser.add_argument("--legacy-producer", action="store_true",
                        help="compile the pinned unfixed sheep.c as the "
                             "controlled negative control and expect FAIL")
    args = parser.parse_args(argv)
    sssv = Path(args.sssv).resolve()
    lus = Path(args.lus).resolve()
    if not (sssv / "src.us").is_dir():
        raise SystemExit("pinned sssv checkout missing")
    if not (lus / "include" / "fast" / "f3dex.h").is_file():
        raise SystemExit("pinned libultraship checkout missing")
    git_head_and_clean(sssv, PIN_COMMIT, "pinned sssv")
    git_head_and_clean(lus, LUS_PIN, "pinned libultraship")

    root = (REPO / "out" / "native" / "tests" / "sheep_morph_host" /
            ("legacy" if args.legacy_producer else "positive"))
    if root.exists():
        for attempt in range(5):
            try:
                shutil.rmtree(root)
                break
            except OSError:
                if attempt == 4:
                    raise
    root.mkdir(parents=True)
    stage = root / "stage"
    proc = subprocess.run(
        [sys.executable, str(TOOLS / "stage_game_sources.py"),
         "--sssv", str(sssv), "--stage", str(stage),
         "--pin", PIN_COMMIT, "--repo", str(REPO)],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
        encoding="utf-8", errors="replace", timeout=240)
    if proc.returncode != 0:
        print(proc.stdout)
        return proc.returncode

    pinned_sheep = sssv / "src.us" / "sssv" / "animals" / "sheep.c"
    staged_sheep = stage / "src.us" / "sssv" / "animals" / "sheep.c"
    staged_sheep_h = stage / "src.us" / "sssv" / "animals" / "sheep.h"
    if args.legacy_producer:
        sheep_src = pinned_sheep
        print("sheep source: pinned (negative control)")
    elif staged_sheep.is_file():
        text = staged_sheep.read_text(encoding="utf-8", errors="replace")
        if (text.count("sssvnx_sheep_be16_load(") != 4 or
                text.count("sssvnx_sheep_be16_store(") != 4 or
                text.count("sssvnx_sheep_phase(") != 2 or
                "vtx1[i].n.ob[" in text or "vtx2[i].n.ob[" in text):
            raise SystemExit(
                "staged sheep.c is not the corrected big-endian morph "
                "(helper counts or raw coordinate accesses drifted)")
        if not staged_sheep_h.is_file():
            raise SystemExit("fresh stage missing sibling sheep.h")
        sheep_src = staged_sheep
        print("sheep source: staged (big-endian morph)")
    else:
        raise SystemExit(
            "fresh stage missing transformed sheep.c; fix staging or use "
            "--legacy-producer for the pinned negative control")

    mtx_src = sssv / "src.us" / "core" / "mtx.c"
    work = root / "work"
    work.mkdir()
    exe = root / "sheep_morph_host_test"

    q = shlex.quote
    build_sh = work / "build.sh"
    build_sh.write_text(
        "#!/usr/bin/env bash\n"
        "set -euo pipefail\n"
        "root=" + q(wsl_path(REPO)) + "\n"
        "stage=" + q(wsl_path(stage)) + "\n"
        "sheep=" + q(wsl_path(sheep_src)) + "\n"
        "mtx=" + q(wsl_path(mtx_src)) + "\n"
        "lus=" + q(wsl_path(lus)) + "\n"
        "work=" + q(wsl_path(work)) + "\n"
        "exe=" + q(wsl_path(exe)) + "\n"
        "compat=\"$root/switch/native/compat\"\n"
        "src=\"$root/switch/native/src\"\n"
        "tests=\"$root/switch/native/tests\"\n"
        "cd \"$work\"\n"
        "inc=(-I\"$compat\" -I\"$stage/include\" -I\"$stage/include/2.0I\"\n"
        "     -I\"$stage/include/2.0I/PR\")\n"
        "defs=(-DAVOID_UB -DF3DEX_GBI -DNON_MATCHING -DSSSV -DVERSION_US\n"
        "      -DWIN32 -D_FINALROM -D_LANGUAGE_C -D__SWITCH__\n"
        "      -Drand=sssvnx_game_rand -Dstrcat=sssvnx_game_strcat\n"
        "      -Dstrcmp=sssvnx_game_strcmp -Dstrcpy=sssvnx_game_strcpy\n"
        "      -Dstrncpy=sssvnx_game_strncpy)\n"
        "cflags=(-std=gnu17 -O0 -g -fsanitize=address,undefined\n"
        "        -fno-omit-frame-pointer -ffunction-sections -fdata-sections\n"
        "        -fno-strict-aliasing -fwrapv -fsigned-char -w)\n"
        "cxxflags=(-std=c++17 -O0 -g -fsanitize=address,undefined\n"
        "          -fno-omit-frame-pointer -ffunction-sections -fdata-sections -w)\n"
        "rm -rf obj && mkdir obj\n"
        "gcc \"${cflags[@]}\" \"${defs[@]}\" \"${inc[@]}\" -I\"$tests\" -include \"$compat/sssvnx_gbi_compat.h\" -c \"$tests/sheep_morph_producer.c\" -o obj/producer.o\n"
        "gcc \"${cflags[@]}\" \"${defs[@]}\" \"${inc[@]}\" -c \"$sheep\" -o obj/sheep.o\n"
        "gcc \"${cflags[@]}\" \"${defs[@]}\" \"${inc[@]}\" -c \"$mtx\" -o obj/mtx.o\n"
        "gcc \"${cflags[@]}\" -I\"$tests/fake_switch\" -I\"$compat\" -I\"$src\" -c \"$src/gfx_token.c\" -o obj/gfx_token.o\n"
        "gcc \"${cflags[@]}\" -I\"$src\" -c \"$src/run_state.c\" -o obj/run_state.o\n"
        "g++ \"${cxxflags[@]}\" -I\"$src\" -I\"$stage/include\" -I\"$lus/include\" -c \"$src/gfx_translate.cpp\" -o obj/gfx_translate.o\n"
        "g++ \"${cxxflags[@]}\" -I\"$src\" -I\"$tests\" -I\"$compat\" -I\"$stage/include\" -I\"$lus/include\" -c \"$tests/sheep_morph_host_test.cpp\" -o obj/test.o\n"
        "g++ -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie -Wl,--gc-sections obj/*.o -o \"$exe\" -lm\n"
        "set +e\n"
        "ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=0:print_stacktrace=0 \\\n"
        "    \"$exe\"\n"
        "rc=$?\n"
        "echo \"SSSVNX_SHEEP_TEST_RC=$rc\"\n"
        "exit 0\n",
        encoding="utf-8", newline="\n")

    try:
        run = subprocess.run(["wsl", "-e", "bash", wsl_path(build_sh)],
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             text=True, encoding="utf-8", errors="replace",
                             timeout=300)
        output = run.stdout
    except subprocess.TimeoutExpired as exc:
        raw = exc.stdout or ""
        if isinstance(raw, bytes):
            raw = raw.decode("utf-8", "replace")
        print(raw.rstrip())
        print("HOST_TEST_TIMEOUT: exceeded 300 s")
        return 1
    print(output.rstrip())
    if run.returncode != 0:
        return run.returncode
    rc_match = re.search(r"^SSSVNX_SHEEP_TEST_RC=(\d+)$", output, re.MULTILINE)
    result_match = re.search(
        r"^RESULT: (PASS|FAIL) checks=(\d+) failures=(\d+)$",
        output, re.MULTILINE)
    if rc_match is None or result_match is None:
        print("FAIL: missing test result marker")
        return 1
    test_rc = int(rc_match.group(1))
    verdict = result_match.group(1)
    checks = int(result_match.group(2))
    failures = int(result_match.group(3))
    sanitizer_output = ("runtime error:" in output or
                        "AddressSanitizer" in output)
    if args.legacy_producer:
        fail_lines = re.findall(r"^FAIL: .*$", output, re.MULTILINE)
        labels_ok = all(label in output for label in LEGACY_FAILURE_LABELS)
        if (test_rc == 1 and verdict == "FAIL" and
                checks == EXPECTED_CHECKS and
                failures == EXPECTED_LEGACY_FAILURES and
                len(fail_lines) == EXPECTED_LEGACY_FAILURES and
                labels_ok and
                LEGACY_DETAIL_RAW in output and
                LEGACY_DETAIL_TRANSLATED in output and
                not sanitizer_output):
            print("NEGATIVE_CONTROL: PASS failures=%d checks=%d" %
                  (failures, checks))
            return 0
        print("FAIL: legacy producer control did not report expected "
              "RESULT: FAIL checks=%d failures=%d with exact decoded "
              "coordinates/labels and no sanitizer output" %
              (EXPECTED_CHECKS, EXPECTED_LEGACY_FAILURES))
        return 1
    if (test_rc != 0 or verdict != "PASS" or checks != EXPECTED_CHECKS or
            failures != 0 or sanitizer_output):
        print("FAIL: regression did not report clean RESULT: PASS "
              "checks=%d failures=0%s" %
              (EXPECTED_CHECKS,
               " without sanitizer diagnostics" if sanitizer_output else ""))
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
