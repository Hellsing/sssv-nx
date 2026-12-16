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
option(SSSVNX_NATIVE_OVERLAY2_LINKED
    "Link the gameplay overlay 2 entry (blocked on the overlay data closure)" OFF)
set(SSSVNX_OVERLAY2_DATA_GROUPS "all" CACHE STRING
    "Overlay-2 data batches to generate (all or a comma-separated subset)")
set(SSSVNX_STAGE_GAME_SOURCES ON CACHE BOOL
    "Stage the pinned game source (tokens, address-model fixes) into a build-owned tree")
set(SSSVNX_GAME_STAGE_DIR "${CMAKE_CURRENT_LIST_DIR}/../../out/native/staged/sssv"
    CACHE PATH "Build-owned staged game source tree")
option(SSSVNX_NATIVE_DIAGNOSTIC
    "Build the separately identified N08 startup-diagnostic artifact" OFF)
option(SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC
    "Diagnostic-only strong __appInit() early boot-stage observer (/switch/sssv-game/native-boot.log)" OFF)
if(SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC AND NOT SSSVNX_NATIVE_DIAGNOSTIC)
    message(FATAL_ERROR
        "SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC=ON requires SSSVNX_NATIVE_DIAGNOSTIC=ON")
endif()
set(SSSVNX_NATIVE_BUILD_ID "" CACHE STRING
    "Explicit native build ID override; empty selects the diagnostic-aware default")
if(SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC)
    set(_sssvnx_default_build_id "m04a-bootdiag-20261214")
elseif(SSSVNX_NATIVE_DIAGNOSTIC)
    set(_sssvnx_default_build_id "m04a-diag-20261214")
else()
    set(_sssvnx_default_build_id "m04a-native-bringup")
endif()
if(SSSVNX_NATIVE_BUILD_ID STREQUAL "")
    set(SSSVNX_NATIVE_EFFECTIVE_BUILD_ID "${_sssvnx_default_build_id}")
else()
    set(SSSVNX_NATIVE_EFFECTIVE_BUILD_ID "${SSSVNX_NATIVE_BUILD_ID}")
endif()
string(LENGTH "${SSSVNX_NATIVE_EFFECTIVE_BUILD_ID}" _sssvnx_build_id_len)
if(NOT "${SSSVNX_NATIVE_EFFECTIVE_BUILD_ID}" MATCHES "^[A-Za-z0-9._-]+$"
   OR _sssvnx_build_id_len GREATER 64)
    message(FATAL_ERROR
        "SSSVNX_NATIVE_BUILD_ID must match [A-Za-z0-9._-]{1,64}; got '${SSSVNX_NATIVE_EFFECTIVE_BUILD_ID}'")
endif()
foreach(_sssvnx_pin_var IN ITEMS SSSVNX_SSSV_PIN SSSVNX_LUS_PIN)
    string(LENGTH "${${_sssvnx_pin_var}}" _sssvnx_pin_len)
    if(NOT "${${_sssvnx_pin_var}}" MATCHES "^[0-9a-fA-F]+$" OR NOT _sssvnx_pin_len EQUAL 40)
        message(FATAL_ERROR "${_sssvnx_pin_var} must be a 40-hex git revision; got '${${_sssvnx_pin_var}}'")
    endif()
endforeach()
message(STATUS "SSSV native: build_id=${SSSVNX_NATIVE_EFFECTIVE_BUILD_ID} diagnostic=${SSSVNX_NATIVE_DIAGNOSTIC} early_boot_diagnostic=${SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC}")

sssvnx_verify_git_pin("SSSVNX_SSSV" "${SSSVNX_SSSV_SRC}" "${SSSVNX_SSSV_PIN}")
if(SSSVNX_NATIVE_LUS)
    sssvnx_verify_git_pin("SSSVNX_LIBULTRASHIP" "${SSSVNX_LIBULTRASHIP_SRC}" "${SSSVNX_LUS_PIN}")
endif()

# -----------------------------------------------------------------------------
# N04/N05 source staging
#
# The 579 data segments that embed (u32)&symbol in static Gfx initializers are
# transformed to their original 32-bit N64 tokens in a build-owned copy. The
# same script applies the two address-model sites, the full-width
# submit_graphics_task data_ptr, the sound identity, and the native segment
# buffer aliases. The pinned checkout is never modified.
# -----------------------------------------------------------------------------
if(SSSVNX_STAGE_GAME_SOURCES)
    set(_sssvnx_stage_game_args
        --sssv "${SSSVNX_SSSV_SRC}"
        --stage "${SSSVNX_GAME_STAGE_DIR}"
        --pin "${SSSVNX_SSSV_PIN}"
        --repo "${CMAKE_CURRENT_LIST_DIR}/../..")
    if(SSSVNX_NATIVE_OVERLAY2_LINKED)
        list(APPEND _sssvnx_stage_game_args --overlay2-linked
            --overlay2-groups "${SSSVNX_OVERLAY2_DATA_GROUPS}")
    endif()
    if(SSSVNX_NATIVE_DIAGNOSTIC)
        list(APPEND _sssvnx_stage_game_args --diagnostic)
    endif()
    execute_process(
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/tools/stage_game_sources.py"
                ${_sssvnx_stage_game_args}
        RESULT_VARIABLE _sssvnx_stage_rc
        OUTPUT_VARIABLE _sssvnx_stage_out
        ERROR_VARIABLE _sssvnx_stage_err
    )
    if(NOT _sssvnx_stage_rc EQUAL 0)
        message(FATAL_ERROR "game source staging failed (rc=${_sssvnx_stage_rc}):\n"
            "${_sssvnx_stage_out}\n${_sssvnx_stage_err}")
    endif()
    string(STRIP "${_sssvnx_stage_out}" _sssvnx_stage_out)
    message(STATUS "${_sssvnx_stage_out}")
endif()

function(sssvnx_stage_source out_var source)
    if(SSSVNX_STAGE_GAME_SOURCES)
        string(REPLACE "${SSSVNX_SSSV_SRC}/src.us/" "" _rel "${source}")
        if(EXISTS "${SSSVNX_GAME_STAGE_DIR}/src.us/${_rel}")
            set(${out_var} "${SSSVNX_GAME_STAGE_DIR}/src.us/${_rel}" PARENT_SCOPE)
            return()
        endif()
    endif()
    set(${out_var} "${source}" PARENT_SCOPE)
endfunction()

# -----------------------------------------------------------------------------
# N04: ROM layout symbols and image assets
#
# The game addresses cartridge data through absolute linker values
# (`_fontsSegmentRomStart`, ...) and through `img_*` byte arrays. Both are
# derived from the pinned Splat metadata and validated against the verified
# US 1.0 image. The bytes stay in the build-owned stage; nothing is committed.
# -----------------------------------------------------------------------------
set(SSSVNX_ROM_PATH
    "${CMAKE_CURRENT_LIST_DIR}/../../rom/SpaceStation Silicon Valley (USA).z64"
    CACHE FILEPATH "Verified US 1.0 ROM (.z64)")
set(SSSVNX_EXPECTED_ROM_XXH3 "912a068aadb0d0c5"
    CACHE STRING "XXH3-64 of the verified US 1.0 ROM")
set(SSSVNX_EXPECTED_ROM_SHA256
    "B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473"
    CACHE STRING "SHA-256 of the verified US 1.0 ROM (enforced at configure time)")
set(SSSVNX_IMAGE_PYTHON
    "${CMAKE_CURRENT_LIST_DIR}/../../out/native/tools/venv-splat310/Scripts/python.exe"
    CACHE FILEPATH "Python interpreter with pypng for the decomp image_converter")

