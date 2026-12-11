/**
 * @file mem_probe_core.cpp
 * @brief Portable runtime-memory probe tests (Switch hardware + host reference).
 *
 * Every value is synthetic. No ROM content, game asset or game-derived address
 * appears here. The tests exercise the exact accessor arithmetic of the pinned
 * N64ModernRuntime, the 64 MiB backing hypothesis, the 16 MiB runtime
 * reservation and the 48 MiB o1heap arena.
 */

#include "mem_probe_core.h"

#include "mem_semantics.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "o1heap.h"

namespace sssv::memprobe {
namespace {

struct Reporter {
    WriteFn write = nullptr;
    void *user = nullptr;
    int checks = 0;
    int failures = 0;

    void line(const char *format, ...) {
        char buffer[512];
        va_list args;
        va_start(args, format);
        std::vsnprintf(buffer, sizeof(buffer), format, args);
        va_end(args);
        if (write != nullptr)
            write(buffer, user);
    }

    void check(bool ok, const char *id) {
        ++checks;
        if (!ok)
            ++failures;
        line("  [%s] %s", ok ? "PASS" : "FAIL", id);
    }

    /** Records PASS when actual == expected. */
    void check_value(const char *id, uint64_t actual, uint64_t expected) {
        const bool ok = actual == expected;
        ++checks;
        if (!ok)
            ++failures;
        line("  [%s] %s (actual=0x%llx expected=0x%llx)", ok ? "PASS" : "FAIL", id,
             static_cast<unsigned long long>(actual),
             static_cast<unsigned long long>(expected));
    }
};

uint8_t pattern_byte(uint32_t index) {
    return static_cast<uint8_t>((index * 37u + 11u) & 0xFFu);
}

void test_backing(Reporter &r, uint8_t *rdram, size_t size) {
    r.line("[T0] backing allocation");
    r.check(rdram != nullptr, "backing pointer non-null");
    r.check_value("size is 64 MiB", size, kRdramSize);
    r.check_value("4096-byte aligned",
                  reinterpret_cast<uintptr_t>(rdram) % 4096u, 0);

    bool zero = true;
    for (size_t i = 0; i < 4096; ++i) {
        if (rdram[i] != 0 || rdram[kRdramSize - 1 - i] != 0) {
            zero = false;
            break;
        }
    }
    r.check(zero, "first and last 4 KiB are zero after memset");
}

void test_translation(Reporter &r) {
    r.line("[T1] guest address translation");
    r.check_value("cart handle constant", kCartHandleGuest, 0x80800000u);
    r.check_value("patch base constant", kPatchGuest, 0x80801000u);
    r.check_value("heap base constant", kHeapGuest, 0x81000000u);
    r.check_value("kseg0 base -> offset 0", guest_to_offset(kSegBase), 0);
    r.check_value("patch base -> 8 MiB + 4 KiB",
                  guest_to_offset(kseg0(0x801000u)), 0x801000u);
    r.check_value("heap base -> 16 MiB", guest_to_offset(kseg0(kHeapOffset)),
                  kHeapOffset);
    r.check_value("last valid byte", guest_to_offset(kseg0(kRdramSize - 1)),
                  kRdramSize - 1);
    r.check_value("one past end", guest_to_offset(kseg0(kRdramSize)), kRdramSize);
    r.check(!offset_in_range(guest_to_offset(kseg0(kRdramSize))),
            "one past end rejected by checked translation");

    const uint64_t kseg1 = guest_to_offset(0xFFFFFFFFA0000000ull);
    const uint64_t kseg2 = guest_to_offset(0xFFFFFFFFC0000000ull);
    r.line("       KSEG1 alias 0xA0000000 -> offset 0x%llx (%llu MiB)",
           static_cast<unsigned long long>(kseg1),
           static_cast<unsigned long long>(kseg1 >> 20));
    r.line("       KSEG2 alias 0xC0000000 -> offset 0x%llx (%llu MiB)",
           static_cast<unsigned long long>(kseg2),
           static_cast<unsigned long long>(kseg2 >> 20));
    r.check_value("KSEG1 alias is 512 MiB", kseg1, 0x20000000ull);
    r.check_value("KSEG2 alias is 1 GiB", kseg2, 0x40000000ull);
    r.check(!offset_in_range(kseg1) && !offset_in_range(kseg2),
            "KSEG1/KSEG2 outside 64 MiB backing");
}

void test_sign_extension(Reporter &r) {
    r.line("[T2] sign extension");
    const uint64_t signed_value = sign_extend32(0x81000000u);
    const uint64_t zero_extended = 0x0000000081000000ull;
    r.check_value("sign-extend 0x81000000", signed_value, 0xFFFFFFFF81000000ull);
    r.check_value("signed value maps to 16 MiB", guest_to_offset(signed_value),
                  kHeapOffset);
    r.check_value("zero-extended value would be 4 GiB + 16 MiB",
                  guest_to_offset(zero_extended), 0x101000000ull);
    r.check(!offset_in_range(guest_to_offset(zero_extended)),
            "zero-extended address rejected by checked translation");
    r.check(static_cast<int32_t>(0x80000000u) < 0,
            "0x80000000 interpreted as negative int32");
}

void test_byte_order(Reporter &r, uint8_t *rdram) {
    r.line("[T3] guest big-endian accessors over a word-swapped buffer");
    const uint64_t base = kseg0(0x100);
    mem_wu(rdram, base, 0) = 0x11223344u;

    r.check_value("host byte 0x100", rdram[0x100], 0x44);
    r.check_value("host byte 0x101", rdram[0x101], 0x33);
    r.check_value("host byte 0x102", rdram[0x102], 0x22);
    r.check_value("host byte 0x103", rdram[0x103], 0x11);

    r.check_value("guest byte 0", mem_bu(rdram, base, 0), 0x11);
    r.check_value("guest byte 1", mem_bu(rdram, base, 1), 0x22);
    r.check_value("guest byte 2", mem_bu(rdram, base, 2), 0x33);
    r.check_value("guest byte 3", mem_bu(rdram, base, 3), 0x44);

    r.check_value("guest halfword 0", mem_hu(rdram, base, 0), 0x1122);
    r.check_value("guest halfword 2", mem_hu(rdram, base, 2), 0x3344);
    r.check_value("guest word", static_cast<uint32_t>(mem_w(rdram, base, 0)),
                  0x11223344);

    r.check_value("negative accessor offset",
                  static_cast<uint32_t>(mem_w(rdram, kseg0(0x104), -4)),
                  0x11223344);

    /* Halfword and byte stores must land in the guest's byte order. */
    const uint64_t half_base = kseg0(0x200);
    mem_hu_ref(rdram, half_base, 0) = 0xA1B2u;
    r.check_value("halfword store byte 0", mem_bu(rdram, half_base, 0), 0xA1);
    r.check_value("halfword store byte 1", mem_bu(rdram, half_base, 1), 0xB2);

    const uint64_t byte_base = kseg0(0x300);
    mem_bu_ref(rdram, byte_base, 0) = 0x5Au;
    mem_bu_ref(rdram, byte_base, 1) = 0xC3u;
    r.check_value("byte store 0", mem_bu(rdram, byte_base, 0), 0x5A);
    r.check_value("byte store 1", mem_bu(rdram, byte_base, 1), 0xC3);
    r.check_value("byte store leaves the next guest byte untouched",
                  mem_bu(rdram, byte_base, 2), 0x00);

    /* Signed accessors: the runtime relies on sign extension for narrow loads. */
    const uint64_t signed_half = kseg0(0x210);
    mem_hu_ref(rdram, signed_half, 0) = 0xFFFFu;
    r.check_value("MEM_H sign-extends 0xFFFF",
                  static_cast<uint32_t>(mem_h(rdram, signed_half, 0)), 0xFFFFFFFFu);
    const uint64_t signed_byte = kseg0(0x220);
    mem_bu_ref(rdram, signed_byte, 0) = 0xFFu;
    r.check_value("MEM_B sign-extends 0xFF",
                  static_cast<uint32_t>(mem_b(rdram, signed_byte, 0)), 0xFFFFFFFFu);
}

void test_doubleword(Reporter &r, uint8_t *rdram) {
    r.line("[T4] doubleword load/store");
    const uint64_t base = kseg0(0x400);
    mem_wu(rdram, base, 0) = 0x11223344u;
    mem_wu(rdram, base, 4) = 0x55667788u;
    r.check_value("load_doubleword", load_doubleword(rdram, base, 0),
                  0x1122334455667788ull);

    const uint64_t out_base = kseg0(0x408);
    store_doubleword(rdram, out_base, 0, 0x99AABBCCDDEEFF00ull);
    r.check_value("store high word",
                  static_cast<uint32_t>(mem_w(rdram, out_base, 0)), 0x99AABBCC);
    r.check_value("store low word",
                  static_cast<uint32_t>(mem_w(rdram, out_base, 4)), 0xDDEEFF00);
    r.check_value("doubleword round trip",
                  load_doubleword(rdram, out_base, 0), 0x99AABBCCDDEEFF00ull);
}

void test_reserved_region(Reporter &r, uint8_t *rdram) {
    r.line("[T5] runtime-reserved region (8 MiB .. 16 MiB)");
    r.check_value("heap offset is 16 MiB", kHeapOffset, 0x01000000u);
    r.check_value("arena size is 48 MiB", kHeapSize, 48u << 20);
    r.check_value("arena ends at backing end", kHeapOffset + kHeapSize, kRdramSize);

    const size_t start = kPatchGuest - 0x80000000u;
    const size_t length = 64u * 1024u;
    r.check(start > (kCartHandleGuest - 0x80000000u) && start + length <= kHeapOffset,
            "patch span lies inside the reserved region");

    for (size_t i = 0; i < length; ++i)
        mem_bu_ref(rdram, kseg0(start), static_cast<int32_t>(i)) =
            pattern_byte(static_cast<uint32_t>(i));

    bool ok = true;
    for (size_t i = 0; i < length; ++i) {
        if (mem_bu(rdram, kseg0(start), static_cast<int32_t>(i)) !=
            pattern_byte(static_cast<uint32_t>(i))) {
            ok = false;
            break;
        }
    }
    r.check(ok, "reserved-region pattern round trip");
    r.check_value("last span byte",
                  mem_bu(rdram, kseg0(start), static_cast<int32_t>(length - 1)),
                  pattern_byte(static_cast<uint32_t>(length - 1)));
    r.check_value("byte after the span is untouched",
                  mem_bu(rdram, kseg0(start + length), 0), 0x00);
}

void test_bounds(Reporter &r, uint8_t *rdram) {
    r.line("[T6] bounds policy");
    uint8_t *pointer = nullptr;
    r.check(checked_ptr(rdram, kseg0(kRdramSize - 1), 1, &pointer) &&
                pointer == rdram + (kRdramSize - 1),
            "last byte accepted");
    r.check(!checked_ptr(rdram, kseg0(kRdramSize - 1), 2, &pointer),
            "two-byte access at last byte rejected");
    r.check(!checked_ptr(rdram, kseg0(kRdramSize), 1, &pointer),
            "one-past-end rejected");
    r.check(!checked_ptr(rdram, kseg0(0), kRdramSize + 1, &pointer),
            "oversized range rejected");
    r.check(!checked_ptr(rdram, 0x0000000081000000ull, 1, &pointer),
            "zero-extended guest address rejected");
    r.line("       note: the production MEM_* accessors have no bounds check;");
    r.line("       safe use requires a static proof that every access is < mem_size.");
}

uint32_t measure_capacity(Reporter &r, uint8_t *base, uint32_t request) {
    O1HeapInstance *heap = o1heapInit(base, static_cast<uint32_t>(kHeapSize));
    if (heap == nullptr) {
        r.check(false, "capacity re-init");
        return 0;
    }
    void *blocks[1024];
    uint32_t count = 0;
    while (count < 1024) {
        void *p = o1heapAllocate(heap, request);
        if (p == nullptr)
            break;
        blocks[count++] = p;
    }
    const O1HeapDiagnostics diag = o1heapGetDiagnostics(heap);
    const double mib = 1024.0 * 1024.0;
    r.line("       request=%u B -> %u blocks, payload=%.2f MiB, arena=%.2f MiB",
           request, count, static_cast<double>(count) * request / mib,
           static_cast<double>(diag.allocated) / mib);
    r.check(count > 0, "capacity allocations succeed");
    r.check(count < 1024, "block count is not truncated by the probe cap");
    r.check(diag.allocated <= kHeapSize, "arena bytes do not exceed 48 MiB");
    for (uint32_t i = 0; i < count; ++i)
        o1heapFree(heap, blocks[i]);
    r.check(o1heapDoInvariantsHold(heap), "capacity measurement invariants");
    return count;
}

void test_heap(Reporter &r, uint8_t *rdram) {
    r.line("[T7] o1heap over the 48 MiB arena");
    uint8_t *base = rdram + kHeapOffset;
    O1HeapInstance *heap = o1heapInit(base, static_cast<uint32_t>(kHeapSize));
    r.check(heap != nullptr, "o1heapInit(48 MiB)");
    if (heap == nullptr)
        return;
    const O1HeapDiagnostics initial = o1heapGetDiagnostics(heap);
    r.line("       reported arena capacity: %u bytes (%.2f MiB)", initial.capacity,
           static_cast<double>(initial.capacity) / (1024.0 * 1024.0));
    /* Pinned o1heap: capacity = arena - sizeof(O1HeapInstance), padded to 16. */
    r.check_value("reported arena capacity", initial.capacity,
                  static_cast<uint32_t>(kHeapSize) - 160u);
    r.check(o1heapDoInvariantsHold(heap), "invariants after init");

    /* o1heap rounds each request up to a power of two, so payload capacity
     * depends on the request size. Measure the two representative classes. */
    const uint32_t capacity_64k = measure_capacity(r, base, 64u * 1024u);
    const uint32_t capacity_1m = measure_capacity(r, base, 1u << 20);
    r.check_value("64 KiB block count", capacity_64k, 383);
    r.check_value("1 MiB block count", capacity_1m, 23);

    heap = o1heapInit(base, static_cast<uint32_t>(kHeapSize));
    r.check(heap != nullptr, "o1heap re-init after capacity measurements");
    if (heap == nullptr)
        return;

    bool aligned = true;
    void *probe_blocks[8] = {};
    for (uint32_t i = 0; i < 8; ++i) {
        probe_blocks[i] = o1heapAllocate(heap, 64u * 1024u);
        if (probe_blocks[i] == nullptr) {
            aligned = false;
            break;
        }
        if (reinterpret_cast<uintptr_t>(probe_blocks[i]) % O1HEAP_ALIGNMENT != 0)
            aligned = false;
        std::memset(probe_blocks[i], 0xA5, 64u * 1024u);
    }
    r.check(aligned, "allocations succeed and are O1HEAP_ALIGNMENT-aligned");
    for (uint32_t i = 0; i < 8; ++i) {
        if (probe_blocks[i] != nullptr)
            o1heapFree(heap, probe_blocks[i]);
    }
    r.check(o1heapDoInvariantsHold(heap), "invariants after freeing probe blocks");
    r.check(o1heapAllocate(heap, static_cast<uint32_t>(kHeapSize)) == nullptr,
            "oversized allocation rejected");

    bool repeated_ok = true;
    for (uint32_t i = 0; i < 1000; ++i) {
        const uint32_t size = 16u + (i * 37u) % 4080u;
        void *p = o1heapAllocate(heap, size);
        if (p == nullptr) {
            repeated_ok = false;
            break;
        }
        std::memset(p, static_cast<int>(i & 0xFFu), size);
        o1heapFree(heap, p);
        if ((i % 250u) == 0 && !o1heapDoInvariantsHold(heap)) {
            repeated_ok = false;
            break;
        }
    }
    r.check(repeated_ok, "1000 allocation/free cycles");
    r.check(o1heapDoInvariantsHold(heap), "invariants after repeated cycles");

    /* o1heap rounds a request up to a power of two, so the largest usable bin
     * in a 48 MiB arena is 32 MiB. A request above that bin must fail; a 32 MiB
     * fragment minus one alignment unit must succeed. */
    r.check(o1heapAllocate(heap, 32u << 20) == nullptr,
            "allocation above the 32 MiB bin rejected");
    void *largest = o1heapAllocate(heap, (32u << 20) - O1HEAP_ALIGNMENT);
    r.check(largest != nullptr, "32 MiB fragment allocation succeeds");
    if (largest != nullptr)
        o1heapFree(heap, largest);
    r.check(o1heapDoInvariantsHold(heap), "invariants after maximum allocation");
}

} // namespace

int run_mem_probe(uint8_t *rdram, size_t size, WriteFn write, void *user) {
    Reporter r;
    r.write = write;
    r.user = user;

    if (rdram == nullptr || size != kRdramSize) {
        r.line("[mem-probe] invalid backing: rdram=%p size=%zu (expected %zu)",
               static_cast<const void *>(rdram), size, kRdramSize);
        r.line("[mem-probe] RESULT: FAIL");
        return 1;
    }

    r.line("[mem-probe] hypothesis: %u MiB backing, %llu MiB reserved, %llu MiB arena",
           kRdramMib, static_cast<unsigned long long>(kHeapOffset >> 20),
           static_cast<unsigned long long>(kHeapSize >> 20));

    test_backing(r, rdram, size);
    test_translation(r);
    test_sign_extension(r);
    test_byte_order(r, rdram);
    test_doubleword(r, rdram);
    test_reserved_region(r, rdram);
    test_bounds(r, rdram);
    test_heap(r, rdram);

    r.line("[mem-probe] SUMMARY checks=%d failures=%d", r.checks, r.failures);
    r.line("[mem-probe] RESULT: %s", r.failures == 0 ? "PASS" : "FAIL");
    return r.failures;
}

} // namespace sssv::memprobe
