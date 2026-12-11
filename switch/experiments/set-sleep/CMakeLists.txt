cmake_minimum_required(VERSION 3.20)

project(sssvnx-set-sleep LANGUAGES CXX)

if(NOT DEFINED DEVKITPRO)
    message(FATAL_ERROR "DEVKITPRO must point at the devkitPro root")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(SSSVNX_ARCH_FLAGS -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE -ftls-model=local-exec)

add_executable(set-sleep main.cpp)
target_compile_definitions(set-sleep PRIVATE __SWITCH__)
target_include_directories(set-sleep PRIVATE
    "${DEVKITPRO}/libnx/include"
    "${DEVKITPRO}/portlibs/switch/include"
)
target_compile_options(set-sleep PRIVATE
    ${SSSVNX_ARCH_FLAGS} -O2 -g -Wall -Wextra
    -Wno-missing-field-initializers -ffunction-sections -fdata-sections
)
target_link_directories(set-sleep PRIVATE
    "${DEVKITPRO}/libnx/lib"
    "${DEVKITPRO}/portlibs/switch/lib"
)
target_link_options(set-sleep PRIVATE
    ${SSSVNX_ARCH_FLAGS}
    -specs=${DEVKITPRO}/libnx/switch.specs
    -Wl,--gc-sections
    -Wl,-Map=${CMAKE_BINARY_DIR}/set-sleep.map
)
target_link_libraries(set-sleep PRIVATE nx stdc++ m)

if(NOT NX_NACPTOOL_EXE)
    find_program(NX_NACPTOOL_EXE NAMES nacptool HINTS "${DEVKITPRO}/tools/bin" NO_CMAKE_FIND_ROOT_PATH)
endif()
if(NOT NX_ELF2NRO_EXE)
    find_program(NX_ELF2NRO_EXE NAMES elf2nro HINTS "${DEVKITPRO}/tools/bin" NO_CMAKE_FIND_ROOT_PATH)
endif()
if(NOT NX_NACPTOOL_EXE OR NOT NX_ELF2NRO_EXE)
    message(FATAL_ERROR "devkitPro NRO tools not found under ${DEVKITPRO}/tools/bin")
endif()

set(SSSVNX_NACP "${CMAKE_BINARY_DIR}/set-sleep.nacp")
add_custom_command(TARGET set-sleep POST_BUILD
    COMMAND "${NX_NACPTOOL_EXE}" --create "SSSVNX set sleep plan" "SSSVRecomp-NX" "0.1.0-set-sleep" "${SSSVNX_NACP}"
    COMMAND "${NX_ELF2NRO_EXE}" "$<TARGET_FILE:set-sleep>" "${CMAKE_BINARY_DIR}/set-sleep.nro" "--nacp=${SSSVNX_NACP}"
    BYPRODUCTS "${CMAKE_BINARY_DIR}/set-sleep.nro" "${SSSVNX_NACP}"
    COMMENT "Creating sleep-plan setter NRO"
    VERBATIM
)
