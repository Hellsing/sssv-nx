/**
 * @file mem_semantics.h
 * @brief Canonical guest-memory access semantics used by the M03 memory probe.
 *
 * These are the exact address arithmetic and byte-order rules of the pinned
 * N64ModernRuntime's generated accessors (`N64Recomp/include/recomp.h`):
 *
 *   MEM_W(offset, reg)  = *(int32_t*)(rdram + (reg + offset - 0xFFFFFFFF80000000))
 *   MEM_H(offset, reg)  = *(int16_t*)(rdram + (((reg + offset) ^ 2) - 0xFFFFFFFF80000000))
 *   MEM_B(offset, reg)  = *(int8_t*)(rdram + (((reg + offset) ^ 3) - 0xFFFFFFFF80000000))
 *
 * `reg` is a 64-bit `gpr` holding the sign-extended 32-bit guest address, so
 * KSEG0 (0x80000000) maps to offset 0 and KSEG1 (0xA0000000) maps to offset
 * 0x20000000 (512 MiB). There is no masking and no bounds check.
 *
 * This header is portable C++17. It contains no ROM data and no game-derived
 * addresses; every constant is a runtime-configured value from the pinned
 * runtime source.
 */

#pragma once

#include <cstddef>
#include <cstdint>

namespace sssv::memprobe {

/** KSEG0 base as the generated code sees it: sign-extended 0x80000000. */
inline constexpr uint64_t kSegBase = 0xFFFFFFFF80000000ull;

/** Design hypothesis under test: 64 MiB backing allocation. */
inline constexpr uint32_t kRdramMib = 64;
inline constexpr size_t kRdramSize = static_cast<size_t>(kRdramMib) << 20;

/** `addresses.hpp` runtime constants (not game data). */
inline constexpr uint32_t kCartHandleGuest = 0x80800000u;
inline constexpr uint32_t kPatchGuest = 0x80801000u;
inline constexpr uint32_t kHeapGuest = 0x81000000u;
inline constexpr size_t kHeapOffset = kHeapGuest - 0x80000000u; /* 16 MiB */
inline constexpr size_t kHeapSize = kRdramSize - kHeapOffset;   /* 48 MiB */

/** Guest address -> byte offset from the start of the backing buffer. */
inline uint64_t guest_to_offset(uint64_t guest) { return guest - kSegBase; }

/** Sign-extend a 32-bit guest address the way the runtime's `gpr` does. */
inline uint64_t sign_extend32(uint32_t value) {
    return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(value)));
}

inline bool offset_in_range(uint64_t offset) { return offset < kRdramSize; }

/** Build a KSEG0 guest address from a byte offset (probe convenience). */
inline uint64_t kseg0(uint64_t offset) { return kSegBase + offset; }

// --- Exact copies of the recomp accessor arithmetic -----------------------

inline int32_t &mem_w(uint8_t *rdram, uint64_t reg, int64_t offset) {
    return *reinterpret_cast<int32_t *>(
        rdram + (reg + static_cast<uint64_t>(offset) - kSegBase));
}

inline uint32_t &mem_wu(uint8_t *rdram, uint64_t reg, int64_t offset) {
    return *reinterpret_cast<uint32_t *>(
        rdram + (reg + static_cast<uint64_t>(offset) - kSegBase));
}

inline uint16_t mem_hu(uint8_t *rdram, uint64_t reg, int64_t offset) {
    const uint64_t addr = (reg + static_cast<uint64_t>(offset)) ^ 2ull;
    return *reinterpret_cast<uint16_t *>(rdram + (addr - kSegBase));
}

inline uint16_t &mem_hu_ref(uint8_t *rdram, uint64_t reg, int64_t offset) {
    const uint64_t addr = (reg + static_cast<uint64_t>(offset)) ^ 2ull;
    return *reinterpret_cast<uint16_t *>(rdram + (addr - kSegBase));
}

inline uint8_t mem_bu(uint8_t *rdram, uint64_t reg, int64_t offset) {
    const uint64_t addr = (reg + static_cast<uint64_t>(offset)) ^ 3ull;
    return *(rdram + (addr - kSegBase));
}

inline uint8_t &mem_bu_ref(uint8_t *rdram, uint64_t reg, int64_t offset) {
    const uint64_t addr = (reg + static_cast<uint64_t>(offset)) ^ 3ull;
    return *(rdram + (addr - kSegBase));
}

inline int16_t mem_h(uint8_t *rdram, uint64_t reg, int64_t offset) {
    const uint64_t addr = (reg + static_cast<uint64_t>(offset)) ^ 2ull;
    return *reinterpret_cast<int16_t *>(rdram + (addr - kSegBase));
}

inline int8_t mem_b(uint8_t *rdram, uint64_t reg, int64_t offset) {
    const uint64_t addr = (reg + static_cast<uint64_t>(offset)) ^ 3ull;
    return *reinterpret_cast<int8_t *>(rdram + (addr - kSegBase));
}

inline uint64_t load_doubleword(uint8_t *rdram, uint64_t reg, int64_t offset) {
    const uint64_t lo = static_cast<uint32_t>(mem_w(rdram, reg, offset + 4));
    const uint64_t hi = static_cast<uint32_t>(mem_w(rdram, reg, offset + 0));
    return (hi << 32) | lo;
}

inline void store_doubleword(uint8_t *rdram, uint64_t reg, int64_t offset, uint64_t value) {
    mem_w(rdram, reg, offset + 0) = static_cast<int32_t>(value >> 32);
    mem_w(rdram, reg, offset + 4) = static_cast<int32_t>(value);
}

/**
 * Checked translation used only by the probe's bounds test. The production
 * recomp accessors above have no equivalent check.
 */
inline bool checked_ptr(uint8_t *rdram, uint64_t guest, uint64_t size,
                        uint8_t **out) {
    const uint64_t offset = guest_to_offset(guest);
    if (offset > kRdramSize || size > kRdramSize - offset)
        return false;
    *out = rdram + offset;
    return true;
}

} // namespace sssv::memprobe