if(SSSVNX_NATIVE_LINK_GAME)
    if(NOT EXISTS "${SSSVNX_ROM_PATH}")
        if(EXISTS "${SSSVNX_SSSV_SRC}/baserom.us.z64")
            set(SSSVNX_ROM_PATH "${SSSVNX_SSSV_SRC}/baserom.us.z64")
        else()
            message(FATAL_ERROR
                "SSSVNX_NATIVE_LINK_GAME=ON needs the verified US 1.0 ROM.\n"
                "Set -DSSSVNX_ROM_PATH=<path>. Nothing ROM-derived is committed.")
        endif()
    endif()
    if(NOT EXISTS "${SSSVNX_IMAGE_PYTHON}")
        message(FATAL_ERROR
            "image_converter.py needs a Python with pypng; ${SSSVNX_IMAGE_PYTHON} "
            "does not exist. Run switch/native/tools/stage_game_data.py first or set "
            "-DSSSVNX_IMAGE_PYTHON=<python.exe>.")
    endif()
    set(SSSVNX_ROM_STAGE_DIR "${SSSVNX_GAME_STAGE_DIR}/rom")
    set(SSSVNX_ASSET_STAGE_DIR "${SSSVNX_GAME_STAGE_DIR}/assets")

    set(_sssvnx_segment_args
        --sssv "${SSSVNX_SSSV_SRC}"
        --rom "${SSSVNX_ROM_PATH}"
        --out-dir "${SSSVNX_ROM_STAGE_DIR}"
        --expected-xxh3 "${SSSVNX_EXPECTED_ROM_XXH3}"
        --expected-sha256 "${SSSVNX_EXPECTED_ROM_SHA256}"
        --all-images)
    if(SSSVNX_NATIVE_OVERLAY2_LINKED)
        list(APPEND _sssvnx_segment_args --overlay2-linked)
    endif()
    execute_process(
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/tools/gen_rom_segments.py"
                ${_sssvnx_segment_args}
        RESULT_VARIABLE _sssvnx_segments_rc
        OUTPUT_VARIABLE _sssvnx_segments_out
        ERROR_VARIABLE _sssvnx_segments_err
    )
    if(NOT _sssvnx_segments_rc EQUAL 0)
        message(FATAL_ERROR "ROM segment generation failed (rc=${_sssvnx_segments_rc}):\n"
            "${_sssvnx_segments_out}\n${_sssvnx_segments_err}")
    endif()
    string(STRIP "${_sssvnx_segments_out}" _sssvnx_segments_out)
    message(STATUS "${_sssvnx_segments_out}")

    if(SSSVNX_NATIVE_OVERLAY2_LINKED)
        # Consume the current build's freshly generated rom_assets.json after
        # gen_rom_segments succeeded; never rely on a prior stage.
        set(_sssvnx_dan_c "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_dan_data.c")
        set(_sssvnx_dan_s "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_dan_ram.s")
        execute_process(
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/tools/gen_dan_data.py"
                    --sssv "${SSSVNX_SSSV_SRC}"
                    --rom "${SSSVNX_ROM_PATH}"
                    --table "${SSSVNX_ROM_STAGE_DIR}/rom_assets.json"
                    --out-c "${_sssvnx_dan_c}"
                    --out-s "${_sssvnx_dan_s}"
            RESULT_VARIABLE _sssvnx_dan_rc
            OUTPUT_VARIABLE _sssvnx_dan_out
            ERROR_VARIABLE _sssvnx_dan_err
        )
        if(NOT _sssvnx_dan_rc EQUAL 0)
            message(FATAL_ERROR "Dan data generation failed (rc=${_sssvnx_dan_rc}):\n"
                "${_sssvnx_dan_out}\n${_sssvnx_dan_err}")
        endif()
        string(STRIP "${_sssvnx_dan_out}" _sssvnx_dan_out)
        message(STATUS "${_sssvnx_dan_out}")

        # ON-only generated typed definitions for the remaining 111 overlay-2
        # data symbols (Gorilla, pose, independent tables and particles).
        set(_sssvnx_overlay2_manifest
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_overlay2_data.json")
        execute_process(
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/tools/gen_overlay2_data.py"
                    --sssv "${SSSVNX_SSSV_SRC}"
                    --rom "${SSSVNX_ROM_PATH}"
                    --table "${SSSVNX_ROM_STAGE_DIR}/rom_assets.json"
                    --out-dir "${SSSVNX_GAME_STAGE_DIR}/src"
                    --manifest "${_sssvnx_overlay2_manifest}"
                    --groups "${SSSVNX_OVERLAY2_DATA_GROUPS}"
            RESULT_VARIABLE _sssvnx_overlay2_rc
            OUTPUT_VARIABLE _sssvnx_overlay2_out
            ERROR_VARIABLE _sssvnx_overlay2_err
        )
        if(NOT _sssvnx_overlay2_rc EQUAL 0)
            message(FATAL_ERROR "overlay-2 data generation failed (rc=${_sssvnx_overlay2_rc}):\n"
                "${_sssvnx_overlay2_out}\n${_sssvnx_overlay2_err}")
        endif()
        string(STRIP "${_sssvnx_overlay2_out}" _sssvnx_overlay2_out)
        message(STATUS "${_sssvnx_overlay2_out}")
    endif()

    execute_process(
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/tools/gen_game_assets.py"
                --table "${SSSVNX_ROM_STAGE_DIR}/rom_assets.json"
                --rom "${SSSVNX_ROM_PATH}"
                --sssv "${SSSVNX_SSSV_SRC}"
                --out-dir "${SSSVNX_ASSET_STAGE_DIR}"
                --python "${SSSVNX_IMAGE_PYTHON}"
                --manifest "${SSSVNX_ASSET_STAGE_DIR}/assets.json"
        RESULT_VARIABLE _sssvnx_assets_rc
        OUTPUT_VARIABLE _sssvnx_assets_out
        ERROR_VARIABLE _sssvnx_assets_err
    )
    if(NOT _sssvnx_assets_rc EQUAL 0)
        message(FATAL_ERROR "game asset generation failed (rc=${_sssvnx_assets_rc}):\n"
            "${_sssvnx_assets_out}\n${_sssvnx_assets_err}")
    endif()
    string(STRIP "${_sssvnx_assets_out}" _sssvnx_assets_out)
    message(STATUS "${_sssvnx_assets_out}")

    # Regenerate when the tools, metadata or ROM change. The .incbin paths are
    # host-absolute, so a stage move still needs a reconfigure.
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_LIST_DIR}/tools/gen_rom_segments.py"
        "${CMAKE_CURRENT_LIST_DIR}/tools/gen_game_assets.py"
        "${CMAKE_CURRENT_LIST_DIR}/tools/stage_game_sources.py"
        "${CMAKE_CURRENT_LIST_DIR}/tools/gen_standalone_data.py"
        "${CMAKE_CURRENT_LIST_DIR}/tools/gen_dan_data.py"
        "${CMAKE_CURRENT_LIST_DIR}/tools/gen_overlay2_data.py"
        "${CMAKE_CURRENT_LIST_DIR}/tools/gen_glyph_widths.py"
        "${SSSVNX_SSSV_SRC}/sssv.us.yaml"
        "${SSSVNX_SSSV_SRC}/sssv.us.ld"
        "${SSSVNX_SSSV_SRC}/symbol_addrs.us.txt"
        "${SSSVNX_SSSV_SRC}/asm/data/2FA70.data.s"
        "${SSSVNX_SSSV_SRC}/asm/data/7C79C0.data.s"
        "${SSSVNX_SSSV_SRC}/asm/data/7C6F90.data.s"
        "${SSSVNX_SSSV_SRC}/asm/data/7B7C80.data.s"
        "${SSSVNX_SSSV_SRC}/asm/data/2CB20.data.s"
        "${SSSVNX_SSSV_SRC}/asm/data/overlay2_6DCA10.data.s"
        "${SSSVNX_SSSV_SRC}/asm/data/overlay2_707310.data.s"
        "${SSSVNX_SSSV_SRC}/asm/data/overlay2_716900.data.s"
        "${SSSVNX_SSSV_SRC}/asm/data/overlay2_716900_data.data.s"
        "${SSSVNX_SSSV_SRC}/asm/data/overlay2_716900_cont.data.s"
        "${SSSVNX_SSSV_SRC}/asm/data/overlay2_725D10.data.s"
        "${SSSVNX_SSSV_SRC}/asm/data/sssv/animals/gorilla.data.s"
        "${SSSVNX_SSSV_SRC}/asm/data/sssv/animals/kangaroo.data.s"
        "${SSSVNX_SSSV_SRC}/asm/data/sssv/animals/polar_bear.data.s"
        "${SSSVNX_SSSV_SRC}/asm/data/sssv/animals/vulture.data.s"
        "${SSSVNX_SSSV_SRC}/asm/data/sssv/animals/walrus.data.s"
        "${SSSVNX_SSSV_SRC}/asm/data/sssv/animals/scorpion.data.s"
        "${SSSVNX_SSSV_SRC}/asm/data/sssv/animals/evo.data.s"
        "${SSSVNX_SSSV_SRC}/asm/data/sssv/animals/rabbit.data.s"
        "${SSSVNX_SSSV_SRC}/src.us/sssv/dan.h"
        "${SSSVNX_SSSV_SRC}/src.us/sssv/dan.c"
        "${SSSVNX_SSSV_SRC}/src.us/data/7D1AD0.c"
        "${SSSVNX_SSSV_SRC}/src.us/data/7D2F50.c"
        "${SSSVNX_SSSV_SRC}/src.us/overlay2_7312E0.c"
        "${SSSVNX_SSSV_SRC}/src.us/overlay2_6DCA10.c"
        "${SSSVNX_SSSV_SRC}/src.us/overlay2_707310.c"
        "${SSSVNX_SSSV_SRC}/src.us/sssv/animals/rabbit.c"
        "${SSSVNX_SSSV_SRC}/src.us/sssv/animals/scorpion.c"
        "${SSSVNX_ROM_PATH}"
    )
