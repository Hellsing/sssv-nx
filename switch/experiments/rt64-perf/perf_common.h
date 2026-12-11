/**
 * @file perf_common.h
 * @brief Shared helpers for the C3/C5/C6 performance feasibility fixtures.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

/** SHA-256 of a byte range (libnx hardware-accelerated implementation). */
void perf_sha256(const void *data, size_t size, uint8_t out[32]);

/** Lower-case hex of a 32-byte digest. */
std::string perf_hex32(const uint8_t digest[32]);

/** SHA-256 of an open file's contents. Returns false on I/O error. */
bool perf_sha256_file(const char *path, uint8_t out[32], uint64_t *size);

/** Whole-file read with a bounded size. Returns false on missing/oversized. */
bool perf_read_file(const char *path, std::vector<uint8_t> &out,
                    uint64_t max_bytes);

/**
 * Bounded write followed by rename. Writes `<path>.tmp`, flushes and closes it,
 * then renames. If the filesystem refuses a rename over an existing file, the
 * destination is removed first and `fallback_used` is set.
 */
bool perf_write_atomic(const char *path, const void *data, size_t size,
                       bool *fallback_used);

/** Little-endian readers; the cache header is little-endian by specification. */
uint32_t perf_le32(const uint8_t *p);
uint64_t perf_le64(const uint8_t *p);

/** Sorted median; returns 0 for an empty span. */
double perf_median(std::vector<double> values);
double perf_min(const std::vector<double> &values);
double perf_max(const std::vector<double> &values);

/** Human-readable scenario/state labels used in the log. */
const char *perf_bool(bool value);
