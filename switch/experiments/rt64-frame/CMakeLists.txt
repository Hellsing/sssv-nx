cmake_minimum_required(VERSION 3.20)

project(sssvnx-rt64-frame LANGUAGES C CXX)

# M03-T05b isolated target: the genuine pinned RT64 renderer (9166076) and its
# plume Vulkan backend on Horizon, with the loaderless Option P ICD, a synthetic
# F3DEX display list, VI presentation and a GPU readback oracle.
#
# The shared `sssvnx_t05b_rt64` library is the pinned RT64 core plus the plume
# Vulkan backend. `rt64-frame` drives RT64 directly (T05b presentation/pipeline
# evidence). `rt64-runtime` (optional) drives RT64 through the genuine
# N64ModernRuntime `RendererContext` adapter.
#
# Requires:
#   DEVKITPRO                   devkitPro root
#   SSSVNX_RT64_STAGED_DIR      out/rt64-frame/src produced by
#                               tools/m03/t05b/stage_rt64.py
#   SSSVNX_RT64_SHADER_DIR      <upstream>/build-m02/src (pinned *.spirv.h)
#   SSSVNX_NVK_SDK              prefix with include/vulkan and lib/libvulkan.a
#   SSSVNX_NVK_COMPAT_INCLUDE   include root that supplies vk_video/
#   SSSVNX_DXC                  pinned RT64 dxc.exe
#   SSSVNX_ULTRAMODERN_LIB      libsssvnx_ultramodern.a (runtime target only)

if(NOT DEFINED DEVKITPRO)
    message(FATAL_ERROR "DEVKITPRO must point at the devkitPro root")
endif()

set(SSSVNX_RT64_STAGED_DIR "" CACHE PATH "Patched RT64 source copy (tools/m03/t05b/stage_rt64.py)")
if(NOT EXISTS "${SSSVNX_RT64_STAGED_DIR}/hle/rt64_application.cpp")
    message(FATAL_ERROR "SSSVNX_RT64_STAGED_DIR is not a staged RT64 src tree: '${SSSVNX_RT64_STAGED_DIR}'")
endif()

set(SSSVNX_RT64_PIN "9166076c81de25c45b6f87eda32c83a4e627d0b2" CACHE STRING "Pinned RT64 revision")
file(READ "${SSSVNX_RT64_STAGED_DIR}/.sssvnx-stage.json" SSSVNX_STAGE_JSON)
string(JSON SSSVNX_STAGED_PIN GET "${SSSVNX_STAGE_JSON}" rt64_pin)
if(NOT SSSVNX_STAGED_PIN STREQUAL SSSVNX_RT64_PIN)
    message(FATAL_ERROR "Staged RT64 pin is '${SSSVNX_STAGED_PIN}', expected '${SSSVNX_RT64_PIN}'")
endif()

set(SSSVNX_RT64_SHADER_DIR "" CACHE PATH "Directory containing pinned shaders/*.spirv.h")
if(NOT EXISTS "${SSSVNX_RT64_SHADER_DIR}/shaders/TextureDecodeCS.hlsl.spirv.h")
    message(FATAL_ERROR "SSSVNX_RT64_SHADER_DIR does not contain shaders/TextureDecodeCS.hlsl.spirv.h")
endif()

set(SSSVNX_NVK_SDK "" CACHE PATH "Mesa NVK prefix (include/vulkan, lib/libvulkan.a)")
if(NOT EXISTS "${SSSVNX_NVK_SDK}/lib/libvulkan.a")
    message(FATAL_ERROR "SSSVNX_NVK_SDK does not contain lib/libvulkan.a: '${SSSVNX_NVK_SDK}'")
endif()
if(NOT EXISTS "${SSSVNX_NVK_SDK}/include/vulkan/vulkan.h")
    message(FATAL_ERROR "SSSVNX_NVK_SDK does not contain include/vulkan/vulkan.h")
endif()

