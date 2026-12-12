cmake_minimum_required(VERSION 3.20)

# SSSVRecomp-NX T06b/T06c - native SSSV application.
#
# This target links the locally generated SSSV functions, the pinned
# N64ModernRuntime (librecomp + ultramodern), the pinned RT64 renderer on the
# plume Vulkan backend, the loaderless Option P NVK ICD and the project-owned
# Horizon bootstrap. It is a local experimental artifact: no ROM, generated
# game code, NRO or driver binary is committed.

if(NOT DEFINED DEVKITPRO)
    message(FATAL_ERROR "DEVKITPRO must point at the devkitPro root")
endif()

set(SSSVNX_UPSTREAM "${CMAKE_CURRENT_SOURCE_DIR}/../../../SSSV-upstream" CACHE PATH "Pinned SSSV_Recomp checkout")
if(NOT EXISTS "${SSSVNX_UPSTREAM}/RecompiledFuncs/funcs_0.c")
    message(FATAL_ERROR "SSSVNX_UPSTREAM does not contain the generated SSSV functions: '${SSSVNX_UPSTREAM}'")
endif()
if(NOT EXISTS "${SSSVNX_UPSTREAM}/RecompiledPatches/patches_bin.h")
    message(FATAL_ERROR "SSSVNX_UPSTREAM does not contain the generated SSSV patches: '${SSSVNX_UPSTREAM}'")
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

set(SSSVNX_GAME_BUILD_ID "t06-native-1" CACHE STRING "Build identity recorded by the game target")
option(SSSVNX_T06_TRACE "Compile the T06 submit/present trace into this diagnostic build" OFF)

find_package(Python3 COMPONENTS Interpreter REQUIRED)

set(CMAKE_C_STANDARD 17)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)

set(SSSVNX_ARCH_FLAGS -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE -ftls-model=local-exec)
set(RT64 "${SSSVNX_RT64_STAGED_DIR}")
set(BACKEND "${SSSVNX_RT64_STAGED_DIR}/../backend")
if(NOT EXISTS "${BACKEND}/plume_vulkan.cpp")
    message(FATAL_ERROR "Staged backend missing: run tools/m03/t05b/stage_rt64.py")
endif()

