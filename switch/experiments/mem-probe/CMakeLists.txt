cmake_minimum_required(VERSION 3.20)

project(sssvnx-mem-probe LANGUAGES C CXX)

# Isolated M03 runtime-memory probe. Not part of the production build; it does
# not link the game, RT64, NVK or N64ModernRuntime. It vendors only the pinned
# MIT o1heap implementation and exercises the runtime's accessor arithmetic.

if(NOT DEFINED DEVKITPRO)
    message(FATAL_ERROR "DEVKITPRO must point at the devkitPro root")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(SSSVNX_ARCH_FLAGS -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE -ftls-model=local-exec)

add_executable(mem-probe
    mem_probe_switch.cpp
    mem_probe_core.cpp
    vendor/o1heap/o1heap.c
)

target_compile_definitions(mem-probe PRIVATE __SWITCH__)

target_include_directories(mem-probe PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/vendor/o1heap"
    "${DEVKITPRO}/libnx/include"
    "${DEVKITPRO}/portlibs/switch/include"
)

target_compile_options(mem-probe PRIVATE
    ${SSSVNX_ARCH_FLAGS}
    -O2 -g -Wall
    -ffunction-sections -fdata-sections
    -pthread
)

target_link_directories(mem-probe PRIVATE
    "${DEVKITPRO}/libnx/lib"
    "${DEVKITPRO}/portlibs/switch/lib"
)

target_link_options(mem-probe PRIVATE
    ${SSSVNX_ARCH_FLAGS}
    -specs=${DEVKITPRO}/libnx/switch.specs
    -Wl,--gc-sections
    -Wl,-Map=${CMAKE_BINARY_DIR}/mem-probe.map
    -pthread
)

target_link_libraries(mem-probe PRIVATE nx stdc++ m)

if(NOT NX_NACPTOOL_EXE)
    find_program(NX_NACPTOOL_EXE NAMES nacptool HINTS "${DEVKITPRO}/tools/bin" NO_CMAKE_FIND_ROOT_PATH)
endif()
if(NOT NX_ELF2NRO_EXE)
    find_program(NX_ELF2NRO_EXE NAMES elf2nro HINTS "${DEVKITPRO}/tools/bin" NO_CMAKE_FIND_ROOT_PATH)
endif()
if(NOT NX_NACPTOOL_EXE OR NOT NX_ELF2NRO_EXE)
    message(FATAL_ERROR "devkitPro NRO tools not found under ${DEVKITPRO}/tools/bin")
endif()

set(SSSVNX_NACP "${CMAKE_BINARY_DIR}/mem-probe.nacp")
add_custom_command(TARGET mem-probe POST_BUILD
    COMMAND "${NX_NACPTOOL_EXE}" --create "SSSVRecomp-NX M03 Mem Probe" "SSSVRecomp-NX" "0.1.0-mem-probe" "${SSSVNX_NACP}"
    COMMAND "${NX_ELF2NRO_EXE}" "$<TARGET_FILE:mem-probe>" "${CMAKE_BINARY_DIR}/mem-probe.nro" "--nacp=${SSSVNX_NACP}"
    BYPRODUCTS "${CMAKE_BINARY_DIR}/mem-probe.nro" "${SSSVNX_NACP}"
    COMMENT "Creating isolated M03 runtime-memory probe NRO"
    VERBATIM
)