set(SSSVNX_NVK_COMPAT_INCLUDE "" CACHE PATH "Optional include root that supplies vk_video/")
if(NOT EXISTS "${SSSVNX_NVK_SDK}/include/vk_video" AND NOT SSSVNX_NVK_COMPAT_INCLUDE)
    message(FATAL_ERROR "SSSVNX_NVK_SDK omits include/vk_video; set SSSVNX_NVK_COMPAT_INCLUDE")
endif()

set(SSSVNX_DXC "" CACHE FILEPATH "Pinned RT64 dxc.exe")
if(NOT EXISTS "${SSSVNX_DXC}")
    message(FATAL_ERROR "SSSVNX_DXC does not exist: '${SSSVNX_DXC}'")
endif()

set(SSSVNX_ULTRAMODERN_LIB "" CACHE FILEPATH "libsssvnx_ultramodern.a for the runtime target")
set(SSSVNX_N64_RUNTIME "${CMAKE_CURRENT_SOURCE_DIR}/../../../../SSSV-upstream/lib/N64ModernRuntime" CACHE PATH "Pinned N64ModernRuntime checkout")
option(SSSVNX_T05B_RUNTIME "Build the N64ModernRuntime RendererContext target" OFF)

find_package(Python3 COMPONENTS Interpreter REQUIRED)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)

set(SSSVNX_ARCH_FLAGS -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE -ftls-model=local-exec)
set(SSSVNX_PROBE_ID "rt64-frame-1" CACHE STRING "Build identity recorded by the target")
option(SSSVNX_T05B_TRACE "Enable the T05b display-list/RSP diagnostic traces" OFF)

set(RT64 "${SSSVNX_RT64_STAGED_DIR}")
set(BACKEND "${SSSVNX_RT64_STAGED_DIR}/../backend")
if(NOT EXISTS "${BACKEND}/plume_vulkan.cpp")
    message(FATAL_ERROR "Staged backend missing: run tools/m03/t05b/stage_rt64.py")
endif()

# --- Patched TextureDecodeCS (T05b P0) -------------------------------------
set(SHADER_GEN_DIR "${CMAKE_BINARY_DIR}/generated")
add_custom_command(
    OUTPUT "${SHADER_GEN_DIR}/shaders/TextureDecodeCS.hlsl.spirv.c"
           "${SHADER_GEN_DIR}/shaders/TextureDecodeCS.hlsl.spirv.h"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${SHADER_GEN_DIR}/shaders"
    COMMAND "${SSSVNX_DXC}" -spirv -fspv-target-env=vulkan1.0 -fvk-use-dx-layout
            "-I${RT64}" "-I${RT64}/shaders" -E CSMain -T cs_6_3
            "${CMAKE_CURRENT_SOURCE_DIR}/shaders/TextureDecodeCS.hlsl"
            /Fo "${SHADER_GEN_DIR}/shaders/TextureDecodeCS.spv"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../../../tools/m03/t05b/gen_spirv_c.py"
            "${SHADER_GEN_DIR}/shaders/TextureDecodeCS.spv" TextureDecodeCSBlobSPIRV
            "${SHADER_GEN_DIR}/shaders/TextureDecodeCS.hlsl.spirv.c"
            "${SHADER_GEN_DIR}/shaders/TextureDecodeCS.hlsl.spirv.h"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/TextureDecodeCS.hlsl"
            "${CMAKE_CURRENT_SOURCE_DIR}/../../../tools/m03/t05b/gen_spirv_c.py"
            "${SSSVNX_DXC}"
    COMMENT "Compiling the corrected TextureDecodeCS storage-image format"
    VERBATIM
)

