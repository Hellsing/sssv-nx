cmake_minimum_required(VERSION 3.20)

project(sssvnx-recovery-reboot LANGUAGES CXX)

# Owner-authorized recovery artifact. New identity; not a test fixture.

if(NOT DEFINED DEVKITPRO)
    message(FATAL_ERROR "DEVKITPRO must point at the devkitPro root")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(SSSVNX_ARCH_FLAGS -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE -ftls-model=local-exec)

add_executable(reboot main.cpp)
target_compile_definitions(reboot PRIVATE __SWITCH__)
target_include_directories(reboot PRIVATE
    "${DEVKITPRO}/libnx/include"
    "${DEVKITPRO}/portlibs/switch/include"
)
target_compile_options(reboot PRIVATE
    ${SSSVNX_ARCH_FLAGS}
    -O2 -g -Wall -Wextra
    -Wno-missing-field-initializers
    -ffunction-sections -fdata-sections
)
target_link_directories(reboot PRIVATE
    "${DEVKITPRO}/libnx/lib"
    "${DEVKITPRO}/portlibs/switch/lib"
)
target_link_options(reboot PRIVATE
    ${SSSVNX_ARCH_FLAGS}
    -specs=${DEVKITPRO}/libnx/switch.specs
    -Wl,--gc-sections
    -Wl,-Map=${CMAKE_BINARY_DIR}/reboot.map
)
target_link_libraries(reboot PRIVATE nx stdc++ m)

if(NOT NX_NACPTOOL_EXE)
    find_program(NX_NACPTOOL_EXE NAMES nacptool HINTS "${DEVKITPRO}/tools/bin" NO_CMAKE_FIND_ROOT_PATH)
endif()
if(NOT NX_ELF2NRO_EXE)
    find_program(NX_ELF2NRO_EXE NAMES elf2nro HINTS "${DEVKITPRO}/tools/bin" NO_CMAKE_FIND_ROOT_PATH)
endif()
if(NOT NX_NACPTOOL_EXE OR NOT NX_ELF2NRO_EXE)
    message(FATAL_ERROR "devkitPro NRO tools not found under ${DEVKITPRO}/tools/bin")
endif()

set(SSSVNX_NACP "${CMAKE_BINARY_DIR}/reboot.nacp")
add_custom_command(TARGET reboot POST_BUILD
    COMMAND "${NX_NACPTOOL_EXE}" --create "SSSVNX recovery reboot" "SSSVRecomp-NX" "0.1.0-recovery" "${SSSVNX_NACP}"
    COMMAND "${NX_ELF2NRO_EXE}" "$<TARGET_FILE:reboot>" "${CMAKE_BINARY_DIR}/reboot.nro" "--nacp=${SSSVNX_NACP}"
    BYPRODUCTS "${CMAKE_BINARY_DIR}/reboot.nro" "${SSSVNX_NACP}"
    COMMENT "Creating recovery reboot NRO"
    VERBATIM
)