endif()

# The patched translation units must come from the stage. The fallback in
# sssvnx_stage_source is correct for untouched files; for these it would build
# the unpatched pin silently. main_10DC0.c, overlay2_7A0DA0.c and
# ui_main_menu.c keep the Sprite2D BASE operands live for the production
# snapshot helper; overlay1_63C660.c/overlay2_7A0DA0.c/ui_main_menu.c and
# main_78F0.c carry destination-specific text capacities. core/string.c carries
# the devkitA64 GCC 16.1.0 strcpy codegen workaround. buffers/images.c sizes
# gWaterTextureBuffer for the 0x2200-byte img_water DMA. sssv/hilites.c,
# sssv/teleporters.c and sssv/animals/tortoise.c drop N64 KSEG pointer masks
# so the compat token macros see full-width host pointers. sssv/collision.c
# enables the source-backed 1.1 (EU) 0x7FFF sentinel guard for deleted
# entities so collisionGridCells[0] cannot index gCollisionGridHeads[32767].
if(SSSVNX_STAGE_GAME_SOURCES AND SSSVNX_NATIVE_LINK_GAME)
    foreach(_sssvnx_rel IN ITEMS
            main_C770.c main_10DC0.c overlay2_78E970.c overlay1_6384F0.c
            overlay1_63C660.c overlay2_7A0DA0.c sssv/ui_main_menu.c
            core/audiomgr.c main_7770.c core/string.c sssv/init.c
            sssv/animinit.c core/fontinit.c main_78F0.c core/dma.c
            core/thread6.c sssv/objects.c sssv/dan.c buffers/images.c
            buffers/gfxspecific.c core/rnc.c overlay2_72C680.c
            sssv/hilites.c sssv/teleporters.c sssv/animals/tortoise.c
            sssv/collision.c)
        if(NOT EXISTS "${SSSVNX_GAME_STAGE_DIR}/src.us/${_sssvnx_rel}")
            message(FATAL_ERROR
                "staged patched source missing: ${SSSVNX_GAME_STAGE_DIR}/src.us/${_sssvnx_rel}. "
                "The build would silently compile the unpatched pinned file.")
        endif()
    endforeach()
    if(NOT EXISTS "${SSSVNX_GAME_STAGE_DIR}/src.us/sssv/dan.h")
        message(FATAL_ERROR
            "staged declaration-compatible dan.h missing: "
            "${SSSVNX_GAME_STAGE_DIR}/src.us/sssv/dan.h")
    endif()
    if(SSSVNX_NATIVE_OVERLAY2_LINKED)
        if(NOT EXISTS "${SSSVNX_GAME_STAGE_DIR}/src.us/overlay2_6A6500.c")
            message(FATAL_ERROR
                "staged scene-observed overlay2_6A6500.c missing: "
                "${SSSVNX_GAME_STAGE_DIR}/src.us/overlay2_6A6500.c")
        endif()
    endif()
    if(SSSVNX_NATIVE_DIAGNOSTIC AND SSSVNX_NATIVE_OVERLAY2_LINKED)
        foreach(_sssvnx_diag_rel IN ITEMS
                overlay2_6A6500.c overlay2_725D10.c overlay2_6D9AF0.c
                sssv/collist2.c sssv/collision.c overlay2_6DCA10.c
                overlay2_707310.c)
            if(NOT EXISTS "${SSSVNX_GAME_STAGE_DIR}/src.us/${_sssvnx_diag_rel}")
                message(FATAL_ERROR
                    "staged diagnostic ${_sssvnx_diag_rel} missing: "
                    "${SSSVNX_GAME_STAGE_DIR}/src.us/${_sssvnx_diag_rel}")
            endif()
        endforeach()
    endif()
    if(SSSVNX_NATIVE_OVERLAY2_LINKED)
        set(_sssvnx_overlay2_staged_fixes "")
        string(STRIP "${SSSVNX_OVERLAY2_DATA_GROUPS}" _sssvnx_overlay2_group_spec)
        if(_sssvnx_overlay2_group_spec STREQUAL "" OR
           _sssvnx_overlay2_group_spec STREQUAL "all")
            set(_sssvnx_overlay2_group_spec
                "gorilla,pose,independent,particles")
        endif()
        string(REPLACE "," ";" _sssvnx_overlay2_group_list
               "${_sssvnx_overlay2_group_spec}")
        foreach(_sssvnx_group IN LISTS _sssvnx_overlay2_group_list)
            string(STRIP "${_sssvnx_group}" _sssvnx_group)
            if(_sssvnx_group STREQUAL "gorilla")
                list(APPEND _sssvnx_overlay2_staged_fixes overlay2_7312E0.c)
            elseif(_sssvnx_group STREQUAL "pose")
                list(APPEND _sssvnx_overlay2_staged_fixes
                     sssv/animals/rabbit.c sssv/animals/scorpion.c)
            elseif(_sssvnx_group STREQUAL "particles")
                list(APPEND _sssvnx_overlay2_staged_fixes overlay2_6DCA10.c)
            elseif(_sssvnx_group STREQUAL "independent")
                list(APPEND _sssvnx_overlay2_staged_fixes overlay2_707310.c)
            else()
                message(FATAL_ERROR
                    "unknown SSSVNX_OVERLAY2_DATA_GROUPS entry: '${_sssvnx_group}'")
            endif()
        endforeach()
        list(REMOVE_DUPLICATES _sssvnx_overlay2_staged_fixes)
        foreach(_sssvnx_rel IN LISTS _sssvnx_overlay2_staged_fixes)
            if(NOT EXISTS "${SSSVNX_GAME_STAGE_DIR}/src.us/${_sssvnx_rel}")
                message(FATAL_ERROR
                    "staged overlay-2 declaration fix missing: "
                    "${SSSVNX_GAME_STAGE_DIR}/src.us/${_sssvnx_rel}")
            endif()
        endforeach()
    endif()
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
# data/inc/*.inc.c are include fragments consumed by the data/*.c translation
# units, not translation units themselves. The glob matches them because of the
# .c suffix; compiling one directly produces thousands of syntax errors.
list(FILTER SSSVNX_SSSV_ALL_SOURCES EXCLUDE REGEX "/src\\.us/data/inc/")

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

