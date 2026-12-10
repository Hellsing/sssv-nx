cmake_minimum_required(VERSION 3.20)

project(SSSVRecompiledNX LANGUAGES C CXX)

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
    COMMAND "${NX_NACPTOOL_EXE}" --create "SSSVRecomp-NX M03" "SSSVRecomp-NX" "0.3.0-m03" "${SSSVNX_NACP}"
    COMMAND "${NX_ELF2NRO_EXE}" "$<TARGET_FILE:sssvnx-stub>" "${CMAKE_BINARY_DIR}/sssvnx-stub.nro" "--nacp=${SSSVNX_NACP}"
    BYPRODUCTS "${CMAKE_BINARY_DIR}/sssvnx-stub.nro" "${SSSVNX_NACP}"
    COMMENT "Creating SSSVRecomp-NX NRO"
    VERBATIM
)
