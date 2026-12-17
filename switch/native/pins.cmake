# Native-route dependency pins.
#
# Every pin is verified with `git rev-parse HEAD` at configure time. A checkout
# that does not match fails the configure instead of silently building a
# different revision. The checkouts are out-of-tree; nothing here is committed
# or vendored into the public repository.

set(SSSVNX_SSSV_PIN "1ed404c386dba09450502b96b631643e343b09e3" CACHE STRING "mkst/sssv source revision")
# Hellsing/libultraship-nx SDK fork (branch switch), descendant of the
# MintCarasique/libultraship-nx upstream base 90af8e5d52e0999048d5a24256c2d242e5a3a4bc.
set(SSSVNX_LUS_PIN "9e3f42d407e8b87376260bbbe08443dd7e9a7807" CACHE STRING "Hellsing/libultraship-nx SDK fork revision")
set(SSSVNX_LUS_UPSTREAM_BASE "90af8e5d52e0999048d5a24256c2d242e5a3a4bc" CACHE STRING "MintCarasique/libultraship-nx upstream base revision")
set(SSSVNX_SHIPWRIGHT_REF "ac8b23a3d6e5ee0d297b7ea4124bf8a17fa880ac" CACHE STRING "Shipwright-NX integration reference (not a dependency)")
set(SSSVNX_BM64_REF "41ae3937a72963cc666fb9661bf82d9d7efe88a6" CACHE STRING "BM64Switch display-list/framebuffer reference (not a dependency)")
set(SSSVNX_PCPORT_REF "7a4a7d0758e59967b29c3c87e7e3bcad05aae4e9" CACHE STRING "SSSV PC port behavior reference (not a dependency)")

set(SSSVNX_SSSV_REFERENCE_PIN "e02cd903909083ad03d18253f7c7c4b37f4b7e4d" CACHE STRING "mkst/sssv revision previously used as a behavior reference")

function(sssvnx_verify_git_pin label path expected)
    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "${label}: path does not exist: ${path}")
    endif()
    find_package(Git QUIET)
    if(NOT GIT_EXECUTABLE)
        message(FATAL_ERROR "${label}: git not found, cannot verify pin ${expected}")
    endif()
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${path}" rev-parse HEAD
        OUTPUT_VARIABLE actual
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_VARIABLE err
        RESULT_VARIABLE rc
    )
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "${label}: git rev-parse failed in ${path}: ${err}")
    endif()
    if(NOT actual STREQUAL expected)
        message(FATAL_ERROR
            "${label}: revision mismatch.\n"
            "  path:     ${path}\n"
            "  expected: ${expected}\n"
            "  actual:   ${actual}\n"
            "Check out the pinned revision or override the corresponding "
            "${label}_PIN cache variable deliberately.")
    endif()
    # Compare the working tree AND index against HEAD (not just worktree vs
    # index), and reject untracked non-ignored files: the SDK globs sources, so
    # either could otherwise enter the build while HEAD still equals the pin.
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${path}" diff --ignore-cr-at-eol HEAD --quiet
        RESULT_VARIABLE rc
    )
    if(NOT rc EQUAL 0)
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" -C "${path}" status --porcelain --untracked-files=all
            OUTPUT_VARIABLE dirty
            OUTPUT_STRIP_TRAILING_WHITESPACE
        )
        message(FATAL_ERROR
            "${label}: checkout has staged or unstaged changes against HEAD; refusing to build "
            "a different revision than the pin.\n${dirty}")
    endif()
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${path}" status --porcelain --untracked-files=all
        OUTPUT_VARIABLE untracked
        OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE rc
    )
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "${label}: git status failed in ${path}")
    endif()
    if(NOT untracked STREQUAL "")
        message(FATAL_ERROR
            "${label}: checkout has untracked files; refusing to build "
            "a different revision than the pin.\n${untracked}")
    endif()
    message(STATUS "${label}: ${actual} (clean)")
endfunction()