# Use the staged copy where one exists. The data transform and the patched
# code files live there; everything else compiles from the pin.
if(SSSVNX_STAGE_GAME_SOURCES)
    set(_sssvnx_mapped "")
    foreach(src IN LISTS SSSVNX_SSSV_ALL_SOURCES SSSVNX_SSSV_DATA_SOURCES
                       SSSVNX_SSSV_AUDIO_SOURCES SSSVNX_SSSV_ADDRESS_MODEL_SOURCES)
        sssvnx_stage_source(_mapped "${src}")
        list(APPEND _sssvnx_mapped "${_mapped}")
    endforeach()
    list(LENGTH SSSVNX_SSSV_ALL_SOURCES _n_all)
    list(LENGTH SSSVNX_SSSV_DATA_SOURCES _n_data)
    list(LENGTH SSSVNX_SSSV_AUDIO_SOURCES _n_audio)
    list(LENGTH SSSVNX_SSSV_ADDRESS_MODEL_SOURCES _n_addr)
    list(SUBLIST _sssvnx_mapped 0 ${_n_all} SSSVNX_SSSV_ALL_SOURCES)
    list(SUBLIST _sssvnx_mapped ${_n_all} ${_n_data} SSSVNX_SSSV_DATA_SOURCES)
    math(EXPR _off "${_n_all} + ${_n_data}")
    list(SUBLIST _sssvnx_mapped ${_off} ${_n_audio} SSSVNX_SSSV_AUDIO_SOURCES)
    math(EXPR _off "${_off} + ${_n_audio}")
    list(SUBLIST _sssvnx_mapped ${_off} ${_n_addr} SSSVNX_SSSV_ADDRESS_MODEL_SOURCES)
endif()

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
    "${SSSVNX_GAME_STAGE_DIR}/include"
    "${SSSVNX_GAME_STAGE_DIR}/include/2.0I"
    "${SSSVNX_GAME_STAGE_DIR}/include/2.0I/PR"
    "${SSSVNX_SSSV_SRC}/include"
    "${SSSVNX_SSSV_SRC}/include/2.0I"
    "${SSSVNX_SSSV_SRC}/include/2.0I/PR"
    "${SSSVNX_SSSV_SRC}/src.us"
    "${SSSVNX_SSSV_SRC}/src.us/core"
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
# Compile-time game/ABI contract: packet, matrix, pad and task storage.
target_sources(sssvnx_game PRIVATE src/abi_game_contract.c)
if(SSSVNX_STAGE_GAME_SOURCES)
    set(_sssvnx_glyph_widths
        "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_glyph_widths.c")
    if(NOT EXISTS "${_sssvnx_glyph_widths}")
        message(FATAL_ERROR
            "staged glyph-width table missing: ${_sssvnx_glyph_widths}. "
            "It is generated from pinned asm/data/2FA70.data.s by "
            "tools/gen_glyph_widths.py during source staging.")
    endif()
    target_sources(sssvnx_game PRIVATE "${_sssvnx_glyph_widths}")
endif()
# The pinned decomp ships its own libultra-era helpers in core/string.c with
# IDO signatures and return conventions (void strncpy(u8*, u8*, s16);
# void strcpy; s32 strcmp; void strcat; u16 rand).  As strong symbols they
# would otherwise satisfy newlib/libnx call sites: libnx argvSetup() expects
# the standard char* strncpy return value and its caller uses that return as
# the next argv pointer, so the IDO copy corrupts argv before __appInit.
# Rename the game copies so both ABIs stay intact; game callers keep their
# original semantics, and libnx/newlib/libultraship keep the C runtime.
target_compile_definitions(sssvnx_game PRIVATE
    strcat=sssvnx_game_strcat
    strcpy=sssvnx_game_strcpy
    strncpy=sssvnx_game_strncpy
    strcmp=sssvnx_game_strcmp
    rand=sssvnx_game_rand
)
if(SSSVNX_NATIVE_DIAGNOSTIC)
    target_compile_definitions(sssvnx_game PRIVATE SSSVNX_NATIVE_DIAGNOSTIC=1)
endif()
# Runtime mirror of the staged data transform. Data files use gs* (constant
# tokens) and do not need it, but the same target also owns the 144 code files
# that build runtime lists with g* macros.
target_compile_options(sssvnx_game PRIVATE
    -include "${SSSVNX_NATIVE_COMPAT_INCLUDE}/sssvnx_gbi_compat.h")