# --- RT64 renderer translation units ---------------------------------------
# The 81-unit in-scope set from docs/m03/t05/compile-matrix.md, minus
# hle/rt64_application_window.cpp (replaced by the Switch implementation), plus
# the two lightweight debugger units whose symbols State::updateScreen uses.
set(RT64_SOURCES
    ${RT64}/common/rt64_common.cpp
    ${RT64}/common/rt64_dynamic_libraries.cpp
    ${RT64}/common/rt64_elapsed_timer.cpp
    ${RT64}/common/rt64_emulator_configuration.cpp
    ${RT64}/common/rt64_enhancement_configuration.cpp
    ${RT64}/common/rt64_filesystem_zip.cpp
    ${RT64}/common/rt64_load_types.cpp
    ${RT64}/common/rt64_mapped_file.cpp
    ${RT64}/common/rt64_math.cpp
    ${RT64}/common/rt64_profiling_timer.cpp
    ${RT64}/common/rt64_replacement_database.cpp
    ${RT64}/common/rt64_thread.cpp
    ${RT64}/common/rt64_timer.cpp
    ${RT64}/common/rt64_user_configuration.cpp
    ${RT64}/common/rt64_user_paths.cpp
    ${RT64}/gbi/rt64_gbi.cpp
    ${RT64}/gbi/rt64_gbi_extended.cpp
    ${RT64}/gbi/rt64_gbi_f3d.cpp
    ${RT64}/gbi/rt64_gbi_f3dex.cpp
    ${RT64}/gbi/rt64_gbi_f3dex2.cpp
    ${RT64}/gbi/rt64_gbi_f3dgolden.cpp
    ${RT64}/gbi/rt64_gbi_f3dpd.cpp
    ${RT64}/gbi/rt64_gbi_f3dwave.cpp
    ${RT64}/gbi/rt64_gbi_f3dzex2.cpp
    ${RT64}/gbi/rt64_gbi_l3dex2.cpp
    ${RT64}/gbi/rt64_gbi_rdp.cpp
    ${RT64}/gbi/rt64_gbi_s2d.cpp
    ${RT64}/gbi/rt64_gbi_s2dex.cpp
    ${RT64}/gbi/rt64_gbi_s2dex2.cpp
    ${RT64}/hle/rt64_application.cpp
    ${RT64}/hle/rt64_color_converter.cpp
    ${RT64}/hle/rt64_command_warning.cpp
    ${RT64}/hle/rt64_draw_call.cpp
    ${RT64}/hle/rt64_framebuffer.cpp
    ${RT64}/hle/rt64_framebuffer_changes.cpp
    ${RT64}/hle/rt64_framebuffer_manager.cpp
    ${RT64}/hle/rt64_framebuffer_pair.cpp
    ${RT64}/hle/rt64_framebuffer_storage.cpp
    ${RT64}/hle/rt64_game_frame.cpp
    ${RT64}/hle/rt64_interpreter.cpp
    ${RT64}/hle/rt64_light_manager.cpp
    ${RT64}/hle/rt64_present_queue.cpp
    ${RT64}/hle/rt64_projection.cpp
    ${RT64}/hle/rt64_rdp.cpp
    ${RT64}/hle/rt64_rdp_tmem.cpp
    ${RT64}/hle/rt64_rigid_body.cpp
    ${RT64}/hle/rt64_rsp.cpp
    ${RT64}/hle/rt64_state.cpp
    ${RT64}/hle/rt64_vi.cpp
    ${RT64}/hle/rt64_workload.cpp
    ${RT64}/hle/rt64_workload_queue.cpp
    ${RT64}/preset/rt64_preset.cpp
    ${RT64}/preset/rt64_preset_draw_call.cpp
    ${RT64}/preset/rt64_preset_light.cpp
    ${RT64}/preset/rt64_preset_material.cpp
    ${RT64}/preset/rt64_preset_scene.cpp
    ${RT64}/render/rt64_buffer_uploader.cpp
    ${RT64}/render/rt64_framebuffer_renderer.cpp
    ${RT64}/render/rt64_geometry_mode.cpp
    ${RT64}/render/rt64_look_at_processor.cpp
    ${RT64}/render/rt64_native_target.cpp
    ${RT64}/render/rt64_optimus.cpp
    ${RT64}/render/rt64_projection_processor.cpp
    ${RT64}/render/rt64_raster_shader.cpp
    ${RT64}/render/rt64_raster_shader_cache.cpp
    ${RT64}/render/rt64_render_target.cpp
    ${RT64}/render/rt64_render_target_manager.cpp
    ${RT64}/render/rt64_render_worker.cpp
    ${RT64}/render/rt64_rsp_processor.cpp
    ${RT64}/render/rt64_shader_common.cpp
    ${RT64}/render/rt64_shader_compiler.cpp
    ${RT64}/render/rt64_shader_library.cpp
    ${RT64}/render/rt64_texture_cache.cpp
    ${RT64}/render/rt64_tile_processor.cpp
    ${RT64}/render/rt64_transform_processor.cpp
    ${RT64}/render/rt64_upscaler.cpp
    ${RT64}/render/rt64_vertex_processor.cpp
    ${RT64}/render/rt64_vi_renderer.cpp
    ${RT64}/rhi/rt64_render_hooks.cpp
    ${RT64}/shared/rt64_hlsl_json.cpp
    ${RT64}/gui/rt64_camera_controller.cpp
    ${RT64}/gui/rt64_debugger_inspector.cpp
    ${RT64}/contrib/imgui/imgui.cpp
    ${RT64}/contrib/imgui/imgui_draw.cpp
    ${RT64}/contrib/imgui/imgui_tables.cpp
    ${RT64}/contrib/imgui/imgui_widgets.cpp
    ${RT64}/contrib/re-spirv/re-spirv.cpp
    ${RT64}/contrib/miniz/miniz.c
    ${RT64}/contrib/xxHash/xxhash.c
)

