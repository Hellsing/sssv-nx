/**
 * @file mem_probe_core.h
 * @brief Portable test core for the M03 runtime-memory probe.
 *
 * The same core runs in the Switch NRO and in the host reference binary, so
 * the host output is a directly comparable baseline for the hardware run.
 */

#pragma once

#include <cstddef>
#include <cstdint>

namespace sssv::memprobe {

/** Sink for report lines. `user` is caller-owned. */
using WriteFn = void (*)(const char *line, void *user);

/**
 * Run every memory test against `rdram`.
 *
 * @param rdram  Backing allocation, kRdramSize bytes, 4096-byte aligned.
 * @param size   Must equal kRdramSize.
 * @param write  Line sink.
 * @param user   Passed through to `write`.
 * @return Number of failed checks (0 = all passed).
 */
int run_mem_probe(uint8_t *rdram, size_t size, WriteFn write, void *user);

} // namespace sssv::memprobe