# -----------------------------------------------------------------------------
# N04: game link sources
#
# The data segments are ROM-derived .inc.c files produced locally by the decomp
# asset pipeline (tools/stage_game_data.py); the audio managers and the two
# address-model translation units are needed for a complete link. entrypoint.c
# is excluded because it is the only MIPS assembly in the tree (the N64 boot
# entry, which the native boot replaces).
# -----------------------------------------------------------------------------
set(SSSVNX_GAME_LINK_SOURCES
    ${SSSVNX_SSSV_DATA_SOURCES}
    ${SSSVNX_SSSV_AUDIO_SOURCES}
    ${SSSVNX_SSSV_ADDRESS_MODEL_SOURCES}
)
if(SSSVNX_NATIVE_LINK_GAME)
    foreach(src IN LISTS SSSVNX_GAME_LINK_SOURCES)
        if(NOT EXISTS "${src}")
            message(FATAL_ERROR
                "SSSVNX_NATIVE_LINK_GAME=ON needs ${src}, which the pinned "
                "checkout does not carry. Run switch/native/tools/stage_game_data.py "
                "first (docs/m04a/native-source-route.md N04).")
        endif()
    endforeach()

    # -------------------------------------------------------------------------
    # N05 boundary, measured at configure time.
    #
    # Before staging, 579 of 637 data segments embedded (u32)&symbol in static
    # Gfx initializers, which is not a constant on a 64-bit PIE and is not the
    # original N64 operand either. stage_game_sources.py now replaces every
    # address-position symbol with its original 32-bit token. This check fails
    # closed if any of those non-constant initializers survives, or if the
    # original (unstaged) tree is used.
    # -------------------------------------------------------------------------
    set(_sssvnx_dl_data "")
    set(_sssvnx_token_files 0)
    foreach(src IN LISTS SSSVNX_SSSV_DATA_SOURCES)
        file(STRINGS "${src}" _hits REGEX
            "gs(SPDisplayList|SPBranchList|SPVertex|SPMatrix|DPLoadTextureBlock|DPSetTextureImage|DPLoadTLUT)")
        if(_hits)
            list(APPEND _sssvnx_dl_data "${src}")
        endif()
        file(STRINGS "${src}" _bad REGEX "\\(u32\\)&")
        if(_bad)
            message(FATAL_ERROR
                "N05 staging failed: ${src} still contains a non-constant "
                "(u32)&symbol display-list initializer.")
        endif()
        file(STRINGS "${src}" _tok REGEX "gs[A-Za-z0-9_]+\\([ \t]*0x[0-9A-Fa-f]{8}u")
        if(_tok)
            math(EXPR _sssvnx_token_files "${_sssvnx_token_files} + 1")
        endif()
    endforeach()
    list(LENGTH _sssvnx_dl_data _sssvnx_dl_count)
    message(STATUS "SSSV native: ${_sssvnx_dl_count} data segments carry N64 display-list "
                   "operands; ${_sssvnx_token_files} carry 32-bit address tokens")
    if(NOT SSSVNX_STAGE_GAME_SOURCES)
        message(FATAL_ERROR
            "SSSVNX_NATIVE_LINK_GAME=ON needs SSSVNX_STAGE_GAME_SOURCES=ON. "
            "The pinned data segments cannot compile without the N05 token transform.")
    endif()

    option(SSSVNX_NATIVE_DEFER_DL_DATA
        "Exclude the N05 display-list data segments and link the remaining game sources (incomplete build)"
        OFF)

    set(_kept "")
    foreach(src IN LISTS SSSVNX_GAME_LINK_SOURCES)
        if(src IN_LIST _sssvnx_dl_data AND SSSVNX_NATIVE_DEFER_DL_DATA)
            # diagnostic-only exclusion
        else()
            list(APPEND _kept "${src}")
        endif()
    endforeach()
    target_sources(sssvnx_game PRIVATE ${_kept})
    list(LENGTH _kept _link_count)
    message(STATUS "SSSV native: game link adds ${_link_count} sources "
                   "(data, audio, address model)")
    if(SSSVNX_NATIVE_OVERLAY2_LINKED)
        # ON-only generated typed data: standalone [0x7C79C0,0x7C79D0),
        # animal-stats [0x7C6F90,0x7C73D0), the 31 raw Dan rigs, and the 21
        # Gorilla/pose/independent/particle source units.
        set(_sssvnx_overlay2_data_sources
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_terminal_data_7C79C0.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_standalone_data_7C6F90.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_dan_data.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_gorilla_data.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_pose_707310.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_pose_rabbit.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_pose_kangaroo.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_pose_polar_bear.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_pose_scorpion.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_pose_evo.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_pose_vulture.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_pose_walrus.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_independent_polar_bear.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_independent_707310.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_independent_scorpion_a.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_independent_scorpion_b.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_independent_evo.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_independent_716900.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_independent_716900_data.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_independent_716900_cont.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_independent_7B7C80.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_independent_725D10.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_independent_2CB20.c"
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_particle_data.c")
        foreach(_sssvnx_data IN LISTS _sssvnx_overlay2_data_sources)
            if(NOT EXISTS "${_sssvnx_data}")
                message(FATAL_ERROR
                    "SSSVNX_NATIVE_OVERLAY2_LINKED=ON needs generated typed data "
                    "${_sssvnx_data}; restage with the pinned source.")
            endif()
            target_sources(sssvnx_game PRIVATE "${_sssvnx_data}")
            set_source_files_properties("${_sssvnx_data}" PROPERTIES
                COMPILE_OPTIONS "-fno-toplevel-reorder")
        endforeach()
        set(_sssvnx_dan_ram "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_dan_ram.s")
        if(NOT EXISTS "${_sssvnx_dan_ram}")
            message(FATAL_ERROR
                "SSSVNX_NATIVE_OVERLAY2_LINKED=ON needs generated RAM aliases "
                "${_sssvnx_dan_ram}; restage with the pinned source.")
        endif()
        message(STATUS "SSSV native: overlay2 linked; standalone/Dan data definitions "
                       "${_sssvnx_overlay2_data_sources} ${_sssvnx_dan_ram}")
    endif()
endif()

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
add_library(sssvnx_libultra_compat STATIC
    src/libultra_compat.c
    src/libultra_native_extra.c
    src/gu_compat.c
    src/native_policy.c
    src/rom_loader.c
    src/gfx_bridge.c
    src/controller_compat.c
    src/dma_contract.c
    src/run_state.c
    src/abi_game_contract.c
    src/scene_observe.c
)
target_compile_definitions(sssvnx_libultra_compat PRIVATE ${SSSVNX_GAME_DEFINES})
if(SSSVNX_NATIVE_OVERLAY2_LINKED)
    target_compile_definitions(sssvnx_libultra_compat PRIVATE SSSVNX_NATIVE_OVERLAY2_LINKED=1)
endif()
if(SSSVNX_NATIVE_DIAGNOSTIC)
    target_compile_definitions(sssvnx_libultra_compat PRIVATE SSSVNX_NATIVE_DIAGNOSTIC=1)
endif()
target_compile_options(sssvnx_libultra_compat PRIVATE ${SSSVNX_GAME_OPTIONS})
set_target_properties(sssvnx_libultra_compat PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
# libultra_compat.c needs the game's SDK headers for exact ABI types, but not
# the IDO libc headers (2.0I ships its own stdarg.h/stdlib.h/string.h, which
# would shadow newlib's and break <stdio.h>). The SDK dirs are searched after
# the system headers; our fixed-width PR/ultratypes.h still wins because compat/
# is a normal -I before them.
target_include_directories(sssvnx_libultra_compat PRIVATE
    src
    "${SSSVNX_NATIVE_COMPAT_INCLUDE}"
    "${SSSVNX_SSSV_SRC}/src.us/libultra/audio"
    "${DEVKITPRO}/libnx/include"
    "${DEVKITPRO}/portlibs/switch/include"
)

# The game SDK dir ships its own stdarg.h (IDO macro form). It must be searched
# after newlib so <stdio.h> can see __gnuc_va_list.
#
# The staged SDK headers must come first, exactly as they do for the game
# target: gu_compat.c and every other game-ABI file must see the fixed-width
# Mtx/Gfx layout, not the pinned `long` types. -idirafter keeps newlib's
# stdarg/stdlib/string ahead of the IDO copies.
if(SSSVNX_STAGE_GAME_SOURCES)
    # CMake de-duplicates identical compile options, which would collapse the
    # repeated -idirafter flag. SHELL: keeps each directory in its own argv
    # pair and preserves the search order.
    target_compile_options(sssvnx_libultra_compat PRIVATE
        "SHELL:-idirafter ${SSSVNX_GAME_STAGE_DIR}/include"
        "SHELL:-idirafter ${SSSVNX_GAME_STAGE_DIR}/include/2.0I"
    )
endif()
target_compile_options(sssvnx_libultra_compat PRIVATE
    "SHELL:-idirafter ${SSSVNX_SSSV_SRC}/include/2.0I"
    "SHELL:-idirafter ${SSSVNX_SSSV_SRC}/include"
)
target_link_libraries(sssvnx_libultra_compat PUBLIC nx)

if(SSSVNX_NATIVE_LINK_GAME)
    # Game-ABI-only stubs (AL boundary) and the OSScTask bridge need the game's
    # SDK headers, so they live in this target.
    target_sources(sssvnx_libultra_compat PRIVATE
        src/al_stubs.c
        src/sssv_native_gfx_task.c
    )
    target_include_directories(sssvnx_libultra_compat PRIVATE "${SSSVNX_ROM_STAGE_DIR}")
    target_compile_definitions(sssvnx_libultra_compat PRIVATE SSSVNX_HAVE_ROM_EXPECTED=1)
endif()

add_executable(sssvnx-native
    src/native_main.cpp
    src/native_args.c
    src/platform_switch.c
    src/platform_diag_store.c
    src/platform_diag_store_switch.c
    src/startup_diag.c
    src/platform_logging.c
    src/gfx_translate.cpp
    src/gfx_token.c
    src/sched_core.c
    src/text_compat.c
    src/level_compat.c
    src/run_verdict.c
)
if(SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC)
    target_sources(sssvnx-native PRIVATE
        src/boot_diag.c
        src/early_boot_sequence.c
        src/early_boot_diag.c
    )
endif()
if(SSSVNX_NATIVE_DIAGNOSTIC)
    target_sources(sssvnx-native PRIVATE
        src/native_snapshot.cpp
        src/native_snapshot_switch.cpp
    )
endif()

target_include_directories(sssvnx-native PRIVATE
    src
    "${SSSVNX_NATIVE_COMPAT_INCLUDE}"
    "${DEVKITPRO}/libnx/include"
    "${DEVKITPRO}/portlibs/switch/include"
)

if(SSSVNX_STAGE_GAME_SOURCES AND SSSVNX_NATIVE_LINK_GAME)
    target_sources(sssvnx-native PRIVATE
        "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_static_tokens.c"
        "${SSSVNX_ROM_STAGE_DIR}/sssvnx_rom_segments.s"
        "${SSSVNX_ASSET_STAGE_DIR}/sssvnx_game_assets.s"
        "${SSSVNX_ASSET_STAGE_DIR}/sssvnx_asset_symbols.c"
        src/gfx_submit.cpp)
    if(SSSVNX_NATIVE_OVERLAY2_LINKED)
        target_sources(sssvnx-native PRIVATE
            "${SSSVNX_GAME_STAGE_DIR}/src/sssvnx_dan_ram.s")
    endif()
    target_include_directories(sssvnx-native PRIVATE "${SSSVNX_ROM_STAGE_DIR}")
    target_compile_definitions(sssvnx-native PRIVATE SSSVNX_HAVE_ROM_EXPECTED=1)
endif()
target_compile_definitions(sssvnx-native PRIVATE
    __SWITCH__
    SSSVNX_BUILD_ID="${SSSVNX_NATIVE_EFFECTIVE_BUILD_ID}"
    SSSVNX_SSSV_PIN="${SSSVNX_SSSV_PIN}"
    SSSVNX_LUS_PIN="${SSSVNX_LUS_PIN}"
)
if(SSSVNX_NATIVE_DIAGNOSTIC)
    target_compile_definitions(sssvnx-native PRIVATE SSSVNX_NATIVE_DIAGNOSTIC=1)
endif()
if(SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC)
    target_compile_definitions(sssvnx-native PRIVATE SSSVNX_EARLY_BOOT_DIAGNOSTIC=1)
endif()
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

    # -------------------------------------------------------------------------
    # Build-tool resolution guard.
    #
    # libultraship's Switch dependency file (cmake/dependencies/switch.cmake)
    # renames uam's private Mesa symbols with a shell pipeline:
    #     sh -c "nm ... | awk ... | grep ... | awk ... > uam_rename.txt"
    # On this host a non-GNU grep (Embarcadero) is earlier on the default PATH
    # and sh/awk are absent entirely, so the pipeline silently produces an empty
    # rename file and objcopy then leaves the private symbols unrenamed. The
    # resolve step is only correct with the devkitPro MSYS2 coreutils.
    #
    # This guard is scoped to the native build: it checks the configure
    # environment and prints the exact tools the build will use. The same PATH
    # must be present for the Ninja process (switch/native/tools/build_native.ps1
    # does that and is the recorded evidence path).
    # -------------------------------------------------------------------------
    set(SSSVNX_MSYS2_BIN "${DEVKITPRO}/msys2/usr/bin")
    find_package(Git REQUIRED)
    option(SSSVNX_REQUIRE_MSYS2_TOOLS
        "Fail configure unless sh/awk/grep resolve to the devkitPro MSYS2 tools" ON)
    set(_sssvnx_missing_tools "")
    foreach(_tool IN ITEMS sh awk grep)
        unset(SSSVNX_${_tool}_EXECUTABLE CACHE)
        find_program(SSSVNX_${_tool}_EXECUTABLE NAMES ${_tool} NO_CMAKE_FIND_ROOT_PATH)
        if(NOT SSSVNX_${_tool}_EXECUTABLE)
            string(APPEND _sssvnx_missing_tools " ${_tool}(not-found)")
        else()
            file(TO_CMAKE_PATH "${SSSVNX_${_tool}_EXECUTABLE}" _tool_cmake)
            string(FIND "${_tool_cmake}" "${SSSVNX_MSYS2_BIN}/" _tool_pos)
            if(NOT _tool_pos EQUAL 0)
                string(APPEND _sssvnx_missing_tools
                    " ${_tool}(${SSSVNX_${_tool}_EXECUTABLE})")
            endif()
        endif()
    endforeach()
    if(_sssvnx_missing_tools AND SSSVNX_REQUIRE_MSYS2_TOOLS)
        message(FATAL_ERROR
            "The native build needs GNU sh, awk and grep from "
            "${SSSVNX_MSYS2_BIN}.\n"
            "Not resolved there:${_sssvnx_missing_tools}\n"
            "Run the configure through switch/native/tools/build_native.ps1, or "
            "prepend ${SSSVNX_MSYS2_BIN} to PATH yourself. Set "
            "-DSSSVNX_REQUIRE_MSYS2_TOOLS=OFF only for a deliberate probe.")
    endif()
    message(STATUS "SSSV native: sh=${SSSVNX_sh_EXECUTABLE}")
    message(STATUS "SSSV native: awk=${SSSVNX_awk_EXECUTABLE}")
    message(STATUS "SSSV native: grep=${SSSVNX_grep_EXECUTABLE}")

    # -------------------------------------------------------------------------
    # ImGui staging (see tools/stage_imgui.py).
    #
    # libultraship declares ImGui as FetchContent with PATCH_COMMAND running
    # git-patch.cmake on cmake/dependencies/patches/imgui-fixes-and-config.patch.
    # On Windows with core.autocrlf=true that patch is CRLF in the worktree while
    # the pinned ImGui tree is LF, so git apply fails on all four files and the
    # helper's reset path discards the checkout before failing again.
    #
    # The staging step extracts the canonical patch from the Git object database
    # (published SHA-256 dbfc9d14...), checks out ImGui at the pinned commit in a
    # disposable build-owned directory, applies the patch explicitly and verifies
    # the result. FETCHCONTENT_SOURCE_DIR_IMGUI then makes libultraship use it
    # without running its own patch step. Neither pinned checkout is modified.
    # -------------------------------------------------------------------------
    option(SSSVNX_STAGE_IMGUI
        "Stage the pinned ImGui with the canonical libultraship patch before configuring it" ON)
    set(SSSVNX_IMGUI_STAGE_DIR "${CMAKE_CURRENT_LIST_DIR}/../../out/native/deps/imgui-staged"
        CACHE PATH "Build-owned directory holding the staged ImGui source")
    set(SSSVNX_IMGUI_SEED "" CACHE PATH
        "Optional existing ImGui clone to hardlink the staged clone from (avoids a network fetch)")
    if(SSSVNX_STAGE_IMGUI)
        set(_sssvnx_stage_args
            --git "${GIT_EXECUTABLE}"
            --lus "${SSSVNX_LIBULTRASHIP_SRC}"
            --stage "${SSSVNX_IMGUI_STAGE_DIR}"
            --lus-pin "${SSSVNX_LUS_PIN}")
        if(SSSVNX_IMGUI_SEED)
            list(APPEND _sssvnx_stage_args --seed "${SSSVNX_IMGUI_SEED}")
        endif()
        execute_process(
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/tools/stage_imgui.py"
                    ${_sssvnx_stage_args}
            RESULT_VARIABLE _sssvnx_stage_rc
            OUTPUT_VARIABLE _sssvnx_stage_out
            ERROR_VARIABLE _sssvnx_stage_err
        )
        if(NOT _sssvnx_stage_rc EQUAL 0)
            message(FATAL_ERROR "ImGui staging failed (rc=${_sssvnx_stage_rc}):\n"
                "${_sssvnx_stage_out}\n${_sssvnx_stage_err}")
        endif()
        string(STRIP "${_sssvnx_stage_out}" _sssvnx_stage_out)
        message(STATUS "${_sssvnx_stage_out}")
        set(FETCHCONTENT_SOURCE_DIR_IMGUI "${SSSVNX_IMGUI_STAGE_DIR}/imgui-src"
            CACHE PATH "Pinned ImGui source staged with the canonical patch" FORCE)
    endif()

    # -------------------------------------------------------------------------
    # libultraship staging (see tools/stage_lus.py).
    #
    # Three checked-in LF patches are applied to a disposable local clone at
    # the exact pin; the pinned checkout is never modified:
    #   * lus-native-uam-isolation.patch is mandatory in every build: it fixes
    #     UAM's private symbol and COMDAT group-signature rename list so UAM
    #     definitions cannot collide with linked libEGL members.
    #   * lus-native-render-fix.patch is mandatory in every build: prim-depth
    #     normalization/flush, independent alpha-vs-blend state, dynamic
    #     blend_color.a alpha-threshold uniform across all four backends/templates.
    #   * lus-native-shader-trace.patch is diagnostic-only: it adds bounded
    #     compile-time-gated shader/prism/cache/UAM/DKSH/GPU stderr markers on
    #     top of the render-fix tree.
    # Production and diagnostic builds use separate default staging directories
    # so the production and diagnostic-trace trees never share state.
    # -------------------------------------------------------------------------
    if(SSSVNX_NATIVE_DIAGNOSTIC)
        set(_sssvnx_lus_stage_default
            "${CMAKE_CURRENT_LIST_DIR}/../../out/native/deps/lus-staged-diag")
    else()
        set(_sssvnx_lus_stage_default
            "${CMAKE_CURRENT_LIST_DIR}/../../out/native/deps/lus-staged-prod")
    endif()
    set(SSSVNX_LUS_STAGE_DIR "${_sssvnx_lus_stage_default}"
        CACHE PATH "Build-owned directory holding the staged libultraship source")
    set(SSSVNX_LUS_ISOLATION_PATCH
        "${CMAKE_CURRENT_LIST_DIR}/patches/lus-native-uam-isolation.patch")
    set(SSSVNX_LUS_ISOLATION_PATCH_SHA256
        "8C4952E9B5EF19E56F84270690FFA7DDBEA65FCBCDD7059BF3790A95D0D997E7")
    set(SSSVNX_LUS_RENDER_PATCH
        "${CMAKE_CURRENT_LIST_DIR}/patches/lus-native-render-fix.patch")
    set(SSSVNX_LUS_RENDER_PATCH_SHA256
        "48BD62F2D84BF7387ABB2F18AE0EC3B3152C5C87D464618A50028A9165089EF9")
    set(SSSVNX_LUS_TRACE_PATCH
        "${CMAKE_CURRENT_LIST_DIR}/patches/lus-native-shader-trace.patch")
    set(SSSVNX_LUS_TRACE_PATCH_SHA256
        "63F0E639C1A06ED88EA00A553EE484B81D5B8C653D108C11D2571E5EA54BC7B3")
    set(SSSVNX_LUS_EFFECTIVE_SRC "${SSSVNX_LIBULTRASHIP_SRC}")
    set(_sssvnx_lus_stage_args
        --git "${GIT_EXECUTABLE}"
        --lus "${SSSVNX_LIBULTRASHIP_SRC}"
        --stage "${SSSVNX_LUS_STAGE_DIR}"
        --lus-pin "${SSSVNX_LUS_PIN}"
        --isolation-patch "${SSSVNX_LUS_ISOLATION_PATCH}"
        --expected-isolation-sha256 "${SSSVNX_LUS_ISOLATION_PATCH_SHA256}"
        --render-patch "${SSSVNX_LUS_RENDER_PATCH}"
        --expected-render-sha256 "${SSSVNX_LUS_RENDER_PATCH_SHA256}")
    if(SSSVNX_NATIVE_DIAGNOSTIC)
        list(APPEND _sssvnx_lus_stage_args
            --trace-patch "${SSSVNX_LUS_TRACE_PATCH}"
            --expected-trace-sha256 "${SSSVNX_LUS_TRACE_PATCH_SHA256}")
    endif()
    execute_process(
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/tools/stage_lus.py"
                ${_sssvnx_lus_stage_args}
        RESULT_VARIABLE _sssvnx_lus_stage_rc
        OUTPUT_VARIABLE _sssvnx_lus_stage_out
        ERROR_VARIABLE _sssvnx_lus_stage_err
    )
    if(NOT _sssvnx_lus_stage_rc EQUAL 0)
        message(FATAL_ERROR "libultraship staging failed (rc=${_sssvnx_lus_stage_rc}):\n"
            "${_sssvnx_lus_stage_out}\n${_sssvnx_lus_stage_err}")
    endif()
    string(STRIP "${_sssvnx_lus_stage_out}" _sssvnx_lus_stage_out)
    message(STATUS "${_sssvnx_lus_stage_out}")
    set(SSSVNX_LUS_EFFECTIVE_SRC "${SSSVNX_LUS_STAGE_DIR}/libultraship-src")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_LIST_DIR}/tools/stage_lus.py"
        "${SSSVNX_LUS_ISOLATION_PATCH}"
        "${SSSVNX_LUS_RENDER_PATCH}"
        "${SSSVNX_LUS_TRACE_PATCH}")

    # Fast3D backend selection, ControlDeck, config/CVars, audio, ImGui and the
    # DKSH cache are libultraship's. Scripting/MPQ stay off; they need
    # TCC/StormLib and dlopen-style loading the port does not use.
    #
    # Two host headers are needed by libultraship's own sources and are supplied
    # by project include paths, not by its CMake:
    #   * switch-sdl2 ships <SDL2/SDL.h>, but the imported SDL2::SDL2 target only
    #     contributes <prefix>/include/SDL2, so the parent <prefix>/include must
    #     be searched as well.
    #   * src/fast/interpreter.cpp includes <dlfcn.h> unconditionally even though
    #     it never calls dlopen; Horizon has no dynamic loader, so the existing
    #     project shim in switch/compat/dlfcn.h is used (same one the legacy
    #     Recompile target uses).
    # Both are directory-scoped so they apply only to the dependency subtree
    # added below, and neither modifies the pinned checkout.
    include_directories(
        "${DEVKITPRO}/portlibs/switch/include"
        "${DEVKITPRO}/libnx/include"
        "${CMAKE_CURRENT_LIST_DIR}/../compat"
    )
    # libultraship links libdeko3d and the portlibs by bare name; both live under
    # the devkitPro prefixes. Scoped to this subtree.
    link_directories(
        "${DEVKITPRO}/libnx/lib"
        "${DEVKITPRO}/portlibs/switch/lib"
    )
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
    add_subdirectory("${SSSVNX_LUS_EFFECTIVE_SRC}" lus EXCLUDE_FROM_ALL)
    if(SSSVNX_NATIVE_DIAGNOSTIC)
        target_compile_definitions(libultraship PRIVATE SSSVNX_NATIVE_SHADER_TRACE=1)
    endif()

    # prism's own CMakeLists does set(CMAKE_CXX_FLAGS "-Wno-narrowing"), which
    # replaces the toolchain's flags for its directory and drops -fPIE. Non-PIC
    # C++ emits const objects with relocations into .rodata, and libnx's
    # `-z text` then rejects the link with "read-only segment has dynamic
    # relocations". Restore position independence on that target only.
    if(TARGET prism)
        set_target_properties(prism PROPERTIES POSITION_INDEPENDENT_CODE ON)
    endif()
    target_sources(sssvnx-native PRIVATE src/lus_platform.cpp src/controller_bridge.cpp)
    target_compile_definitions(sssvnx-native PRIVATE SSSVNX_WITH_LIBULTRASHIP=1)
    target_link_libraries(sssvnx-native PRIVATE libultraship)
    # libultraship always defines ENABLE_OPENGL outside iOS. Fast3dWindow then
    # constructs GfxRenderingAPIOGL even on Switch (the default window backend is
    # FAST3D_SDL_DEKO3D, so the GL path is not taken), and ImGui's OpenGL3 backend
    # also references the loader. switch-glad supplies those symbols and links
    # cleanly under libnx's `-z text`.
    target_link_libraries(sssvnx-native PRIVATE glad)
    # libultraship also defines osVirtualToPhysical (os_vm.cpp) with a 64-bit
    # return. The game's SDK header types it u32, and the project wrapper must
    # stay the fail-closed implementation. Rename libultraship's copy so exactly
    # one strong symbol exists at link time.
    target_compile_definitions(libultraship PRIVATE
        osVirtualToPhysical=lus_osVirtualToPhysical
        osCreateMesgQueue=lus_osCreateMesgQueue
        osSendMesg=lus_osSendMesg
        osRecvMesg=lus_osRecvMesg
        osJamMesg=lus_osJamMesg
        osSetEventMesg=lus_osSetEventMesg
        osPiStartDma=lus_osPiStartDma
        osCreatePiManager=lus_osCreatePiManager
        osContInit=lus_osContInit
        osContStartReadData=lus_osContStartReadData
        osContGetReadData=lus_osContGetReadData
    )
