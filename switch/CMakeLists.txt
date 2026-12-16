cmake_minimum_required(VERSION 3.20)

project(SSSVRecompiledNX LANGUAGES C CXX)
enable_language(ASM)

# Platform identity. devkitPro's own platform module puts __SWITCH__ on the
# compile line; this project's minimal module does not, and the legacy targets
# added it per target. libultraship-nx gates its entire Switch port on it
# (gfx_deko3d, Fast3dWindow's deko3d backend selection, SwitchImpl), so state it
# once for the whole tree. Per-target definitions remain harmless duplicates.
add_compile_definitions(__SWITCH__)

if(NOT DEFINED DEVKITPRO)
    message(FATAL_ERROR "DEVKITPRO must point at the devkitPro root")
endif()

set(CMAKE_C_STANDARD 17)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(NX_ROOT "${DEVKITPRO}/libnx")
set(NX_PORTLIBS "${DEVKITPRO}/portlibs/switch")
set(SSSVNX_ARCH_FLAGS -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE)

# M03-T02 only: a libnx application with a stub entrypoint. Runtime and renderer
# sources are added by later tasks; this target proves the cross-compile and NRO
# packaging path under CMake.
add_executable(sssvnx-stub source/stub_main.c)

target_compile_definitions(sssvnx-stub PRIVATE
    __SWITCH__
    SSSVNX_BUILD_ID="m03-stub"
)

target_compile_options(sssvnx-stub PRIVATE
    ${SSSVNX_ARCH_FLAGS}
    -O2 -g -Wall
    -ffunction-sections -fdata-sections
)

target_include_directories(sssvnx-stub PRIVATE
    "${NX_ROOT}/include"
    "${NX_PORTLIBS}/include"
)

target_link_options(sssvnx-stub PRIVATE
    ${SSSVNX_ARCH_FLAGS}
    -specs=${NX_ROOT}/switch.specs
    -Wl,-Map=${CMAKE_BINARY_DIR}/sssvnx-stub.map
)

target_link_directories(sssvnx-stub PRIVATE
    "${NX_ROOT}/lib"
    "${NX_PORTLIBS}/lib"
)

target_link_libraries(sssvnx-stub PRIVATE nx)

# -----------------------------------------------------------------------------
# M03-T03: runtime libraries for aarch64.
# Source lists mirror upstream CMakeLists files; host-only tools and LiveRecomp
# (sljit) are deliberately not built. Mod support is compiled but its final
# link is decided at T06.
#
# ADR 0004: these are LEGACY (Recompile) dependencies. The native source route
# must configure and build without the N64ModernRuntime checkout.
# -----------------------------------------------------------------------------
option(SSSVNX_BUILD_GAME "Build the legacy Recompile game application (frozen reference)" OFF)

if(SSSVNX_BUILD_GAME)
set(SSSVNX_N64_RUNTIME "${CMAKE_CURRENT_SOURCE_DIR}/../../SSSV-upstream/lib/N64ModernRuntime" CACHE PATH "Pinned N64ModernRuntime checkout")
if(NOT EXISTS "${SSSVNX_N64_RUNTIME}/ultramodern")
    message(FATAL_ERROR "SSSVNX_N64_RUNTIME does not point at N64ModernRuntime: ${SSSVNX_N64_RUNTIME}")
endif()

set(SSSVNX_ULTRA_SRC
    "${SSSVNX_N64_RUNTIME}/ultramodern/src/audio.cpp"
    "${SSSVNX_N64_RUNTIME}/ultramodern/src/error_handling.cpp"
    "${SSSVNX_N64_RUNTIME}/ultramodern/src/events.cpp"
    "${SSSVNX_N64_RUNTIME}/ultramodern/src/extensions.cpp"
    "${SSSVNX_N64_RUNTIME}/ultramodern/src/input.cpp"
    "${SSSVNX_N64_RUNTIME}/ultramodern/src/mesgqueue.cpp"
    "${SSSVNX_N64_RUNTIME}/ultramodern/src/misc_ultra.cpp"
    "${SSSVNX_N64_RUNTIME}/ultramodern/src/renderer_context.cpp"
    "${SSSVNX_N64_RUNTIME}/ultramodern/src/rsp.cpp"
    "${SSSVNX_N64_RUNTIME}/ultramodern/src/scheduling.cpp"
    "${SSSVNX_N64_RUNTIME}/ultramodern/src/task_win32.cpp"
    "${SSSVNX_N64_RUNTIME}/ultramodern/src/threadqueue.cpp"
    "${SSSVNX_N64_RUNTIME}/ultramodern/src/threads.cpp"
    "${SSSVNX_N64_RUNTIME}/ultramodern/src/timer.cpp"
    "${SSSVNX_N64_RUNTIME}/ultramodern/src/ultrainit.cpp"
)

