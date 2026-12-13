# Minimal CMake platform module for the Nintendo Switch (devkitA64).
#
# CMake needs a Platform/<system>.cmake for CMAKE_SYSTEM_NAME=NintendoSwitch.
# devkitPro ships one, but it also injects -ftls-model=local-exec into the link
# line, which the libnx 4.12 switch.ld rejects on a PIE link
# (".tls.align LMA overlaps .text"). This module states only the facts the
# project needs; the arch flags, specs line and NRO packaging live in
# switch/toolchain-nintendo-switch.cmake and switch/CMakeLists.txt.
#
# Position-independent code and the standard Switch libraries are set per
# target, not here: compiling with -fPIC and linking with switch.specs' -pie
# produces a .tls.align section that switch.ld cannot place.

set(NINTENDO_SWITCH TRUE)
set(CMAKE_EXECUTABLE_SUFFIX .elf)