endif()

if(SSSVNX_NATIVE_LINK_GAME)
    if(NOT SSSVNX_NATIVE_LUS)
        message(FATAL_ERROR
            "SSSVNX_NATIVE_LINK_GAME=ON needs the libultraship renderer "
            "(SSSVNX_NATIVE_LUS=ON): the graphics submission hook is Fast3D.")
    endif()
    target_link_libraries(sssvnx-native PRIVATE sssvnx_game)
    # Static-library resolution order: the game archive is after libultraship
    # and the compat archive, so both are named again after it. Otherwise a
    # game reference to osRecvMesg or osViModeTable is never seen by the
    # archive scan.
    target_link_libraries(sssvnx-native PRIVATE libultraship)
    target_link_libraries(sssvnx-native PRIVATE sssvnx_libultra_compat)
    target_sources(sssvnx-native PRIVATE src/game_glue.cpp)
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
if(SSSVNX_NATIVE_LUS)
    if(SSSVNX_NATIVE_DIAGNOSTIC)
        set(_sssvnx_expect_trace on)
    else()
        set(_sssvnx_expect_trace off)
    endif()
    add_custom_command(TARGET sssvnx-native POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E env "PYTHONIOENCODING=utf-8"
                "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/tools/audit_uam_isolation.py"
                --build-dir "${CMAKE_BINARY_DIR}"
                --bin-dir "${DEVKITPRO}/devkitA64/bin"
                --expect-trace "${_sssvnx_expect_trace}"
        COMMENT "Auditing UAM symbol/COMDAT isolation"
        VERBATIM
    )
