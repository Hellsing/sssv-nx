cmake_minimum_required(VERSION 3.24)

# =============================================================================
# SSSV native source route (production route since ADR 0004 / D-73)
#
# This target compiles the original game C from the pinned mkst/sssv checkout
# for AArch64 Horizon OS and hosts it on MintCarasique/libultraship-nx.
#
# What is deliberately NOT here:
#   * no generated Recompile game code, no RecompiledFuncs, no patches.bin
#   * no N64ModernRuntime / librecomp / ultramodern
#   * no RT64, plume, NVK or Vulkan
#   * no MIPS libultra_rom.a
# tools/audit_link.py enforces those absences on the linked map.
#
# The pinned checkouts are out-of-tree. Game source and ROM-derived extracted
# data never enter this repository.
# =============================================================================

include("${CMAKE_CURRENT_LIST_DIR}/pins.cmake")

find_package(Python3 COMPONENTS Interpreter REQUIRED)

set(SSSVNX_SSSV_SRC "${CMAKE_CURRENT_LIST_DIR}/../../../sssv-native/sssv" CACHE PATH
    "Pinned mkst/sssv checkout (out-of-tree)")
set(SSSVNX_LIBULTRASHIP_SRC "${CMAKE_CURRENT_LIST_DIR}/../../../sssv-native/libultraship-nx" CACHE PATH
    "Pinned MintCarasique/libultraship-nx checkout (out-of-tree)")

set(SSSVNX_NATIVE_LUS ON CACHE BOOL
    "Host the native route on libultraship-nx (Context, Fast3D/deko3d, ControlDeck, audio, config, ImGui)")
set(SSSVNX_NATIVE_LINK_GAME OFF CACHE BOOL
    "Link the game objects into the executable. Requires the address model and the extracted data pipeline (N04)")
set(SSSVNX_NATIVE_BUILD_ADDRESS_MODEL_PROBE OFF CACHE BOOL
    "Also build the two address-model files that still assume 32-bit pointer-in-int storage (expected to fail)")

sssvnx_verify_git_pin("SSSVNX_SSSV" "${SSSVNX_SSSV_SRC}" "${SSSVNX_SSSV_PIN}")
if(SSSVNX_NATIVE_LUS)
    sssvnx_verify_git_pin("SSSVNX_LIBULTRASHIP" "${SSSVNX_LIBULTRASHIP_SRC}" "${SSSVNX_LUS_PIN}")
endif()

# -----------------------------------------------------------------------------
# Game source set
#
# 785 C files: 637 are generated data segments (they include ROM-derived
# .inc.c files produced by the decomp's asset pipeline and are being wired in
# N04), 2 are the AL audio library consumers (audio work item), 146 are game
# code. 144 of the 146 compile today; the two exceptions store pointers in s32
# fields and are tracked as the address-model probe.
# -----------------------------------------------------------------------------
file(GLOB_RECURSE SSSVNX_SSSV_ALL_SOURCES CONFIGURE_DEPENDS
    "${SSSVNX_SSSV_SRC}/src.us/*.c")

set(SSSVNX_SSSV_AUDIO_SOURCES
    "${SSSVNX_SSSV_SRC}/src.us/core/audiomgr.c"
    "${SSSVNX_SSSV_SRC}/src.us/libultra/audio/csplayer.c"
)
set(SSSVNX_SSSV_ADDRESS_MODEL_SOURCES
    "${SSSVNX_SSSV_SRC}/src.us/overlay1_6384F0.c"
    "${SSSVNX_SSSV_SRC}/src.us/overlay2_78E970.c"
)
set(SSSVNX_SSSV_DATA_SOURCES "")
foreach(src IN LISTS SSSVNX_SSSV_ALL_SOURCES)
    if(src MATCHES "/src\\.us/data/")
        list(APPEND SSSVNX_SSSV_DATA_SOURCES "${src}")
    endif()
endforeach()
list(REMOVE_ITEM SSSVNX_SSSV_ALL_SOURCES ${SSSVNX_SSSV_DATA_SOURCES})
list(REMOVE_ITEM SSSVNX_SSSV_ALL_SOURCES ${SSSVNX_SSSV_AUDIO_SOURCES})
list(REMOVE_ITEM SSSVNX_SSSV_ALL_SOURCES ${SSSVNX_SSSV_ADDRESS_MODEL_SOURCES})

list(LENGTH SSSVNX_SSSV_ALL_SOURCES SSSVNX_SSSV_CODE_COUNT)
list(LENGTH SSSVNX_SSSV_DATA_SOURCES SSSVNX_SSSV_DATA_COUNT)
message(STATUS "SSSV native: ${SSSVNX_SSSV_CODE_COUNT} game code files, "
               "${SSSVNX_SSSV_DATA_COUNT} generated data files (deferred to N04), "
               "2 audio files (deferred), 2 address-model files (probe)")

