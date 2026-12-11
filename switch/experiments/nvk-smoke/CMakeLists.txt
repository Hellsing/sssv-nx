cmake_minimum_required(VERSION 3.20)

project(sssvnx-nvk-smoke LANGUAGES CXX)

# Isolated V01/V02 feasibility probe. This target is deliberately NOT part of
# the production switch/CMakeLists.txt build. It requires an external Mesa NVK
# portlibs prefix (include/vulkan + lib/libvulkan.a) that is not in this repo.

if(NOT DEFINED DEVKITPRO)
    message(FATAL_ERROR "DEVKITPRO must point at the devkitPro root")
endif()

set(SSSVNX_NVK_SDK "" CACHE PATH "Mesa NVK portlibs/switch prefix (include/vulkan, lib/libvulkan.a)")
if(NOT EXISTS "${SSSVNX_NVK_SDK}/lib/libvulkan.a")
    message(FATAL_ERROR "SSSVNX_NVK_SDK does not contain lib/libvulkan.a: '${SSSVNX_NVK_SDK}'")
endif()
if(NOT EXISTS "${SSSVNX_NVK_SDK}/include/vulkan/vulkan.h")
    message(FATAL_ERROR "SSSVNX_NVK_SDK does not contain include/vulkan/vulkan.h: '${SSSVNX_NVK_SDK}'")
endif()

# The jhuz0 25.0.7-r1 tarball ships include/vulkan but omits include/vk_video,
# which its own vulkan_core.h (VK_HEADER_VERSION 305) includes unconditionally.
# Point this at a version-matched Khronos vk_video overlay. The probe uses no
# video extension; the include itself is not optional.
set(SSSVNX_NVK_COMPAT_INCLUDE "" CACHE PATH "Optional include root that supplies vk_video/ for an incomplete SDK package")
if(NOT EXISTS "${SSSVNX_NVK_SDK}/include/vk_video" AND NOT SSSVNX_NVK_COMPAT_INCLUDE)
    message(FATAL_ERROR "SSSVNX_NVK_SDK omits include/vk_video; set SSSVNX_NVK_COMPAT_INCLUDE to a version-matched overlay")
endif()
if(SSSVNX_NVK_COMPAT_INCLUDE AND NOT EXISTS "${SSSVNX_NVK_COMPAT_INCLUDE}/vk_video")
    message(FATAL_ERROR "SSSVNX_NVK_COMPAT_INCLUDE does not contain vk_video/: '${SSSVNX_NVK_COMPAT_INCLUDE}'")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(SSSVNX_ARCH_FLAGS -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE -ftls-model=local-exec)

add_executable(nvk-smoke
    SmokeTest.cpp
    v01_caps.cpp
    vk_dispatch.cpp
)

target_compile_definitions(nvk-smoke PRIVATE
    __SWITCH__
    VK_USE_PLATFORM_VI_NN
)

target_include_directories(nvk-smoke PRIVATE
    "${SSSVNX_NVK_SDK}/include"
    "${DEVKITPRO}/libnx/include"
    "${DEVKITPRO}/portlibs/switch/include"
)
if(SSSVNX_NVK_COMPAT_INCLUDE)
    target_include_directories(nvk-smoke PRIVATE "${SSSVNX_NVK_COMPAT_INCLUDE}")
endif()

target_compile_options(nvk-smoke PRIVATE
    ${SSSVNX_ARCH_FLAGS}
    -O2 -g -Wall
    -ffunction-sections -fdata-sections
    -pthread
)

target_link_directories(nvk-smoke PRIVATE
    "${SSSVNX_NVK_SDK}/lib"
    "${DEVKITPRO}/libnx/lib"
    "${DEVKITPRO}/portlibs/switch/lib"
)

target_link_options(nvk-smoke PRIVATE
    ${SSSVNX_ARCH_FLAGS}
    -specs=${DEVKITPRO}/libnx/switch.specs
    -Wl,-u,vk_icdGetInstanceProcAddr
    -Wl,--gc-sections
    -Wl,-Map=${CMAKE_BINARY_DIR}/nvk-smoke.map
    -pthread
)

# The driver is linked by full path: an older libvulkan.a in devkitPro's
# portlibs/switch/lib must not shadow the configured SDK. Mesa's archive is
# listed twice for archive rescanning, matching the Mesa SDK's own link line.
target_link_libraries(nvk-smoke PRIVATE
    "${SSSVNX_NVK_SDK}/lib/libvulkan.a"
    "${SSSVNX_NVK_SDK}/lib/libvulkan.a"
    nx stdc++ m
)

# zlib is required by some Mesa SDK builds and bundled by others. Link it only
# when the portlib exists; the jhuz0 archive is documented as self-contained.
find_library(SSSVNX_Z_LIB NAMES z PATHS "${DEVKITPRO}/portlibs/switch/lib" NO_DEFAULT_PATH)
if(SSSVNX_Z_LIB)
    target_link_libraries(nvk-smoke PRIVATE "${SSSVNX_Z_LIB}")
endif()

# The mesa-switch unified SDK also ships libEGL.a/libglapi.a and some builds
# leave Mesa internal symbols for the final application link (WaveRace links
# both). Link them only when present; the nxvk-style single archive does not
# need them.
foreach(extra libEGL.a libglapi.a)
    if(EXISTS "${SSSVNX_NVK_SDK}/lib/${extra}")
        target_link_libraries(nvk-smoke PRIVATE "${SSSVNX_NVK_SDK}/lib/${extra}")
    endif()
endforeach()

# expat / zstd are required by some Mesa SDK builds and bundled by others.
foreach(dep expat zstd)
    find_library(SSSVNX_${dep}_LIB NAMES ${dep} PATHS "${DEVKITPRO}/portlibs/switch/lib" NO_DEFAULT_PATH)
    if(SSSVNX_${dep}_LIB)
        target_link_libraries(nvk-smoke PRIVATE "${SSSVNX_${dep}_LIB}")
    endif()
endforeach()

if(NOT NX_NACPTOOL_EXE)
    find_program(NX_NACPTOOL_EXE NAMES nacptool HINTS "${DEVKITPRO}/tools/bin" NO_CMAKE_FIND_ROOT_PATH)
endif()
if(NOT NX_ELF2NRO_EXE)
    find_program(NX_ELF2NRO_EXE NAMES elf2nro HINTS "${DEVKITPRO}/tools/bin" NO_CMAKE_FIND_ROOT_PATH)
endif()
if(NOT NX_NACPTOOL_EXE OR NOT NX_ELF2NRO_EXE)
    message(FATAL_ERROR "devkitPro NRO tools not found under ${DEVKITPRO}/tools/bin")
endif()

set(SSSVNX_NACP "${CMAKE_BINARY_DIR}/nvk-smoke.nacp")
add_custom_command(TARGET nvk-smoke POST_BUILD
    COMMAND "${NX_NACPTOOL_EXE}" --create "SSSVRecomp-NX NVK V01/V02" "SSSVRecomp-NX" "0.1.0-nvk-probe" "${SSSVNX_NACP}"
    COMMAND "${NX_ELF2NRO_EXE}" "$<TARGET_FILE:nvk-smoke>" "${CMAKE_BINARY_DIR}/nvk-smoke.nro" "--nacp=${SSSVNX_NACP}"
    BYPRODUCTS "${CMAKE_BINARY_DIR}/nvk-smoke.nro" "${SSSVNX_NACP}"
    COMMENT "Creating isolated NVK V01/V02 probe NRO"
    VERBATIM
)
