/*
 * Producer -> translator -> Fast3D texture-cache regression for the intro
 * news-image invalidation.
 *
 * The real C producer fixture compiles the production compat macro against
 * the staged 2.0I GBI headers. Its packet goes through the real token
 * registry, the production translator with the real F3DEX acceptance table,
 * and the header-only SDK texture-cache core. The positive build must evict
 * both chunked (base + 0x800*k) and Sprite2D subregion (base + 0x280*y)
 * keys while keeping adjacent entries. The legacy exact-delete producer is
 * the controlled RED negative case; it must fail those range expectations.
 */

#include "intro_news_cache_producer.h"

#include "../src/f3dex_accept.h"
#include "../src/gfx_translate.h"
#include "fast/texture_cache.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

extern "C" {
void sssvnx_gfx_token_init(void);
uint32_t sssvnx_gfx_token_from_ptr(const void* ptr);
void* sssvnx_gfx_resolve(uint32_t token);
}

using namespace sssv_native;

namespace {

int g_checks = 0;
int g_failures = 0;

void Check(bool condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}

void* ResolveReal(void* /*user*/, uint32_t token) {
    return sssvnx_gfx_resolve(token);
}

int IsBigEndianZero(void* /*user*/, const void* /*target*/) {
    return 0;
}

int AcceptReal(void* /*user*/, uint32_t opcode, Microcode /*microcode*/) {
    return AcceptF3dexOpcode(static_cast<int8_t>(opcode));
}

uint32_t MakePacketWord(uint32_t w0, uint32_t w1, uint8_t* out) {
    std::memcpy(out + 0, &w0, 4);
    std::memcpy(out + 4, &w1, 4);
    return 8;
}

}  // namespace

int main() {
    alignas(16) uint8_t image[0x30000];
    std::memset(image, 0, sizeof(image));
    uint8_t* const base = image + 0x1000;

    sssvnx_gfx_token_init();
    SssvnxInvalPacket packet[4] = {};
    const unsigned int count =
        sssvnx_test_news_cache_emit(packet, base, 0x28000u);
    Check(count == 2, "producer emits invalidation plus G_ENDDL");

    alignas(16) uint32_t source[4] = {};
    MakePacketWord(packet[0].w0, packet[0].w1,
                   reinterpret_cast<uint8_t*>(&source[0]));
    MakePacketWord(packet[1].w0, packet[1].w1,
                   reinterpret_cast<uint8_t*>(&source[2]));
    alignas(16) uint64_t arena[64] = {};
    TranslatedList translated{};
    Diagnostics diag{};
    TokenResolver resolver{};
    resolver.resolve = &ResolveReal;
    resolver.is_big_endian = &IsBigEndianZero;
    resolver.accept_opcode = &AcceptReal;
    size_t arena_used = 0;
    const bool ok = TranslateList(
        source, sizeof(source), resolver, arena,
        sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
        Microcode::F3DEX, &diag, false);
    Check(ok, "producer invalidation list translates through production path");
    if (!ok) {
        std::printf("RESULT: FAIL checks=%d failures=%d\n", g_checks, g_failures);
        return 1;
    }
    Check(translated.word_count == 4, "translation keeps two packets");
    Check((translated.words[0] & 0xFF000000u) == 0x34000000u,
          "translated w0 keeps OTR_G_INVALTEXCACHE opcode");
#ifdef SSSVNX_TEST_LEGACY_PRODUCER
    Check((translated.words[0] & 0x00FFFFFFu) == 0,
          "legacy producer carries exact-delete zero length (negative control)");
#else
    Check((translated.words[0] & 0x00FFFFFFu) == 0x28000u,
          "range producer carries the 0x28000-byte mutable image length");
#endif
    Check(translated.words[1] == reinterpret_cast<uintptr_t>(base),
          "translated w1 resolves the full host image pointer");

    Fast::GfxTextureCache cache;
    Fast::TextureCacheNode* slots[4] = {};
    struct KeyCase {
        uint32_t offset;
        uint32_t size;
        uint32_t id;
    };
    const KeyCase keys[] = {
        { 0x000, 0x800, 1 },      // chunked base key
        { 0x800, 0x800, 2 },      // chunked offset key
        { 0x280, 0xF00, 3 },      // Sprite2D subregion key
        { 0x500, 0xF00, 4 },      // Sprite2D interior subregion key
        { 0x27F00, 0x800, 5 },    // last in-range chunk
        { 0x16000, 0x10000, 8 },  // title-logo alias (0x50000 - 0x3A000)
    };
    for (unsigned int i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        const Fast::TextureCacheKey key = Fast::MakeTextureCacheKey(
            base + keys[i].offset, 0, 2, 0, nullptr, nullptr, keys[i].size);
        cache.Insert(key, keys[i].id);
    }
    const Fast::TextureCacheKey below = Fast::MakeTextureCacheKey(
        base - 0x100, 0, 2, 0, nullptr, nullptr, 0x800);
    const Fast::TextureCacheKey above = Fast::MakeTextureCacheKey(
        base + 0x28000, 0, 2, 0, nullptr, nullptr, 0x800);
    cache.Insert(below, 6);
    cache.Insert(above, 7);
    const size_t before = cache.map.size();

    const size_t removed = cache.InvalidateCommand(
        translated.words[0], translated.words[1], slots, 4);
    Check(cache.map.size() == before - removed,
          "invalidated entries are removed from cache map");
    Check(cache.map.find(below) != cache.map.end(),
          "entry below range is preserved");
    Check(cache.map.find(above) != cache.map.end(),
          "entry at exclusive range end is preserved");
    for (unsigned int i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        const Fast::TextureCacheKey key = Fast::MakeTextureCacheKey(
            base + keys[i].offset, 0, 2, 0, nullptr, nullptr, keys[i].size);
        Check(cache.map.find(key) == cache.map.end(),
              "every chunk/subregion key in range is evicted");
    }
    Check(removed == sizeof(keys) / sizeof(keys[0]),
          "range invalidation removes exactly the in-range keys");

    if (g_failures != 0) {
        std::printf("RESULT: FAIL checks=%d failures=%d\n", g_checks,
                    g_failures);
        return 1;
    }
    std::printf("RESULT: PASS checks=%d failures=0\n", g_checks);
    return 0;
}