set(SSSVNX_NATIVE_COMPAT_INCLUDE "${CMAKE_CURRENT_LIST_DIR}/compat")

set(SSSVNX_GAME_DEFINES
    __SWITCH__
    _LANGUAGE_C
    _FINALROM
    F3DEX_GBI
    WIN32
    SSSV
    NDEBUG
    VERSION_US
    NON_MATCHING
    AVOID_UB
)

set(SSSVNX_GAME_INCLUDES
    "${SSSVNX_NATIVE_COMPAT_INCLUDE}"
    "${SSSVNX_SSSV_SRC}"
    "${SSSVNX_SSSV_SRC}/include"
    "${SSSVNX_SSSV_SRC}/include/2.0I"
    "${SSSVNX_SSSV_SRC}/src.us"
    "${SSSVNX_SSSV_SRC}/src.us/libultra/audio"
)

# The decomp targets IDO 5.3; GCC 16 promotes several historical type mismatches
# to errors. They are pre-existing in the matching decomp and are demoted, not
# hidden: -Wall output stays visible in the build log.
set(SSSVNX_GAME_OPTIONS
    -O2 -g
    -fno-strict-aliasing
    -fwrapv
    -fsigned-char
    -Wno-error=incompatible-pointer-types
    -Wno-error=int-conversion
    -Wno-error=implicit-function-declaration
    -Wno-error=implicit-int
    -Wno-unused-parameter
    -Wall
)

