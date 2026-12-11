cmake_minimum_required(VERSION 3.20)

project(sssvnx-rt64-perf LANGUAGES C CXX)

# M03-T05 C3/C5/C6 feasibility fixtures. Isolated from switch/CMakeLists.txt and
# from the frozen V03/V04/V06 probe. It reuses that probe's device bring-up and
# RT64 descriptor layouts, adds the pipeline-cache, descriptor-churn and
# runtime-specialisation/texture-decode measurements, and links the genuine
# pinned re-spirv optimizer.
#
# Requires:
#   DEVKITPRO                    devkitPro root
#   SSSVNX_NVK_SDK               prefix with include/vulkan and lib/libvulkan.a
#   SSSVNX_NVK_COMPAT_INCLUDE    include root that supplies vk_video/ (25.0.7-r1)
#   SSSVNX_RT64_SPIRV_DIR        <upstream>/build-m02/src/shaders (pinned blobs)
#   SSSVNX_RT64_DIR              <upstream>/lib/rt64 (pinned RT64 9166076)

if(NOT DEFINED DEVKITPRO)
    message(FATAL_ERROR "DEVKITPRO must point at the devkitPro root")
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

set(SSSVNX_RT64_SPIRV_DIR "" CACHE PATH "Directory with the pinned RT64 *.hlsl.spirv.c blobs")
if(NOT EXISTS "${SSSVNX_RT64_SPIRV_DIR}")
    message(FATAL_ERROR "SSSVNX_RT64_SPIRV_DIR does not exist: '${SSSVNX_RT64_SPIRV_DIR}'")
endif()

set(SSSVNX_RT64_DIR "" CACHE PATH "Pinned RT64 tree (lib/rt64)")
if(NOT EXISTS "${SSSVNX_RT64_DIR}/src/contrib/re-spirv/re-spirv.cpp")
    message(FATAL_ERROR "SSSVNX_RT64_DIR does not contain contrib/re-spirv: '${SSSVNX_RT64_DIR}'")
endif()
set(SPIRV_HEADERS_DIR "${SSSVNX_RT64_DIR}/src/contrib/re-spirv/external/SPIRV-Headers/include")
if(NOT EXISTS "${SPIRV_HEADERS_DIR}/spirv/unified1/spirv.h")
    message(FATAL_ERROR "re-spirv SPIRV-Headers submodule is not initialized: '${SPIRV_HEADERS_DIR}'")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(SSSVNX_ARCH_FLAGS -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE -ftls-model=local-exec)

set(SSSVNX_PROBE_ID "rt64-perf-1" CACHE STRING "Probe build identity recorded in the log")

set(SSSVNX_SHADERS
    RasterVSDynamic
    RasterPSDynamic
    RasterVSSpecConstant
    RasterPSSpecConstant
    TextureDecodeCS
)

set(SSSVNX_SHADER_SOURCES "")
foreach(shader ${SSSVNX_SHADERS})
    set(path "${SSSVNX_RT64_SPIRV_DIR}/${shader}.hlsl.spirv.c")
    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "missing pinned shader blob: ${path}")
    endif()
    list(APPEND SSSVNX_SHADER_SOURCES "${path}")
    set_source_files_properties("${path}" PROPERTIES LANGUAGE C)
endforeach()

add_executable(rt64-perf
    main.cpp
    perf_common.cpp
    raster_fixture.cpp
    c3.cpp
    c5.cpp
    c6.cpp
    ../rt64-vk/probe.cpp
    ../rt64-vk/v03.cpp
    ../rt64-vk/vk_loader.cpp
    "${SSSVNX_RT64_DIR}/src/contrib/re-spirv/re-spirv.cpp"
    ${SSSVNX_SHADER_SOURCES}
)

target_compile_definitions(rt64-perf PRIVATE
    __SWITCH__
    VK_USE_PLATFORM_VI_NN
    SSSVNX_PROBE_ID="${SSSVNX_PROBE_ID}"
)

target_include_directories(rt64-perf PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../rt64-vk"
    "${SSSVNX_NVK_SDK}/include"
    "${DEVKITPRO}/libnx/include"
    "${DEVKITPRO}/portlibs/switch/include"
    "${SPIRV_HEADERS_DIR}"
    "${SSSVNX_RT64_DIR}/src/contrib/re-spirv"
)
if(SSSVNX_NVK_COMPAT_INCLUDE)
    target_include_directories(rt64-perf PRIVATE "${SSSVNX_NVK_COMPAT_INCLUDE}")
endif()

target_compile_options(rt64-perf PRIVATE
    ${SSSVNX_ARCH_FLAGS}
    -O2 -g -Wall
    -ffunction-sections -fdata-sections
    -pthread
)

target_link_directories(rt64-perf PRIVATE
    "${SSSVNX_NVK_SDK}/lib"
    "${DEVKITPRO}/libnx/lib"
    "${DEVKITPRO}/portlibs/switch/lib"
)

target_link_options(rt64-perf PRIVATE
    ${SSSVNX_ARCH_FLAGS}
    -specs=${DEVKITPRO}/libnx/switch.specs
    -Wl,-u,vk_icdGetInstanceProcAddr
    -Wl,--gc-sections
    -Wl,-Map=${CMAKE_BINARY_DIR}/rt64-perf.map
    -pthread
)

target_link_libraries(rt64-perf PRIVATE
    "${SSSVNX_NVK_SDK}/lib/libvulkan.a"
    "${SSSVNX_NVK_SDK}/lib/libvulkan.a"
    nx stdc++ m
)

find_library(SSSVNX_Z_LIB NAMES z PATHS "${DEVKITPRO}/portlibs/switch/lib" NO_DEFAULT_PATH)
if(SSSVNX_Z_LIB)
    target_link_libraries(rt64-perf PRIVATE "${SSSVNX_Z_LIB}")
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

set(SSSVNX_NACP "${CMAKE_BINARY_DIR}/rt64-perf.nacp")
add_custom_command(TARGET rt64-perf POST_BUILD
    COMMAND "${NX_NACPTOOL_EXE}" --create "SSSVRecomp-NX C3/C5/C6" "SSSVRecomp-NX" "0.1.0-rt64perf" "${SSSVNX_NACP}"
    COMMAND "${NX_ELF2NRO_EXE}" "$<TARGET_FILE:rt64-perf>" "${CMAKE_BINARY_DIR}/rt64-perf.nro" "--nacp=${SSSVNX_NACP}"
    BYPRODUCTS "${CMAKE_BINARY_DIR}/rt64-perf.nro" "${SSSVNX_NACP}"
    COMMENT "Creating C3/C5/C6 RT64 performance feasibility NRO"
    VERBATIM
)
