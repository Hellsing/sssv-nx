# Project toolchain for the Nintendo Switch (devkitA64).
#
# devkitPro's Switch.cmake hard-fails on CMAKE_HOST_WIN32 and requires
# switch-pkg-config, which is not installed. This file states the same
# compilers directly, so the build works from a native Windows CMake without
# MSYS2 and without hidden package dependencies.
#
# Usage:
#   cmake -S switch -B out/m03/build -G Ninja \
#     -DCMAKE_TOOLCHAIN_FILE=switch/toolchain.cmake

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

if(NOT DEFINED ENV{DEVKITPRO})
    message(FATAL_ERROR "DEVKITPRO is not set (expected C:/devkitPro)")
endif()
set(DEVKITPRO "$ENV{DEVKITPRO}")
set(SSSVNX_DKP_BIN "${DEVKITPRO}/devkitA64/bin")

set(CMAKE_C_COMPILER   "${SSSVNX_DKP_BIN}/aarch64-none-elf-gcc.exe")
set(CMAKE_CXX_COMPILER "${SSSVNX_DKP_BIN}/aarch64-none-elf-g++.exe")
set(CMAKE_ASM_COMPILER "${SSSVNX_DKP_BIN}/aarch64-none-elf-gcc.exe")
set(CMAKE_AR           "${SSSVNX_DKP_BIN}/aarch64-none-elf-gcc-ar.exe")
set(CMAKE_RANLIB       "${SSSVNX_DKP_BIN}/aarch64-none-elf-gcc-ranlib.exe")
set(CMAKE_NM           "${SSSVNX_DKP_BIN}/aarch64-none-elf-nm.exe")
set(CMAKE_OBJCOPY      "${SSSVNX_DKP_BIN}/aarch64-none-elf-objcopy.exe")
set(CMAKE_OBJDUMP      "${SSSVNX_DKP_BIN}/aarch64-none-elf-objdump.exe")
set(CMAKE_STRIP        "${SSSVNX_DKP_BIN}/aarch64-none-elf-strip.exe")

set(CMAKE_FIND_ROOT_PATH
    "${DEVKITPRO}/devkitA64"
    "${DEVKITPRO}/libnx"
    "${DEVKITPRO}/portlibs/switch"
)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