endif()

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
set(SSSVNX_NATIVE_ICON "${CMAKE_CURRENT_LIST_DIR}/../../assets/logo/sssv-nx-icon.jpg")
if(NOT EXISTS "${SSSVNX_NATIVE_ICON}")
    message(FATAL_ERROR
        "native icon missing: ${SSSVNX_NATIVE_ICON}. "
        "Generate it with tools/brand/make_logo.py.")
endif()
# Visible identity shown by Horizon (home menu): project name sssv-nx, author
# Hellsing. The build variant stays in the display version. nacptool's
# argument order is <name> <author> <version> <outfile>; the old invocation
# passed the short description in the author position.
set(SSSVNX_NATIVE_NACP_TITLE "sssv-nx")
set(SSSVNX_NATIVE_NACP_AUTHOR "Hellsing")
if(SSSVNX_NATIVE_LINK_GAME)
    if(SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC)
        set(SSSVNX_NATIVE_NACP_VERSION "0.1.0-m04a-bootdiag")
    elseif(SSSVNX_NATIVE_DIAGNOSTIC)
        set(SSSVNX_NATIVE_NACP_VERSION "0.1.0-m04a-diag")
    else()
        set(SSSVNX_NATIVE_NACP_VERSION "0.1.0-m04a")
    endif()
