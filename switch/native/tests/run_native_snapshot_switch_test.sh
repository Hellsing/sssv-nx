#!/usr/bin/env bash
# Host-only adapter/status test for the diagnostic snapshot observer.
# Run in WSL/Linux from anywhere with this script's path and a fresh output dir.
set -euo pipefail
if [[ $# != 2 ]]; then
  printf '%s\n' 'Usage: bash run_native_snapshot_switch_test.sh /path/to/sssv-nx /path/to/a/new-output-directory' >&2
  exit 2
fi
root="$(cd -- "$1" && pwd -P)"
src="$root/switch/native/src"
tests="$root/switch/native/tests"
dest="$2"
mkdir -p -- "$(dirname -- "$dest")"
mkdir -- "$dest"
common=(-O1 -g -D__SWITCH__ -DSSSVNX_NATIVE_DIAGNOSTIC=1
        "-I$tests/fake_switch_include" "-I$src"
        -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all
        -fno-omit-frame-pointer)
gcc -std=c17 "${common[@]}" -c "$src/platform_diag_store.c" -o "$dest/store.o"
gcc -std=c17 "${common[@]}" -c "$src/platform_diag_store_switch.c" -o "$dest/backend.o"
g++ -std=c++17 "${common[@]}" -pthread \
    "$src/native_snapshot.cpp" "$src/native_snapshot_switch.cpp" \
    "$tests/native_snapshot_switch_test.cpp" "$dest/store.o" "$dest/backend.o" \
    -o "$dest/switch_test"
ASAN_OPTIONS=detect_leaks=0 "$dest/switch_test" | tee "$dest/result.txt"
