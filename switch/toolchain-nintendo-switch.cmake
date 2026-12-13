# Project toolchain for the Nintendo Switch (devkitA64), NintendoSwitch flavor.
#
# Why this exists next to switch/toolchain.cmake:
#   * switch/toolchain.cmake declares CMAKE_SYSTEM_NAME "Generic". That is
#     enough for the Recompile target, but libultraship-nx and its dependencies
#     gate platform code on `CMAKE_SYSTEM_NAME STREQUAL "NintendoSwitch"`.
#   * devkitPro's own cmake/Switch.cmake hard-fails when
#     aarch64-none-elf-pkg-config is missing (it is not installed on this host).
#     Its platform module also injects -ftls-model=local-exec into the link
#     line, which switch.ld rejects on a PIE link (".tls.align LMA overlaps
#     .text"), so switch/cmake/Platform/NintendoSwitch.cmake supplies the
#     platform facts instead.
#
# This file states the compilers directly. No package manager, pkg-config,
# MSYS2 or shell is needed.
#
# Usage:
#   cmake -S switch -B out/native/build -G Ninja \
#     -DCMAKE_TOOLCHAIN_FILE=switch/toolchain-nintendo-switch.cmake

set(CMAKE_SYSTEM_NAME NintendoSwitch)
set(CMAKE_SYSTEM_VERSION 1)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

if(NOT DEFINED ENV{DEVKITPRO})
    message(FATAL_ERROR "DEVKITPRO is not set (expected C:/devkitPro)")
endif()
set(DEVKITPRO "$ENV{DEVKITPRO}")
# CMake writes compiler paths into a .cmake file; Windows backslashes there are
# read back as escapes (''\d'' in C:\devkitPro), so normalize once.
file(TO_CMAKE_PATH "${DEVKITPRO}" DEVKITPRO)
set(SSSVNX_DKP_BIN "${DEVKITPRO}/devkitA64/bin")

# Our minimal platform module: keeps NintendoSwitch identity, avoids the
# devkitPro TLS link flag that breaks libnx 4.12 PIE links.
set(CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")
set(NX_ROOT "${DEVKITPRO}/libnx")

set(CMAKE_C_COMPILER   "${SSSVNX_DKP_BIN}/aarch64-none-elf-gcc.exe")
set(CMAKE_CXX_COMPILER "${SSSVNX_DKP_BIN}/aarch64-none-elf-g++.exe")
set(CMAKE_ASM_COMPILER "${SSSVNX_DKP_BIN}/aarch64-none-elf-gcc.exe")
set(CMAKE_AR           "${SSSVNX_DKP_BIN}/aarch64-none-elf-gcc-ar.exe")
set(CMAKE_RANLIB       "${SSSVNX_DKP_BIN}/aarch64-none-elf-gcc-ranlib.exe")
set(CMAKE_NM           "${SSSVNX_DKP_BIN}/aarch64-none-elf-nm.exe")
set(CMAKE_OBJCOPY      "${SSSVNX_DKP_BIN}/aarch64-none-elf-objcopy.exe")
set(CMAKE_OBJDUMP      "${SSSVNX_DKP_BIN}/aarch64-none-elf-objdump.exe")
set(CMAKE_STRIP        "${SSSVNX_DKP_BIN}/aarch64-none-elf-strip.exe")
set(CMAKE_LINKER       "${SSSVNX_DKP_BIN}/aarch64-none-elf-ld.exe")

set(SSSVNX_TARGET_FLAGS "-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft")

set(SSSVNX_NEWLIB_FLAGS "-D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE")
set(CMAKE_C_FLAGS_INIT   "${SSSVNX_TARGET_FLAGS} ${SSSVNX_NEWLIB_FLAGS} -fPIE -ffunction-sections -fdata-sections")
set(CMAKE_CXX_FLAGS_INIT "${SSSVNX_TARGET_FLAGS} ${SSSVNX_NEWLIB_FLAGS} -fPIE -ffunction-sections -fdata-sections")
set(CMAKE_ASM_FLAGS_INIT "${SSSVNX_TARGET_FLAGS} -fPIE")
# NOTE: no CMAKE_EXE_LINKER_FLAGS_INIT here. Every executable target in this
# tree adds -specs=${NX_ROOT}/switch.specs itself. Passing -specs twice makes
# the linker read the specs file twice, which duplicates the link script and
# produces ".tls.align LMA overlaps .text".

set(CMAKE_FIND_ROOT_PATH
    "${DEVKITPRO}/devkitA64"
    "${DEVKITPRO}/libnx"
    "${DEVKITPRO}/portlibs/switch"
)
# devkitPro portlibs install their config packages under
# <prefix>/lib/cmake/<name>; config-mode find_package needs the prefix itself.
set(CMAKE_PREFIX_PATH
    "${DEVKITPRO}/portlibs/switch"
    "${DEVKITPRO}/libnx"
    ${CMAKE_PREFIX_PATH}
)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(CMAKE_FIND_PACKAGE_PREFER_CONFIG TRUE)