function(sssvnx_configure_game_target target)
    target_include_directories(${target} PRIVATE ${SSSVNX_GAME_INCLUDES})
    target_compile_definitions(${target} PRIVATE ${SSSVNX_GAME_DEFINES})
    target_compile_options(${target} PRIVATE ${SSSVNX_GAME_OPTIONS})
    set_target_properties(${target} PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
endfunction()

add_library(sssvnx_game STATIC ${SSSVNX_SSSV_ALL_SOURCES})
sssvnx_configure_game_target(sssvnx_game)

if(SSSVNX_NATIVE_BUILD_ADDRESS_MODEL_PROBE)
    add_library(sssvnx_game_address_model OBJECT ${SSSVNX_SSSV_ADDRESS_MODEL_SOURCES})
    sssvnx_configure_game_target(sssvnx_game_address_model)
    message(WARNING
        "SSSVNX_NATIVE_BUILD_ADDRESS_MODEL_PROBE=ON: this target is expected to fail. "
        "overlay1_6384F0.c and overlay2_78E970.c store pointers in s32 fields; the "
        "correct fix is the N04 address model, not a cast.")
endif()

# -----------------------------------------------------------------------------
# Native executable
# -----------------------------------------------------------------------------
add_library(sssvnx_libultra_compat STATIC src/libultra_compat.c)
sssvnx_configure_game_target(sssvnx_libultra_compat)
# libultra_compat.c needs the game's SDK headers for exact ABI types, but not
# the IDO libc headers (2.0I ships its own stdarg.h/stdlib.h/string.h, which
# would shadow newlib's and break <stdio.h>). The SDK dirs are searched after
# the system headers; our fixed-width PR/ultratypes.h still wins because compat/
# is a normal -I before them.
target_include_directories(sssvnx_libultra_compat PRIVATE
    src
    "${DEVKITPRO}/libnx/include"
    "${DEVKITPRO}/portlibs/switch/include"
)

# The game SDK dir ships its own stdarg.h (IDO macro form). It must be searched
# after newlib so <stdio.h> can see __gnuc_va_list.
target_compile_options(sssvnx_libultra_compat PRIVATE
    -idirafter "${SSSVNX_SSSV_SRC}/include/2.0I"
    -idirafter "${SSSVNX_SSSV_SRC}/include"
)
target_link_libraries(sssvnx_libultra_compat PUBLIC nx)

add_executable(sssvnx-native
    src/native_main.cpp
    src/platform_switch.c
)

target_include_directories(sssvnx-native PRIVATE
    src
    "${DEVKITPRO}/libnx/include"
    "${DEVKITPRO}/portlibs/switch/include"
)
target_compile_definitions(sssvnx-native PRIVATE __SWITCH__)
target_compile_options(sssvnx-native PRIVATE -O2 -g -Wall)
target_link_directories(sssvnx-native PRIVATE
    "${DEVKITPRO}/libnx/lib"
    "${DEVKITPRO}/portlibs/switch/lib"
)
target_link_options(sssvnx-native PRIVATE
    -specs=${DEVKITPRO}/libnx/switch.specs
    -Wl,-Map=${CMAKE_BINARY_DIR}/sssvnx-native.map
)
target_link_libraries(sssvnx-native PRIVATE nx)
target_link_libraries(sssvnx-native PRIVATE sssvnx_libultra_compat)

if(SSSVNX_NATIVE_LUS)
    if(NOT EXISTS "${SSSVNX_LIBULTRASHIP_SRC}/CMakeLists.txt")
        message(FATAL_ERROR "SSSVNX_LIBULTRASHIP_SRC is not a libultraship checkout: ${SSSVNX_LIBULTRASHIP_SRC}")
    endif()
    # Fast3D backend selection, ControlDeck, config/CVars, audio, ImGui and the
    # DKSH cache are libultraship's. Scripting/MPQ stay off; they need
    # TCC/StormLib and dlopen-style loading the port does not use.
    set(ENABLE_SCRIPTING OFF CACHE BOOL "" FORCE)
    set(INCLUDE_MPQ_SUPPORT OFF CACHE BOOL "" FORCE)
    # libzip (fetched by libultraship) uses memcpy_s unconditionally; newlib on
    # Horizon has no Annex K. Force-include the bounds-checked shim for the
    # whole dependency tree created below.
    # Cross-compiled check_function_exists passes any implicitly-declared
    # symbol because the try-compile links nothing. clonefile is macOS-only.
    set(HAVE_CLONEFILE 0 CACHE INTERNAL "clonefile is not available on Horizon" FORCE)
    set(HAVE_FICLONERANGE 0 CACHE INTERNAL "FICLONERANGE is not available on Horizon" FORCE)
    add_compile_options(-include "${CMAKE_CURRENT_LIST_DIR}/compat/annex_k.h")
    add_subdirectory("${SSSVNX_LIBULTRASHIP_SRC}" lus EXCLUDE_FROM_ALL)
    target_sources(sssvnx-native PRIVATE src/lus_platform.cpp)
    target_compile_definitions(sssvnx-native PRIVATE SSSVNX_WITH_LIBULTRASHIP=1)
    target_link_libraries(sssvnx-native PRIVATE libultraship)
    # libultraship also defines osVirtualToPhysical (os_vm.cpp) with a 64-bit
    # return. The game's SDK header types it u32, and the project wrapper must
    # stay the fail-closed implementation. Rename libultraship's copy so exactly
    # one strong symbol exists at link time.
    target_compile_definitions(libultraship PRIVATE osVirtualToPhysical=lus_osVirtualToPhysical)
endif()

if(SSSVNX_NATIVE_LINK_GAME)
    target_link_libraries(sssvnx-native PRIVATE sssvnx_game)
    set(SSSVNX_AUDIT_PHASE native)
else()
    set(SSSVNX_AUDIT_PHASE platform)
endif()

add_custom_command(TARGET sssvnx-native POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E env "PYTHONIOENCODING=utf-8"
            "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/tools/audit_link.py"
            --map "${CMAKE_BINARY_DIR}/sssvnx-native.map"
            --phase "${SSSVNX_AUDIT_PHASE}"
            --with-lus "$<IF:$<BOOL:${SSSVNX_NATIVE_LUS}>,1,0>"
    COMMENT "Auditing native link map (${SSSVNX_AUDIT_PHASE})"
    VERBATIM
)

# NRO packaging (devkitPro tools, same scheme as the legacy target).
if(NOT NX_NACPTOOL_EXE)
    find_program(NX_NACPTOOL_EXE NAMES nacptool HINTS "${DEVKITPRO}/tools/bin" NO_CMAKE_FIND_ROOT_PATH)
endif()
if(NOT NX_ELF2NRO_EXE)
    find_program(NX_ELF2NRO_EXE NAMES elf2nro HINTS "${DEVKITPRO}/tools/bin" NO_CMAKE_FIND_ROOT_PATH)
endif()
if(NOT NX_NACPTOOL_EXE OR NOT NX_ELF2NRO_EXE)
    message(FATAL_ERROR "devkitPro NRO tools not found under ${DEVKITPRO}/tools/bin")
endif()

set(SSSVNX_NATIVE_NACP "${CMAKE_BINARY_DIR}/sssvnx-native.nacp")
add_custom_command(TARGET sssvnx-native POST_BUILD
    COMMAND "${NX_NACPTOOL_EXE}" --create
            "SSSV-NX (native source route)"
            "SSSV-NX"
            "0.1.0-m04a"
            "${SSSVNX_NATIVE_NACP}"
    COMMAND "${NX_ELF2NRO_EXE}" "$<TARGET_FILE:sssvnx-native>"
            "${CMAKE_BINARY_DIR}/sssvnx-native.nro"
            "--nacp=${SSSVNX_NATIVE_NACP}"
    BYPRODUCTS "${CMAKE_BINARY_DIR}/sssvnx-native.nro" "${SSSVNX_NATIVE_NACP}"
    COMMENT "Creating SSSV-NX native NRO"
    VERBATIM
)