# zstd decompression only (texture-pack zip reading).
file(GLOB ZSTD_COMMON ${RT64}/contrib/zstd/lib/common/*.c)
file(GLOB ZSTD_DECOMPRESS ${RT64}/contrib/zstd/lib/decompress/*.c)

# The 56 pinned SPIR-V blobs. TextureDecodeCS is regenerated above with the
# corrected storage-image format; every other blob is the pinned build output.
file(GLOB PINNED_SHADER_SOURCES "${SSSVNX_RT64_SHADER_DIR}/shaders/*.hlsl.spirv.c")
list(FILTER PINNED_SHADER_SOURCES EXCLUDE REGEX "TextureDecodeCS")
set_source_files_properties(${PINNED_SHADER_SOURCES} PROPERTIES LANGUAGE C)

# --- Shared pinned RT64 core ------------------------------------------------
add_library(sssvnx_t05b_rt64 STATIC
    "${BACKEND}/plume_vulkan.cpp"
    "${SHADER_GEN_DIR}/shaders/TextureDecodeCS.hlsl.spirv.c"
    src/switch_window.cpp
    src/plume_capture.cpp
    src/synthetic_content.cpp
    src/t05b_probe.cpp
    ${RT64_SOURCES}
    ${ZSTD_COMMON}
    ${ZSTD_DECOMPRESS}
    ${PINNED_SHADER_SOURCES}
)

target_compile_definitions(sssvnx_t05b_rt64 PRIVATE
    __SWITCH__=1
    NDEBUG=1
    _GNU_SOURCE=1
    HLSL_CPU=1
    FFX_GCC=1
    IMGUI_IMPL_VULKAN_NO_PROTOTYPES=1
    VK_USE_PLATFORM_VI_NN=1
    SSSVNX_T05B_PROBE=1
)

if(SSSVNX_T05B_TRACE)
    target_compile_definitions(sssvnx_t05b_rt64 PRIVATE SSSVNX_T05B_TRACE=1)
endif()

target_include_directories(sssvnx_t05b_rt64 PRIVATE
    "${SHADER_GEN_DIR}"                 # corrected TextureDecodeCS header
    "${SSSVNX_RT64_SHADER_DIR}"         # pinned 56 shader headers
    "${BACKEND}"                        # backend + paired superset interface
    "${CMAKE_CURRENT_SOURCE_DIR}/src"   # T05b probe header
    "${CMAKE_CURRENT_SOURCE_DIR}/../../thirdparty/plume"  # superset interface
    "${RT64}"
    "${RT64}/contrib"
    "${RT64}/contrib/plume"
    "${RT64}/contrib/plume/contrib/volk"
    "${RT64}/contrib/plume/contrib/VulkanMemoryAllocator/include"
    "${RT64}/contrib/hlslpp/include"
    "${RT64}/contrib/imgui"
    "${RT64}/contrib/mupen64plus-core/src/api"
    "${RT64}/contrib/nativefiledialog-extended/src/include"
    "${RT64}/contrib/zstd/lib"
    "${RT64}/contrib/re-spirv"
    "${RT64}/contrib/re-spirv/external/SPIRV-Headers/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../compat"
    "${SSSVNX_NVK_SDK}/include"
    "${DEVKITPRO}/libnx/include"
    "${DEVKITPRO}/portlibs/switch/include"
)
if(SSSVNX_NVK_COMPAT_INCLUDE)
    target_include_directories(sssvnx_t05b_rt64 PRIVATE "${SSSVNX_NVK_COMPAT_INCLUDE}")
endif()

target_compile_options(sssvnx_t05b_rt64 PRIVATE
    ${SSSVNX_ARCH_FLAGS}
    -fPIC
    -O2 -g -Wall -Wno-unused-parameter
    -ffunction-sections -fdata-sections
    -pthread
)

# --- Shared executable setup ------------------------------------------------
function(sssvnx_configure_t05b_target target probe_id)
    target_compile_definitions(${target} PRIVATE
        __SWITCH__=1
        NDEBUG=1
        _GNU_SOURCE=1
        HLSL_CPU=1
        FFX_GCC=1
        IMGUI_IMPL_VULKAN_NO_PROTOTYPES=1
        VK_USE_PLATFORM_VI_NN=1
        SSSVNX_PROBE_ID="${probe_id}"
        SSSVNX_T05B_PROBE=1
    )
    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${SHADER_GEN_DIR}"
        "${SSSVNX_RT64_SHADER_DIR}"
        "${BACKEND}"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../thirdparty/plume"
        "${RT64}"
        "${RT64}/contrib"
        "${RT64}/contrib/plume"
        "${RT64}/contrib/hlslpp/include"
        "${RT64}/contrib/imgui"
        "${RT64}/contrib/re-spirv/external/SPIRV-Headers/include"
        "${SSSVNX_NVK_SDK}/include"
        "${DEVKITPRO}/libnx/include"
        "${DEVKITPRO}/portlibs/switch/include"
    )
    if(SSSVNX_NVK_COMPAT_INCLUDE)
        target_include_directories(${target} PRIVATE "${SSSVNX_NVK_COMPAT_INCLUDE}")
    endif()
    target_compile_options(${target} PRIVATE
        ${SSSVNX_ARCH_FLAGS}
        -O2 -g -Wall -Wno-unused-parameter
        -ffunction-sections -fdata-sections
        -pthread
    )
    target_link_directories(${target} PRIVATE
        "${SSSVNX_NVK_SDK}/lib"
        "${DEVKITPRO}/libnx/lib"
        "${DEVKITPRO}/portlibs/switch/lib"
    )
    target_link_options(${target} PRIVATE
        ${SSSVNX_ARCH_FLAGS}
        -specs=${DEVKITPRO}/libnx/switch.specs
        -Wl,-u,vk_icdGetInstanceProcAddr
        -Wl,--gc-sections
        -Wl,-Map=${CMAKE_BINARY_DIR}/${target}.map
        -pthread
    )
    # The driver is linked by absolute path so an older libvulkan.a cannot
    # shadow the verified SDK. Listed twice for archive rescanning.
    target_link_libraries(${target} PRIVATE
        sssvnx_t05b_rt64
        "${SSSVNX_NVK_SDK}/lib/libvulkan.a"
        "${SSSVNX_NVK_SDK}/lib/libvulkan.a"
        nx stdc++ m
    )
    find_library(SSSVNX_Z_LIB NAMES z PATHS "${DEVKITPRO}/portlibs/switch/lib" NO_DEFAULT_PATH)
    if(SSSVNX_Z_LIB)
        target_link_libraries(${target} PRIVATE "${SSSVNX_Z_LIB}")
    endif()
endfunction()

if(NOT NX_NACPTOOL_EXE)
    find_program(NX_NACPTOOL_EXE NAMES nacptool HINTS "${DEVKITPRO}/tools/bin" NO_CMAKE_FIND_ROOT_PATH)
endif()
if(NOT NX_ELF2NRO_EXE)
    find_program(NX_ELF2NRO_EXE NAMES elf2nro HINTS "${DEVKITPRO}/tools/bin" NO_CMAKE_FIND_ROOT_PATH)
endif()
if(NOT NX_NACPTOOL_EXE OR NOT NX_ELF2NRO_EXE)
    message(FATAL_ERROR "devkitPro NRO tools not found under ${DEVKITPRO}/tools/bin")
endif()

function(sssvnx_add_nro target title version)
    set(nacp "${CMAKE_BINARY_DIR}/${target}.nacp")
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND "${NX_NACPTOOL_EXE}" --create "${title}" "SSSVRecomp-NX" "${version}" "${nacp}"
        COMMAND "${NX_ELF2NRO_EXE}" "$<TARGET_FILE:${target}>" "${CMAKE_BINARY_DIR}/${target}.nro" "--nacp=${nacp}"
        BYPRODUCTS "${CMAKE_BINARY_DIR}/${target}.nro" "${nacp}"
        COMMENT "Creating the T05b ${target} NRO"
        VERBATIM
    )
endfunction()

# --- Direct RT64 frame target ----------------------------------------------
add_executable(rt64-frame
    src/main.cpp
    src/frame_driver.cpp
)
sssvnx_configure_t05b_target(rt64-frame "${SSSVNX_PROBE_ID}")
sssvnx_add_nro(rt64-frame "SSSVRecomp-NX T05b frame" "0.1.0-rt64frame")

# --- Runtime RendererContext target ----------------------------------------
if(SSSVNX_T05B_RUNTIME)
    if(NOT EXISTS "${SSSVNX_ULTRAMODERN_LIB}")
        message(FATAL_ERROR "SSSVNX_ULTRAMODERN_LIB does not exist: '${SSSVNX_ULTRAMODERN_LIB}'")
    endif()
    if(NOT EXISTS "${SSSVNX_N64_RUNTIME}/ultramodern/include/ultramodern/renderer_context.hpp")
        message(FATAL_ERROR "SSSVNX_N64_RUNTIME does not point at N64ModernRuntime: '${SSSVNX_N64_RUNTIME}'")
    endif()

    add_executable(rt64-runtime
        src/runtime_main.cpp
        src/runtime_driver.cpp
        src/runtime_adapter.cpp
        src/runtime_glue.cpp
    )
    sssvnx_configure_t05b_target(rt64-runtime "rt64-runtime-1")
    set_target_properties(rt64-runtime PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    target_include_directories(rt64-runtime PRIVATE
        "${SSSVNX_N64_RUNTIME}/ultramodern/include"
        "${SSSVNX_N64_RUNTIME}/thirdparty"
        "${SSSVNX_N64_RUNTIME}/thirdparty/concurrentqueue"
        "${SSSVNX_N64_RUNTIME}/thirdparty/sse2neon"
    )
    target_link_libraries(rt64-runtime PRIVATE
        "${SSSVNX_ULTRAMODERN_LIB}"
    )
    sssvnx_add_nro(rt64-runtime "SSSVRecomp-NX T05b runtime" "0.1.0-rt64runtime")
endif()