else()
    if(SSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC)
        set(SSSVNX_NATIVE_NACP_VERSION "0.1.0-m04a-bootdiag")
    elseif(SSSVNX_NATIVE_DIAGNOSTIC)
        set(SSSVNX_NATIVE_NACP_VERSION "0.1.0-m04a-diag")
    else()
        set(SSSVNX_NATIVE_NACP_VERSION "0.1.0-m04a")
    endif()
endif()
# One canonical output NRO. Every test and production deployment overwrites
# /switch/sssv-game/sssv-nx.nro on the console (see tools/hil policy).
add_custom_command(TARGET sssvnx-native POST_BUILD
    COMMAND "${NX_NACPTOOL_EXE}" --create
            "${SSSVNX_NATIVE_NACP_TITLE}"
            "${SSSVNX_NATIVE_NACP_AUTHOR}"
            "${SSSVNX_NATIVE_NACP_VERSION}"
            "${SSSVNX_NATIVE_NACP}"
    COMMAND "${NX_ELF2NRO_EXE}" "$<TARGET_FILE:sssvnx-native>"
            "${CMAKE_BINARY_DIR}/sssv-nx.nro"
            "--nacp=${SSSVNX_NATIVE_NACP}"
            "--icon=${SSSVNX_NATIVE_ICON}"
    BYPRODUCTS "${CMAKE_BINARY_DIR}/sssv-nx.nro" "${SSSVNX_NATIVE_NACP}"
    COMMENT "Creating sssv-nx native NRO"
    VERBATIM
)
