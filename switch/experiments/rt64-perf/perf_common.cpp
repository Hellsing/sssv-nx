/**
 * @file perf_common.cpp
 * @brief Shared helpers for the C3/C5/C6 performance feasibility fixtures.
 */

#include "perf_common.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include <switch.h>

void
perf_sha256(const void *data, size_t size, uint8_t out[32])
{
    sha256CalculateHash(out, data, size);
}

std::string
perf_hex32(const uint8_t digest[32])
{
    static const char kHex[] = "0123456789abcdef";
    std::string s;
    s.reserve(64);
    for (int i = 0; i < 32; i++) {
        s.push_back(kHex[digest[i] >> 4]);
        s.push_back(kHex[digest[i] & 0xF]);
    }
    return s;
}

bool
perf_sha256_file(const char *path, uint8_t out[32], uint64_t *size)
{
    std::FILE *f = std::fopen(path, "rb");
    if (f == nullptr)
        return false;

    Sha256Context ctx;
    sha256ContextCreate(&ctx);
    uint8_t buf[16384];
    uint64_t total = 0;
    for (;;) {
        const size_t n = std::fread(buf, 1, sizeof(buf), f);
        if (n == 0)
            break;
        sha256ContextUpdate(&ctx, buf, n);
        total += n;
    }
    const bool ok = std::ferror(f) == 0;
    std::fclose(f);
    if (!ok)
        return false;
    sha256ContextGetHash(&ctx, out);
    if (size != nullptr)
        *size = total;
    return true;
}

bool
perf_read_file(const char *path, std::vector<uint8_t> &out, uint64_t max_bytes)
{
    out.clear();
    std::FILE *f = std::fopen(path, "rb");
    if (f == nullptr)
        return false;
    if (std::fseek(f, 0, SEEK_END) != 0) {
        std::fclose(f);
        return false;
    }
    const long end = std::ftell(f);
    if (end <= 0 || static_cast<uint64_t>(end) > max_bytes) {
        std::fclose(f);
        return false;
    }
    if (std::fseek(f, 0, SEEK_SET) != 0) {
        std::fclose(f);
        return false;
    }
    out.resize(static_cast<size_t>(end));
    const size_t n = std::fread(out.data(), 1, out.size(), f);
    const bool ok = (n == out.size()) && (std::ferror(f) == 0);
    std::fclose(f);
    if (!ok)
        out.clear();
    return ok;
}

bool
perf_write_atomic(const char *path, const void *data, size_t size,
                  bool *fallback_used)
{
    if (fallback_used != nullptr)
        *fallback_used = false;

    std::string tmp = std::string(path) + ".tmp";
    std::FILE *f = std::fopen(tmp.c_str(), "wb");
    if (f == nullptr)
        return false;
    const size_t written = std::fwrite(data, 1, size, f);
    const bool flush_ok = std::fflush(f) == 0;
    const bool close_ok = std::fclose(f) == 0;
    if (written != size || !flush_ok || !close_ok) {
        std::remove(tmp.c_str());
        return false;
    }

    if (std::rename(tmp.c_str(), path) == 0)
        return true;

    /* FAT32 may refuse rename-over-existing via newlib. Remove and retry; the
     * window is bounded and recorded rather than hidden. */
    std::remove(path);
    if (std::rename(tmp.c_str(), path) == 0) {
        if (fallback_used != nullptr)
            *fallback_used = true;
        return true;
    }
    std::remove(tmp.c_str());
    return false;
}

uint32_t
perf_le32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

uint64_t
perf_le64(const uint8_t *p)
{
    return static_cast<uint64_t>(perf_le32(p)) |
           (static_cast<uint64_t>(perf_le32(p + 4)) << 32);
}

double
perf_median(std::vector<double> values)
{
    if (values.empty())
        return 0.0;
    std::sort(values.begin(), values.end());
    const size_t n = values.size();
    if (n & 1)
        return values[n / 2];
    return (values[n / 2 - 1] + values[n / 2]) * 0.5;
}

double
perf_min(const std::vector<double> &values)
{
    if (values.empty())
        return 0.0;
    return *std::min_element(values.begin(), values.end());
}

double
perf_max(const std::vector<double> &values)
{
    if (values.empty())
        return 0.0;
    return *std::max_element(values.begin(), values.end());
}

const char *
perf_bool(bool value)
{
    return value ? "yes" : "no";
}