# --- Corrected TextureDecodeCS (T05b P0) -----------------------------------
set(SHADER_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_custom_command(
    OUTPUT "${SHADER_GEN_DIR}/shaders/TextureDecodeCS.hlsl.spirv.c"
           "${SHADER_GEN_DIR}/shaders/TextureDecodeCS.hlsl.spirv.h"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${SHADER_GEN_DIR}/shaders"
    COMMAND "${SSSVNX_DXC}" -spirv -fspv-target-env=vulkan1.0 -fvk-use-dx-layout
            "-I${RT64}" "-I${RT64}/shaders" -E CSMain -T cs_6_3
            "${CMAKE_CURRENT_SOURCE_DIR}/shaders/TextureDecodeCS.hlsl"
            /Fo "${SHADER_GEN_DIR}/shaders/TextureDecodeCS.spv"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/m03/t05b/gen_spirv_c.py"
            "${SHADER_GEN_DIR}/shaders/TextureDecodeCS.spv" TextureDecodeCSBlobSPIRV
            "${SHADER_GEN_DIR}/shaders/TextureDecodeCS.hlsl.spirv.c"
            "${SHADER_GEN_DIR}/shaders/TextureDecodeCS.hlsl.spirv.h"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/TextureDecodeCS.hlsl"
            "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/m03/t05b/gen_spirv_c.py"
            "${SSSVNX_DXC}"
    COMMENT "Compiling the corrected TextureDecodeCS storage-image format"
    VERBATIM
)

# --- RT64 renderer translation units ---------------------------------------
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

file(GLOB ZSTD_COMMON ${RT64}/contrib/zstd/lib/common/*.c)
file(GLOB ZSTD_DECOMPRESS ${RT64}/contrib/zstd/lib/decompress/*.c)

file(GLOB PINNED_SHADER_SOURCES "${SSSVNX_RT64_SHADER_DIR}/shaders/*.hlsl.spirv.c")
list(FILTER PINNED_SHADER_SOURCES EXCLUDE REGEX "TextureDecodeCS")
set_source_files_properties(${PINNED_SHADER_SOURCES} PROPERTIES LANGUAGE C)

add_library(sssvnx_game_rt64 STATIC
    "${BACKEND}/plume_vulkan.cpp"
    "${SHADER_GEN_DIR}/shaders/TextureDecodeCS.hlsl.spirv.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/switch_window.cpp"
    ${RT64_SOURCES}
    ${ZSTD_COMMON}
    ${ZSTD_DECOMPRESS}
    ${PINNED_SHADER_SOURCES}
)

set_target_properties(sssvnx_game_rt64 PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_compile_definitions(sssvnx_game_rt64 PRIVATE
    __SWITCH__=1
    NDEBUG=1
    _GNU_SOURCE=1
    HLSL_CPU=1
    FFX_GCC=1
    IMGUI_IMPL_VULKAN_NO_PROTOTYPES=1
    VK_USE_PLATFORM_VI_NN=1
)
if(SSSVNX_T06_TRACE)
    target_compile_definitions(sssvnx_game_rt64 PRIVATE SSSVNX_T06_TRACE=1)
    target_include_directories(sssvnx_game_rt64 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
endif()
target_include_directories(sssvnx_game_rt64 PRIVATE
    "${SHADER_GEN_DIR}"
    "${SSSVNX_RT64_SHADER_DIR}"
    "${BACKEND}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/plume"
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
    "${CMAKE_CURRENT_SOURCE_DIR}/../compat"
    "${SSSVNX_NVK_SDK}/include"
    "${DEVKITPRO}/libnx/include"
    "${DEVKITPRO}/portlibs/switch/include"
)
if(SSSVNX_NVK_COMPAT_INCLUDE)
    target_include_directories(sssvnx_game_rt64 PRIVATE "${SSSVNX_NVK_COMPAT_INCLUDE}")
endif()
target_compile_options(sssvnx_game_rt64 PRIVATE
    ${SSSVNX_ARCH_FLAGS}
    -fPIC
    -O2 -g -Wall -Wno-unused-parameter
    -ffunction-sections -fdata-sections
    -pthread
)

# --- Locally generated SSSV functions --------------------------------------
set(GAME_INCLUDE_DIRS
    "${SSSVNX_UPSTREAM}/include"
    "${SSSVNX_UPSTREAM}/RecompiledFuncs"
    "${SSSVNX_UPSTREAM}/RecompiledPatches"
    "${SSSVNX_UPSTREAM}/lib/N64ModernRuntime/ultramodern/include"
    "${SSSVNX_UPSTREAM}/lib/N64ModernRuntime/librecomp/include"
    "${SSSVNX_UPSTREAM}/lib/N64ModernRuntime/librecomp/include/librecomp"
    "${SSSVNX_UPSTREAM}/lib/N64ModernRuntime/N64Recomp/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../compat"
)

file(GLOB FUNC_C_SOURCES "${SSSVNX_UPSTREAM}/RecompiledFuncs/*.c")
add_library(sssvnx_game_funcs STATIC ${FUNC_C_SOURCES} "${SSSVNX_UPSTREAM}/RecompiledFuncs/lookup.cpp")
target_include_directories(sssvnx_game_funcs PRIVATE ${GAME_INCLUDE_DIRS})
target_compile_definitions(sssvnx_game_funcs PRIVATE
    __SWITCH__=1
    NDEBUG=1
    _GNU_SOURCE=1
    osViSetXScale_recomp=sssv_osViSetXScale_recomp
    osViSetYScale_recomp=sssv_osViSetYScale_recomp
)
target_compile_options(sssvnx_game_funcs PRIVATE
    ${SSSVNX_ARCH_FLAGS}
    -fPIC
    -O2 -g
    -fno-strict-aliasing
    -Wno-unused-variable
    -Wno-implicit-function-declaration
    -ffunction-sections -fdata-sections
)
set_source_files_properties("${SSSVNX_UPSTREAM}/RecompiledFuncs/lookup.cpp" PROPERTIES LANGUAGE CXX)

# --- Generated patches -----------------------------------------------------
add_library(sssvnx_game_patches STATIC
    "${SSSVNX_UPSTREAM}/RecompiledPatches/patches.c"
    "${SSSVNX_UPSTREAM}/RecompiledPatches/patches_bin.c"
)
target_include_directories(sssvnx_game_patches PRIVATE ${GAME_INCLUDE_DIRS})
target_compile_definitions(sssvnx_game_patches PRIVATE
    __SWITCH__=1
    NDEBUG=1
    _GNU_SOURCE=1
)
target_compile_options(sssvnx_game_patches PRIVATE
    ${SSSVNX_ARCH_FLAGS}
    -fPIC
    -O2 -g
    -fno-strict-aliasing
    -Wno-unused-variable
    -Wno-implicit-function-declaration
    -ffunction-sections -fdata-sections
)

# --- Native executable -----------------------------------------------------
add_executable(sssvnx-game
    src/main.cpp
    src/native_input.cpp
    src/nx_log.cpp
    src/recompui_shim.cpp
    src/runtime_adapter.cpp
    src/runtime_glue.cpp
    src/plume_capture.cpp
    src/save_path.cpp
    src/mem_fixture/mem_probe_core.cpp
    "${SSSVNX_UPSTREAM}/src/main/register_overlays.cpp"
    "${SSSVNX_UPSTREAM}/src/main/register_patches.cpp"
    "${SSSVNX_UPSTREAM}/src/game/recomp_api.cpp"
    "${SSSVNX_UPSTREAM}/src/game/trophy_collision_patch.cpp"
    "${SSSVNX_UPSTREAM}/src/game/sssv_log.cpp"
    "${SSSVNX_UPSTREAM}/rsp/aspMain.cpp"
)

target_compile_definitions(sssvnx-game PRIVATE
    __SWITCH__=1
    NDEBUG=1
    _GNU_SOURCE=1
    HLSL_CPU=1
    FFX_GCC=1
    IMGUI_IMPL_VULKAN_NO_PROTOTYPES=1
    VK_USE_PLATFORM_VI_NN=1
    SSSVNX_GAME_BUILD_ID="${SSSVNX_GAME_BUILD_ID}"
)

if(SSSVNX_T06_TRACE)
    target_sources(sssvnx-game PRIVATE src/t06_trace.cpp)
    target_compile_definitions(sssvnx-game PRIVATE SSSVNX_T06_TRACE=1)
endif()

target_include_directories(sssvnx-game PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    ${GAME_INCLUDE_DIRS}
    "${SSSVNX_UPSTREAM}/lib/N64ModernRuntime/thirdparty"
    "${SSSVNX_UPSTREAM}/lib/N64ModernRuntime/thirdparty/concurrentqueue"
    "${SSSVNX_UPSTREAM}/lib/N64ModernRuntime/thirdparty/o1heap"
    "${SSSVNX_UPSTREAM}/lib/N64ModernRuntime/thirdparty/o1heap/o1heap"
    "${SSSVNX_UPSTREAM}/lib/N64ModernRuntime/thirdparty/sse2neon"
    "${SSSVNX_UPSTREAM}/lib/N64ModernRuntime/N64Recomp/lib/rabbitizer/include"
    "${SSSVNX_UPSTREAM}/lib/N64ModernRuntime/N64Recomp/lib/rabbitizer/cplusplus/include"
    "${SSSVNX_UPSTREAM}/lib/N64ModernRuntime/N64Recomp/lib/fmt/include"
    "${SSSVNX_UPSTREAM}/lib/N64ModernRuntime/N64Recomp/lib/tomlplusplus/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/mem_fixture"
    "${SHADER_GEN_DIR}"
    "${SSSVNX_RT64_SHADER_DIR}"
    "${BACKEND}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/plume"
    "${RT64}"
    "${RT64}/contrib"
    "${RT64}/contrib/plume"
    "${RT64}/contrib/plume/contrib/volk"
    "${RT64}/contrib/plume/contrib/VulkanMemoryAllocator/include"
    "${RT64}/contrib/hlslpp/include"
    "${RT64}/contrib/imgui"
    "${RT64}/contrib/re-spirv/external/SPIRV-Headers/include"
    "${SSSVNX_NVK_SDK}/include"
    "${DEVKITPRO}/libnx/include"
    "${DEVKITPRO}/portlibs/switch/include"
)
if(SSSVNX_NVK_COMPAT_INCLUDE)
    target_include_directories(sssvnx-game PRIVATE "${SSSVNX_NVK_COMPAT_INCLUDE}")
endif()

target_compile_options(sssvnx-game PRIVATE
    ${SSSVNX_ARCH_FLAGS}
    -O2 -g -Wall -Wno-unused-parameter
    -fno-strict-aliasing
    -ffunction-sections -fdata-sections
    -pthread
)

target_link_directories(sssvnx-game PRIVATE
    "${SSSVNX_NVK_SDK}/lib"
    "${DEVKITPRO}/libnx/lib"
    "${DEVKITPRO}/portlibs/switch/lib"
)

target_link_options(sssvnx-game PRIVATE
    ${SSSVNX_ARCH_FLAGS}
    -specs=${DEVKITPRO}/libnx/switch.specs
    -Wl,-u,vk_icdGetInstanceProcAddr
    -Wl,--gc-sections
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/sssvnx-game.map
    -pthread
)

target_link_libraries(sssvnx-game PRIVATE
    sssvnx_game_patches
    sssvnx_game_funcs
    sssvnx_game_rt64
    sssvnx_librecomp
    "${SSSVNX_NVK_SDK}/lib/libvulkan.a"
    "${SSSVNX_NVK_SDK}/lib/libvulkan.a"
    nx stdc++ m
)

find_library(SSSVNX_Z_LIB NAMES z PATHS "${DEVKITPRO}/portlibs/switch/lib" NO_DEFAULT_PATH)
if(SSSVNX_Z_LIB)
    target_link_libraries(sssvnx-game PRIVATE "${SSSVNX_Z_LIB}")
endif()

if(NOT NX_NACPTOOL_EXE)
    find_program(NX_NACPTOOL_EXE NAMES nacptool HINTS "${DEVKITPRO}/tools/bin" NO_CMAKE_FIND_ROOT_PATH)
endif()
if(NOT NX_ELF2NRO_EXE)
    find_program(NX_ELF2NRO_EXE NAMES elf2nro HINTS "${DEVKITPRO}/tools/bin" NO_CMAKE_FIND_ROOT_PATH)
endif()
if(NOT NX_NACPTOOL_EXE OR NOT NX_ELF2NRO_EXE)
    message(FATAL_ERROR "devkitPro NRO tools not found under ${DEVKITPRO}/tools/bin")
endif()

set(NACP "${CMAKE_CURRENT_BINARY_DIR}/sssvnx-game.nacp")
add_custom_command(TARGET sssvnx-game POST_BUILD
    COMMAND "${NX_NACPTOOL_EXE}" --create "SSSVRecomp-NX T06" "SSSVRecomp-NX" "0.6.0-t06" "${NACP}"
    COMMAND "${NX_ELF2NRO_EXE}" "$<TARGET_FILE:sssvnx-game>" "${CMAKE_CURRENT_BINARY_DIR}/sssvnx-game.nro" "--nacp=${NACP}"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/sssvnx-game.nro" "${NACP}"
    COMMENT "Creating the T06 native SSSV NRO"
    VERBATIM
)