add_library(sssvnx_ultramodern STATIC ${SSSVNX_ULTRA_SRC})
set_target_properties(sssvnx_ultramodern PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_include_directories(sssvnx_ultramodern PUBLIC
    "${SSSVNX_N64_RUNTIME}/ultramodern/include"
    "${SSSVNX_N64_RUNTIME}/thirdparty"
    "${SSSVNX_N64_RUNTIME}/thirdparty/concurrentqueue"
    "${SSSVNX_N64_RUNTIME}/thirdparty/sse2neon"
)
target_compile_definitions(sssvnx_ultramodern PRIVATE __SWITCH__ _GNU_SOURCE)
target_compile_options(sssvnx_ultramodern PRIVATE ${SSSVNX_ARCH_FLAGS} -O2 -g -Wno-unused-parameter)

set(SSSVNX_LIBRECOMP_SRC
    "${SSSVNX_N64_RUNTIME}/librecomp/src/ai.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/cont.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/config_option.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/config.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/dp.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/eep.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/euc-jp.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/extensions.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/files.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/flash.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/heap.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/math_routines.cpp"
    # Mod loading and the live recompiler are excluded from the MVP: they need
    # dlopen/mman/JIT, which Horizon homebrew does not provide here. T06 supplies
    # the small mod API surface referenced by config.cpp/recomp.cpp.
    "${SSSVNX_N64_RUNTIME}/librecomp/src/overlays.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/pak.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/patcher.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/pi.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/print.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/recomp.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/rsp.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/sp.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/ultra_stubs.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/ultra_translation.cpp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src/vi.cpp"
    "${SSSVNX_N64_RUNTIME}/thirdparty/o1heap/o1heap/o1heap.c"
    "${SSSVNX_N64_RUNTIME}/thirdparty/xxHash/xxhash.c"
    "${SSSVNX_N64_RUNTIME}/thirdparty/miniz/miniz.c"
    "${SSSVNX_N64_RUNTIME}/thirdparty/miniz/miniz_tdef.c"
    "${SSSVNX_N64_RUNTIME}/thirdparty/miniz/miniz_tinfl.c"
    "${SSSVNX_N64_RUNTIME}/thirdparty/miniz/miniz_zip.c"
    # Project-owned Horizon RDRAM backing store (T06a). recomp::start takes its
    # __SWITCH__ branch and calls these functions instead of mmap/mprotect.
    "${CMAKE_CURRENT_SOURCE_DIR}/source/nx_rdram.cpp"
)

# miniz's upstream build generates this with GenerateExportHeader.
set(SSSVNX_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${SSSVNX_GENERATED_DIR}")
file(WRITE "${SSSVNX_GENERATED_DIR}/miniz_export.h" "#ifndef MINIZ_EXPORT\n#define MINIZ_EXPORT\n#endif\n")

add_library(sssvnx_librecomp STATIC ${SSSVNX_LIBRECOMP_SRC})
set_target_properties(sssvnx_librecomp PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_include_directories(sssvnx_librecomp PUBLIC
    "${SSSVNX_N64_RUNTIME}/librecomp/include"
    "${SSSVNX_N64_RUNTIME}/librecomp/include/librecomp"
    "${SSSVNX_N64_RUNTIME}/librecomp/src"
    "${SSSVNX_N64_RUNTIME}/ultramodern/include"
    "${SSSVNX_N64_RUNTIME}/thirdparty"
    "${SSSVNX_N64_RUNTIME}/thirdparty/concurrentqueue"
    "${SSSVNX_N64_RUNTIME}/thirdparty/o1heap"
    "${SSSVNX_N64_RUNTIME}/thirdparty/miniz"
    "${SSSVNX_GENERATED_DIR}"
    "${SSSVNX_N64_RUNTIME}/N64Recomp/include"
    "${SSSVNX_N64_RUNTIME}/N64Recomp/lib/sljit/sljit_src"
    "${SSSVNX_N64_RUNTIME}/N64Recomp/lib/rabbitizer/include"
    "${SSSVNX_N64_RUNTIME}/N64Recomp/lib/rabbitizer/cplusplus/include"
    "${SSSVNX_N64_RUNTIME}/N64Recomp/lib/fmt/include"
    "${SSSVNX_N64_RUNTIME}/N64Recomp/lib/tomlplusplus/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/compat"
    "${DEVKITPRO}/libnx/include"
    "${DEVKITPRO}/portlibs/switch/include"
)
target_compile_definitions(sssvnx_librecomp PRIVATE __SWITCH__ _GNU_SOURCE)
target_compile_options(sssvnx_librecomp PRIVATE ${SSSVNX_ARCH_FLAGS} -O2 -g -Wno-unused-parameter)
target_link_libraries(sssvnx_librecomp PUBLIC sssvnx_ultramodern)
endif()  # SSSVNX_BUILD_GAME (legacy N64ModernRuntime)

if(NOT NX_NACPTOOL_EXE)
    find_program(NX_NACPTOOL_EXE NAMES nacptool HINTS "${DEVKITPRO}/tools/bin" NO_CMAKE_FIND_ROOT_PATH)
endif()
if(NOT NX_ELF2NRO_EXE)
    find_program(NX_ELF2NRO_EXE NAMES elf2nro HINTS "${DEVKITPRO}/tools/bin" NO_CMAKE_FIND_ROOT_PATH)
endif()
if(NOT NX_NACPTOOL_EXE OR NOT NX_ELF2NRO_EXE)
    message(FATAL_ERROR "devkitPro NRO tools not found under ${DEVKITPRO}/tools/bin")
endif()

set(SSSVNX_NACP "${CMAKE_BINARY_DIR}/sssvnx-stub.nacp")
add_custom_command(TARGET sssvnx-stub POST_BUILD
    COMMAND "${NX_NACPTOOL_EXE}" --create "sssv-nx" "Hellsing" "0.3.0-m03" "${SSSVNX_NACP}"
    COMMAND "${NX_ELF2NRO_EXE}" "$<TARGET_FILE:sssvnx-stub>" "${CMAKE_BINARY_DIR}/sssvnx-stub.nro"
            "--nacp=${SSSVNX_NACP}"
            "--icon=${CMAKE_CURRENT_SOURCE_DIR}/../assets/logo/sssv-nx-icon.jpg"
    BYPRODUCTS "${CMAKE_BINARY_DIR}/sssvnx-stub.nro" "${SSSVNX_NACP}"
    COMMENT "Creating sssv-nx control stub NRO"
    VERBATIM
)

# -----------------------------------------------------------------------------
# M03-T06: native SSSV application (local experimental artifact).
# Enabled explicitly because it needs the staged RT64 tree, NVK SDK and the
# locally generated game code. This is the LEGACY Recompile route; ADR 0004
# makes the native source route the regular path. The option is declared above
# so the legacy dependency block can be skipped cleanly.
# -----------------------------------------------------------------------------

# -----------------------------------------------------------------------------
# ADR 0004 / D-73: the native source route is the regular game path. It
# compiles the pinned mkst/sssv C for AArch64 Horizon OS and hosts it on
# libultraship-nx. The default is ON; the legacy target above stays available
# for reproducing the frozen Recompile evidence.
# -----------------------------------------------------------------------------
option(SSSVNX_BUILD_NATIVE "Build the native source route (production path)" ON)

if(SSSVNX_BUILD_NATIVE)
    add_subdirectory(native)
endif()

if(SSSVNX_BUILD_GAME)
    add_subdirectory(game)
endif()
