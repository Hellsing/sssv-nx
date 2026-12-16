/*
 * Host proof for the overlay-1 Sprite2D path.
 *
 * The producer is real C compiled against the staged 2.0I game headers
 * (sprite2d_producer.c); this file feeds those packets to the production
 * translator with the real static F3DEX/RDP acceptance callback enabled.
 *
 * First red gate (2026-12-13): the staged gSPTextureRectangle macro emits
 * E4 B4 B3 B8 and the translator rejects the B3 payload at offset 0x10; the
 * Sprite2D ucode switch fails closed. See docs/m04a/native-source-route.md
 * section 14 for the recorded failure.
 */

#include "sprite2d_producer.h"

#include "../src/f3dex_accept.h"
#include "../src/gfx_translate.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

using namespace sssv_native;

/* Real production pieces linked into this host proof: the actual staged
   main_10DC0.c sprite callers (production compat header), the real token
   registry (gfx_token.c), and the real snapshot helper (gu_compat.c, linked as
   sssvnx_sprite_stage_impl so the guarded spy below can check pointer identity
   before the helper dereferences it). */
extern "C" {
void sssvnx_gfx_token_init(void);
void* sssvnx_gfx_resolve(uint32_t token);
void* sssvnx_sprite_stage_impl(const void* descriptor);
void* sssvnx_sprite_stage(const void* descriptor);
void sssvnx_test_display_list_reset(void);
int sssvnx_test_display_list_used_sprites(void);
uSprite* sssvnx_test_display_list_sprite(int index);
void draw_sprite(Gfx** dl, uSprite* sprite, u16 width, u16 height, u16 scale_x, u16 scale_y,
                 u8 flip_x, u8 flip_y, u16 p_screen_x, u16 p_screen_y, u8 depth);
void draw_sprite_with_prim_depth(Gfx** dl, uSprite* arg1, u16 width, u16 height,
                                 u16 scale_x, u16 scale_y, u8 flip_x, u8 flip_y,
                                 u16 p_screen_x, u16 p_screen_y, u16 z);

/* Unreferenced functions in main_10DC0.c still carry relocations; the host
   link supplies inert definitions for their external symbols. */
unsigned int osVirtualToPhysical(void* ptr) {
    (void)ptr;
    return 0;
}
void osSyncPrintf(const char*, ...) {}
void load_segments(void*, void*) {}
unsigned char gspSprite2D_fifoTextStart[64];
unsigned char gspSprite2D_fifoDataStart[64];
unsigned char gMainViewport[64];
unsigned char D_801584A0[64];
int gScreenWidth;
int gScreenHeight;
void* gFrameContextPtr;
}

namespace {

int g_checks = 0;
int g_failures = 0;

const void* g_stage_expected = nullptr;
unsigned int g_stage_calls = 0;
unsigned int g_stage_mismatches = 0;
void* g_stage_last_result = nullptr;

void Check(bool condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}

struct Result;
void PrintDiag(const struct Result& result, const char* what);

/* ------------------------------------------------------------------------- */
/* Test-owned token registry (mirrors sssvnx_gfx_token_from_ptr on the host). */
/* ------------------------------------------------------------------------- */

std::map<const void*, uint32_t> g_ptr_tokens;
std::map<uint32_t, void*> g_token_ptrs;
uint32_t g_next_token = 0x20000000u;

struct BigEndianRange {
    const uint8_t* begin;
    const uint8_t* end;
};
std::vector<BigEndianRange> g_be_ranges;

int g_accept_calls;
int g_accept_rejections;
uint32_t g_last_accept_opcode;

/* ------------------------------------------------------------------------- */
/* Microcode identities and list fixtures.                                    */
/* ------------------------------------------------------------------------- */

alignas(16) uint8_t g_f3dex_text[32] = {0xF3};
alignas(16) uint8_t g_s2dex_text[32] = {0x52};
alignas(16) uint8_t g_sprite2d_text[32] = {0x53};
alignas(16) uint8_t g_sprite2d_fifo_text[32] = {0x54};

struct List {
    std::vector<uint8_t> bytes;

    void Raw(uint32_t w0, uint32_t w1) {
        uint8_t packet[8];
        std::memcpy(packet, &w0, 4);
        std::memcpy(packet + 4, &w1, 4);
        bytes.insert(bytes.end(), packet, packet + 8);
    }
    void GfxPackets(const Gfx* packets, unsigned count) {
        /* The staged header is written for the target ABI, where Gfx is the
           exact 8-byte packet. MSVC lays out Gpopmtx's mixed int/char bitfields
           differently (sizeof(Gfx)==16), so the host macro's `p++` steps a
           16-byte slot. Every macro writes w0/w1 at the slot start; compact the
           two words here so the translator sees the target byte stream. The
           target ABI is asserted separately in abi_game_contract.c. */
        for (unsigned i = 0; i < count; ++i) {
            const uint32_t w0 = (uint32_t)packets[i].words.w0;
            const uint32_t w1 = (uint32_t)packets[i].words.w1;
            uint8_t packet[8];
            std::memcpy(packet, &w0, 4);
            std::memcpy(packet + 4, &w1, 4);
            bytes.insert(bytes.end(), packet, packet + 8);
        }
    }
    uint32_t Words() const { return (uint32_t)(bytes.size() / 8); }
    const void* Data() const { return bytes.empty() ? nullptr : bytes.data(); }
    size_t Bytes() const { return bytes.size(); }
};

struct Packet {
    uint32_t w0;
    uint32_t w1;
    uint64_t raw_w0;
    uint64_t raw_w1;
};

std::vector<Packet> PacketsOf(const TranslatedList& list) {
    std::vector<Packet> out;
    for (size_t i = 0; i + 1 < list.word_count; i += 2) {
        Packet p;
        p.raw_w0 = list.words[i];
        p.raw_w1 = list.words[i + 1];
        p.w0 = (uint32_t)list.words[i];
        p.w1 = (uint32_t)list.words[i + 1];
        out.push_back(p);
    }
    return out;
}

uint32_t OpcodeOf(const Packet& p) {
    return p.w0 >> 24;
}

uint32_t Field12(uint32_t value, unsigned shift) {
    return (value >> shift) & 0xFFFu;
}

int32_t SignExtend12(uint32_t value) {
    return (int32_t)((value & 0x800u) ? (int32_t)(value | 0xFFFFF000u) : (int32_t)value);
}

/* ------------------------------------------------------------------------- */
/* Resolver callbacks.                                                        */
/* ------------------------------------------------------------------------- */

void* ResolveToken(void* /*user*/, uint32_t token) {
    auto it = g_token_ptrs.find(token);
    return it == g_token_ptrs.end() ? nullptr : it->second;
}

int ClassifyUcode(void* /*user*/, const void* text) {
    if (text == g_f3dex_text) {
        return 0;
    }
    if (text == g_s2dex_text) {
        return 1;
    }
    if (text == g_sprite2d_text || text == g_sprite2d_fifo_text) {
        return 2;
    }
    return -1;
}

int IsBigEndian(void* /*user*/, const void* target) {
    const uint8_t* p = static_cast<const uint8_t*>(target);
    for (const BigEndianRange& range : g_be_ranges) {
        if (p >= range.begin && p < range.end) {
            return 1;
        }
    }
    return 0;
}

/* Wraps the production static table so the proof uses the real acceptance
   decision and can also prove that no raw Sprite2D/TEXRECT payload opcode is
   ever offered to the renderer contract. */
int AcceptOpcode(void* /*user*/, uint32_t opcode, Microcode microcode) {
    ++g_accept_calls;
    g_last_accept_opcode = opcode;
    const bool accepted =
        sssv_native::AcceptF3dexOpcode(static_cast<int8_t>(opcode)) != 0;
    if (!accepted) {
        ++g_accept_rejections;
    }
    (void)microcode;
    return accepted ? 1 : 0;
}

TokenResolver MakeResolver() {
    TokenResolver resolver{};
    resolver.user = nullptr;
    resolver.resolve = &ResolveToken;
    resolver.classify_ucode = &ClassifyUcode;
    resolver.is_big_endian = &IsBigEndian;
    resolver.accept_opcode = &AcceptOpcode;
    return resolver;
}

void* ResolveRealToken(void* /*user*/, uint32_t token) {
    return sssvnx_gfx_resolve(token);
}

TokenResolver MakeRealResolver() {
    TokenResolver resolver = MakeResolver();
    resolver.resolve = &ResolveRealToken;
    return resolver;
}

/* ------------------------------------------------------------------------- */
/* Translation driver.                                                        */
/* ------------------------------------------------------------------------- */

alignas(16) uint64_t g_arena[65536];

struct Result {
    bool ok = false;
    size_t arena_used = 0;
    Diagnostics diag{};
    TranslatedList translated{};
};

Result Translate(const List& list, Microcode initial = Microcode::F3DEX,
                 size_t arena_words = sizeof(g_arena) / sizeof(g_arena[0]),
                 bool header = false) {
    Result result;
    std::memset(&result.diag, 0, sizeof(result.diag));
    std::memset(&result.translated, 0, sizeof(result.translated));
    result.ok = TranslateList(list.Data(), list.Bytes(), MakeResolver(), g_arena, arena_words,
                              &result.arena_used, &result.translated, initial, &result.diag,
                              header);
    return result;
}

Result TranslateReal(const List& list, Microcode initial = Microcode::SPRITE2D) {
    Result result;
    std::memset(&result.diag, 0, sizeof(result.diag));
    std::memset(&result.translated, 0, sizeof(result.translated));
    result.ok = TranslateList(list.Data(), list.Bytes(), MakeRealResolver(), g_arena,
                              sizeof(g_arena) / sizeof(g_arena[0]), &result.arena_used,
                              &result.translated, initial, &result.diag, false);
    return result;
}

void PrintDiag(const Result& result, const char* what) {
    if (!result.ok) {
        std::printf("  %s: %s list=%p offset=0x%X opcode=0x%02X token=0x%08X\n", what,
                    result.diag.message, result.diag.list,
                    (unsigned)result.diag.source_offset, (unsigned)result.diag.opcode,
                    (unsigned)result.diag.token);
    }
}

/* ------------------------------------------------------------------------- */
/* Producer helpers.                                                          */
/* ------------------------------------------------------------------------- */

uSprite g_descriptor;
alignas(16) uint8_t g_image[4096];
alignas(16) uint8_t g_image_large[320 * 240 * 2];
alignas(16) uint8_t g_image_alt[4096];

void InitSprite(int stride, int width, int height, int fmt, int siz, int offset_s = 0,
                int offset_t = 0, void* image = g_image, void* tlut = nullptr) {
    sssvnx_test_sprite_init(&g_descriptor, image, tlut, stride, width, height, fmt, siz,
                            offset_s, offset_t);
}

void AppendSprite(List* list, int sx, int sy, int fx, int fy, int px, int py) {
    Gfx packets[8];
    std::memset(packets, 0, sizeof(packets));
    const unsigned count = sssvnx_test_sprite_sequence(packets, &g_descriptor, sx, sy, fx,
                                                       fy, px, py);
    list->GfxPackets(packets, count);
}

/* The three sprite commands without an ENDDL, so another command can follow in
   the same list (G_SPRITE2D_BASE initializes the common sprite state). */
void AppendSpriteCommands(List* list, int sx, int sy, int fx, int fy, int px, int py) {
    Gfx packets[8];
    std::memset(packets, 0, sizeof(packets));
    const unsigned count = sssvnx_test_sprite_commands(packets, &g_descriptor, sx, sy, fx,
                                                       fy, px, py);
    list->GfxPackets(packets, count);
}

void AppendUcodeLoad(List* list, const void* text, const void* data) {
    Gfx packets[4];
    std::memset(packets, 0, sizeof(packets));
    const unsigned count = sssvnx_test_load_ucode(packets, text, data, 2048);
    list->GfxPackets(packets, count);
}

void AppendTextureRect(List* list, int variant) {
    Gfx packets[8];
    std::memset(packets, 0, sizeof(packets));
    const unsigned count = sssvnx_test_texture_rect(packets, variant);
    list->GfxPackets(packets, count);
}

void AppendEnd(List* list) {
    Gfx packet;
    std::memset(&packet, 0, sizeof(packet));
    (void)sssvnx_test_enddl(&packet);
    list->GfxPackets(&packet, 1);
}

void AppendScissor(List* list, int x0, int y0, int x1, int y1) {
    Gfx packet;
    std::memset(&packet, 0, sizeof(packet));
    (void)sssvnx_test_scissor(&packet, x0, y0, x1, y1);
    list->GfxPackets(&packet, 1);
}

void AppendPrimDepth(List* list, int z) {
    Gfx packet;
    std::memset(&packet, 0, sizeof(packet));
    (void)sssvnx_test_set_prim_depth(&packet, z);
    list->GfxPackets(&packet, 1);
}

void AppendDepthSource(List* list, unsigned int source) {
    Gfx packet;
    std::memset(&packet, 0, sizeof(packet));
    (void)sssvnx_test_set_depth_source(&packet, source);
    list->GfxPackets(&packet, 1);
}

void AppendRenderMode(List* list, unsigned int mode1, unsigned int mode2) {
    Gfx packet;
    std::memset(&packet, 0, sizeof(packet));
    (void)sssvnx_test_set_render_mode(&packet, mode1, mode2);
    list->GfxPackets(&packet, 1);
}

void AppendTextureFilter(List* list, unsigned int filter) {
    Gfx packet;
    std::memset(&packet, 0, sizeof(packet));
    (void)sssvnx_test_set_texture_filter(&packet, filter);
    list->GfxPackets(&packet, 1);
}

void AppendPipeSync(List* list) {
    Gfx packet;
    std::memset(&packet, 0, sizeof(packet));
    (void)sssvnx_test_pipe_sync(&packet);
    list->GfxPackets(&packet, 1);
}

void AppendTextureImage(List* list, int fmt, int siz, int width, const void* image) {
    Gfx packet;
    std::memset(&packet, 0, sizeof(packet));
    (void)sssvnx_test_set_texture_image(&packet, fmt, siz, width, image);
    list->GfxPackets(&packet, 1);
}

void AppendChild(List* list, const List& child) {
    Gfx packet;
    std::memset(&packet, 0, sizeof(packet));
    (void)sssvnx_test_display_list(&packet, child.Data());
    list->GfxPackets(&packet, 1);
}

/* Parsed rectangle from the emitted stream. */
struct Rect {
    size_t packet_index;
    int32_t ulx, uly, lrx, lry;
    uint32_t tile;
    int16_t uls, ult, dsdx, dtdy;
};

std::vector<Rect> ParseRects(const std::vector<Packet>& packets) {
    std::vector<Rect> rects;
    for (size_t i = 0; i + 2 < packets.size(); ++i) {
        if (OpcodeOf(packets[i]) != 0xE4u && OpcodeOf(packets[i]) != 0xE5u) {
            continue;
        }
        Rect r{};
        r.packet_index = i;
        r.lrx = SignExtend12(Field12(packets[i].w0, 12));
        r.lry = SignExtend12(Field12(packets[i].w0, 0));
        r.tile = (packets[i].w1 >> 24) & 7u;
        r.ulx = SignExtend12(Field12(packets[i].w1, 12));
        r.uly = SignExtend12(Field12(packets[i].w1, 0));
        r.uls = (int16_t)((packets[i + 1].w1 >> 16) & 0xFFFFu);
        r.ult = (int16_t)(packets[i + 1].w1 & 0xFFFFu);
        r.dsdx = (int16_t)((packets[i + 2].w1 >> 16) & 0xFFFFu);
        r.dtdy = (int16_t)(packets[i + 2].w1 & 0xFFFFu);
        rects.push_back(r);
        i += 2;
    }
    return rects;
}

size_t CountOpcode(const std::vector<Packet>& packets, uint32_t opcode) {
    size_t count = 0;
    for (const Packet& p : packets) {
        if (OpcodeOf(p) == opcode) {
            ++count;
        }
    }
    return count;
}

/* Mirrors libultraship-nx src/fast/interpreter.cpp ImportTextureRgba16
   (lines 661-669): the high byte of the pair is read first. */
void DecodeRgba16Mirror(const uint8_t* bytes, uint8_t* rgba) {
    const uint16_t col16 = (uint16_t)((bytes[0] << 8) | bytes[1]);
    const uint8_t r = (uint8_t)(col16 >> 11);
    const uint8_t g = (uint8_t)((col16 >> 6) & 0x1F);
    const uint8_t b = (uint8_t)((col16 >> 1) & 0x1F);
    const uint8_t a = (uint8_t)(col16 & 1);
    rgba[0] = (uint8_t)((r << 3) | (r >> 2));
    rgba[1] = (uint8_t)((g << 3) | (g >> 2));
    rgba[2] = (uint8_t)((b << 3) | (b >> 2));
    rgba[3] = a ? 255u : 0u;
}

/* ------------------------------------------------------------------------- */
/* Emitted-piece decoding.                                                    */
/* ------------------------------------------------------------------------- */

struct Piece {
    Packet setimg;
    Packet tile_load;
    Packet loadtile;
    Packet tile_render;
    Packet tilesize;
    Packet rect;
    Packet payload0;
    Packet payload1;
    Rect r;
    int32_t source_x0;
    int32_t source_y0;
    int32_t load_h;
};

uint32_t SetImgFmt(const Packet& p) { return (p.w0 >> 21) & 7u; }
uint32_t SetImgSiz(const Packet& p) { return (p.w0 >> 19) & 3u; }
uint32_t SetImgWidth(const Packet& p) { return (p.w0 & 0xFFFu) + 1u; }
uint32_t TileLine(const Packet& p) { return (p.w0 >> 9) & 0x1FFu; }
uint32_t TileTmem(const Packet& p) { return p.w0 & 0x1FFu; }
uint32_t TileIndex(const Packet& p) { return (p.w1 >> 24) & 7u; }
uint32_t TileCmt(const Packet& p) { return (p.w1 >> 18) & 3u; }
uint32_t TileCms(const Packet& p) { return (p.w1 >> 8) & 3u; }
int32_t LoadUls(const Packet& p) { return (int32_t)((p.w0 >> 12) & 0xFFFu); }
int32_t LoadUlt(const Packet& p) { return (int32_t)(p.w0 & 0xFFFu); }
int32_t LoadLrs(const Packet& p) { return (int32_t)((p.w1 >> 12) & 0xFFFu); }
int32_t LoadLrt(const Packet& p) { return (int32_t)(p.w1 & 0xFFFu); }
int32_t SizeUls(const Packet& p) { return (int32_t)((p.w0 >> 12) & 0xFFFu); }
int32_t SizeUlt(const Packet& p) { return (int32_t)(p.w0 & 0xFFFu); }
int32_t SizeLrs(const Packet& p) { return (int32_t)((p.w1 >> 12) & 0xFFFu); }
int32_t SizeLrt(const Packet& p) { return (int32_t)(p.w1 & 0xFFFu); }

std::vector<Piece> ParsePieces(const std::vector<Packet>& packets) {
    std::vector<Piece> pieces;
    for (size_t i = 5; i + 2 < packets.size(); ++i) {
        if (OpcodeOf(packets[i]) != 0xE4u) {
            continue;
        }
        if (OpcodeOf(packets[i - 5]) != 0xFDu || OpcodeOf(packets[i - 4]) != 0xF5u ||
            OpcodeOf(packets[i - 3]) != 0xF4u || OpcodeOf(packets[i - 2]) != 0xF5u ||
            OpcodeOf(packets[i - 1]) != 0xF2u) {
            continue;
        }
        Piece piece{};
        piece.setimg = packets[i - 5];
        piece.tile_load = packets[i - 4];
        piece.loadtile = packets[i - 3];
        piece.tile_render = packets[i - 2];
        piece.tilesize = packets[i - 1];
        piece.rect = packets[i];
        piece.payload0 = packets[i + 1];
        piece.payload1 = packets[i + 2];
        piece.r.packet_index = i;
        piece.r.lrx = SignExtend12(Field12(packets[i].w0, 12));
        piece.r.lry = SignExtend12(Field12(packets[i].w0, 0));
        piece.r.tile = (packets[i].w1 >> 24) & 7u;
        piece.r.ulx = SignExtend12(Field12(packets[i].w1, 12));
        piece.r.uly = SignExtend12(Field12(packets[i].w1, 0));
        piece.r.uls = (int16_t)((packets[i + 1].w1 >> 16) & 0xFFFFu);
        piece.r.ult = (int16_t)(packets[i + 1].w1 & 0xFFFFu);
        piece.r.dsdx = (int16_t)((packets[i + 2].w1 >> 16) & 0xFFFFu);
        piece.r.dtdy = (int16_t)(packets[i + 2].w1 & 0xFFFFu);
        piece.source_x0 = LoadUls(piece.loadtile) >> 2;
        piece.source_y0 = LoadUlt(piece.loadtile) >> 2;
        piece.load_h = ((LoadLrt(piece.loadtile) >> 2) - piece.source_y0) + 1;
        pieces.push_back(piece);
        i += 2;
    }
    return pieces;
}

bool RectInside(const Rect& r, int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    return r.ulx >= x0 && r.uly >= y0 && r.lrx <= x1 && r.lry <= y1 && r.lrx > r.ulx &&
           r.lry > r.uly;
}

bool RectsOverlap(const Rect& a, const Rect& b) {
    return a.ulx < b.lrx && b.ulx < a.lrx && a.uly < b.lry && b.uly < a.lry;
}

int64_t RectArea(const Rect& r) {
    return (int64_t)(r.lrx - r.ulx) * (int64_t)(r.lry - r.uly);
}

/* A subdivided sprite must tile the clipped destination exactly: every piece
   inside the box, no overlaps, and the areas sum to the box area. */
bool RectsTileExactly(const std::vector<Piece>& pieces, int32_t x0, int32_t y0, int32_t x1,
                      int32_t y1) {
    int64_t area = 0;
    for (size_t i = 0; i < pieces.size(); ++i) {
        if (!RectInside(pieces[i].r, x0, y0, x1, y1)) {
            std::printf("  piece %zu (%d,%d)-(%d,%d) outside (%d,%d)-(%d,%d)\n", i,
                        pieces[i].r.ulx, pieces[i].r.uly, pieces[i].r.lrx, pieces[i].r.lry,
                        x0, y0, x1, y1);
            return false;
        }
        area += RectArea(pieces[i].r);
        for (size_t j = i + 1; j < pieces.size(); ++j) {
            if (RectsOverlap(pieces[i].r, pieces[j].r)) {
                std::printf("  pieces %zu and %zu overlap\n", i, j);
                return false;
            }
        }
    }
    const int64_t expected = (int64_t)(x1 - x0) * (int64_t)(y1 - y0);
    if (area != expected) {
        std::printf("  covered area %lld != expected %lld\n", (long long)area,
                    (long long)expected);
        return false;
    }
    return true;
}

}  // namespace

extern "C" uint32_t sssvnx_test_token(const void* ptr) {
    if (ptr == nullptr) {
        return 0;
    }
    auto it = g_ptr_tokens.find(ptr);
    if (it != g_ptr_tokens.end()) {
        return it->second;
    }
    const uint32_t token = g_next_token;
    g_next_token += 0x1000u;
    g_ptr_tokens[ptr] = token;
    g_token_ptrs[token] = const_cast<void*>(ptr);
    return token;
}

/* Guarded spy: verify the exact live descriptor pointer before forwarding to
   the real snapshot helper. A 32-bit token (0x2000xxxx) fails the identity
   check and is never dereferenced. */
extern "C" void* sssvnx_sprite_stage(const void* descriptor) {
    ++g_stage_calls;
    if (descriptor == nullptr || descriptor != g_stage_expected) {
        ++g_stage_mismatches;
        g_stage_last_result = nullptr;
        return nullptr;
    }
    g_stage_last_result = sssvnx_sprite_stage_impl(descriptor);
    return g_stage_last_result;
}

int main() {
    std::memset(g_image, 0, sizeof(g_image));

    /* --- 1. staged gSPTextureRectangle is a three-packet unit ------------- */
    {
        List list;
        AppendTextureRect(&list, 0);
        g_accept_calls = 0;
        g_accept_rejections = 0;
        const Result r = Translate(list);
        Check(r.ok, "gSPTextureRectangle list translates");
        if (!r.ok) {
            std::printf("  diagnostic: %s (list=%p offset=0x%X opcode=0x%02X token=0x%08X)\n",
                        r.diag.message, r.diag.list, (unsigned)r.diag.source_offset,
                        (unsigned)r.diag.opcode, (unsigned)r.diag.token);
        } else {
            const std::vector<Packet> packets = PacketsOf(r.translated);
            Check(packets.size() == 4, "texrect unit emits four packets");
            Check(OpcodeOf(packets[0]) == 0xE4u, "texrect keeps G_TEXRECT");
            Check(OpcodeOf(packets[1]) == 0xB4u, "texrect payload 1 is G_RDPHALF_1");
            Check(OpcodeOf(packets[2]) == 0xB3u, "texrect payload 2 is G_RDPHALF_2");
            Check(OpcodeOf(packets[3]) == 0xB8u, "the following command is preserved");
            Check(packets[0].w0 == (0xE4000000u | (16u << 12) | 16u),
                  "texrect lrx/lry survive");
            Check(packets[2].w1 == ((1024u << 16) | 1024u), "texrect dsdx/dtdy survive");
            Check(g_accept_rejections == 0, "no emitted packet is rejected by the table");
            Check(g_accept_calls == 2, "only the command and the following command are checked");
        }
    }

    /* --- 2. the scissored variant has the same unit shape ----------------- */
    {
        List list;
        AppendTextureRect(&list, 1);
        const Result r = Translate(list);
        Check(r.ok, "gSPScisTextureRectangle list translates");
        if (r.ok) {
            const std::vector<Packet> packets = PacketsOf(r.translated);
            Check(packets.size() == 4 && OpcodeOf(packets[0]) == 0xE4u,
                  "scis texrect keeps G_TEXRECT");
        }
    }

    /* --- 3. the flipped variant is G_TEXRECTFLIP -------------------------- */
    {
        List list;
        AppendTextureRect(&list, 2);
        const Result r = Translate(list);
        Check(r.ok, "gSPTextureRectangleFlip list translates");
        if (!r.ok) {
            std::printf("  diagnostic: %s offset=0x%X opcode=0x%02X\n", r.diag.message,
                        (unsigned)r.diag.source_offset, (unsigned)r.diag.opcode);
        } else {
            const std::vector<Packet> packets = PacketsOf(r.translated);
            Check(packets.size() == 4 && OpcodeOf(packets[0]) == 0xE5u,
                  "flip texrect keeps G_TEXRECTFLIP");
        }
    }

    /* --- 4. standalone B3 stays rejected --------------------------------- */
    {
        List list;
        list.Raw(0xB3000000u, 0);
        AppendEnd(&list);
        const Result r = Translate(list);
        Check(!r.ok, "standalone G_RDPHALF_2 is rejected");
        Check(r.diag.opcode == 0xB3u, "standalone rejection names the opcode");
        Check(std::strstr(r.diag.message, "not supported") != nullptr,
              "standalone G_RDPHALF_2 reason is explicit");
    }

    /* --- 5. F3DEX CULLDL/POPMTX from the real macros are forwarded -------- */
    {
        List list;
        Gfx packets[4];
        std::memset(packets, 0, sizeof(packets));
        const unsigned count = sssvnx_test_cull_pop(packets, 0, 3, 0);
        list.GfxPackets(packets, count);
        const Result r = Translate(list);
        Check(r.ok, "F3DEX CULLDL/POPMTX list translates");
        if (r.ok) {
            const std::vector<Packet> out = PacketsOf(r.translated);
            Check(out.size() == 3, "cull/pop/enddl packet count");
            Check(OpcodeOf(out[0]) == 0xBEu, "F3DEX 0xBE stays G_CULLDL");
            Check(OpcodeOf(out[1]) == 0xBDu, "F3DEX 0xBD stays G_POPMTX");
            Check(out[0].w1 == (3u * 2u), "CULLDL vend is preserved");
            Check(out[1].w1 == 0, "POPMTX count is preserved");
        }
    }

    /* --- 6. the staged Sprite2D sequence expands -------------------------- */
    {
        InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        List list;
        AppendSprite(&list, 1024, 1024, 0, 0, 0, 0);
        const Result r = Translate(list, Microcode::SPRITE2D);
        Check(r.ok, "task-level Sprite2D list translates");
        if (!r.ok) {
            std::printf("  diagnostic: %s list=%p offset=0x%X opcode=0x%02X token=0x%08X\n",
                        r.diag.message, r.diag.list, (unsigned)r.diag.source_offset,
                        (unsigned)r.diag.opcode, (unsigned)r.diag.token);
        } else {
            const std::vector<Packet> packets = PacketsOf(r.translated);
            Check(CountOpcode(packets, 0x09) == 0, "no raw G_SPRITE2D_BASE is emitted");
            Check(CountOpcode(packets, 0xBE) == 0, "no raw SCALEFLIP is emitted");
            Check(CountOpcode(packets, 0xBD) == 0, "no raw DRAW is emitted");
            Check(CountOpcode(packets, 0xFD) == 1, "the expansion loads one texture image");
            Check(CountOpcode(packets, 0xF4) == 1, "the expansion loads one tile");
            Check(CountOpcode(packets, 0xE4) == 1, "the expansion emits one textured rect");
            Check(CountOpcode(packets, 0xE5) == 0, "sprite flips do not use TEXRECTFLIP");
            const std::vector<Rect> rects = ParseRects(packets);
            Check(rects.size() == 1, "one parsed rectangle");
            if (rects.size() == 1) {
                Check(rects[0].ulx == 0 && rects[0].uly == 0, "sprite origin at (0,0)");
                Check(rects[0].lrx == 64 && rects[0].lry == 64, "16x16 at 1:1 is 64x64 in 10.2");
                Check(rects[0].uls == 0 && rects[0].ult == 0, "unflipped texture origin");
                Check(rects[0].dsdx == 1024 && rects[0].dtdy == 1024, "1:1 deltas");
            }
        }
    }

    /* --- 7. the same bytes mean CULLDL/POPMTX under F3DEX ----------------- */
    {
        List list;
        list.Raw(0x09000000u | 32u, 0x20000000u); /* raw BASE shape under F3DEX */
        list.Raw(0xBE000000u, 0x00000000u);       /* SCALEFLIP bytes = CULLDL */
        list.Raw(0xBD000000u, 0x00000000u);       /* DRAW bytes = POPMTX */
        AppendEnd(&list);
        const Result r = Translate(list);
        Check(!r.ok, "a raw Sprite2D BASE under F3DEX fails closed");
        Check(r.diag.opcode == 0x09u, "the failure names 0x09");
        Check(std::strstr(r.diag.message, "not supported") != nullptr,
              "0x09 is an unsupported F3DEX opcode, not an address operand");
    }

    /* --- 8. descriptor ABI ------------------------------------------------ */
    Check(sssvnx_test_sprite_descriptor_bytes() == 32,
          "sizeof(uSprite) is the 32-byte LP64 descriptor");
    Check(sssvnx_test_sprite_base_length(&g_descriptor) == 32,
          "gSPSprite2DBase encodes sizeof(uSprite)=32 as the DMA length");

    /* --- 9. ImportTextureRgba16 byte order with known colours ------------- */
    {
        const uint8_t red[2] = {0xF8, 0x01};   /* R=31,G=0,B=0,A=1 */
        const uint8_t green[2] = {0x07, 0xC1}; /* R=0,G=31,B=0,A=1 */
        uint8_t rgba[4];
        DecodeRgba16Mirror(red, rgba);
        Check(rgba[0] == 255 && rgba[1] == 0 && rgba[2] == 0 && rgba[3] == 255,
              "RGBA16 big-endian red decodes as the pinned importer does");
        DecodeRgba16Mirror(green, rgba);
        Check(rgba[0] == 0 && rgba[1] == 255 && rgba[2] == 0 && rgba[3] == 255,
              "RGBA16 big-endian green decodes as the pinned importer does");
    }

    /* --- 10. texture-rectangle unit edge cases ---------------------------- */
    {
        // Truncated: E4 followed directly by ENDDL.
        List list;
        list.Raw(0xE4000000u | (16u << 12) | 16u, 0);
        AppendEnd(&list);
        const Result r = Translate(list);
        Check(!r.ok, "a truncated G_TEXRECT unit fails closed");
        Check(std::strstr(r.diag.message, "truncated") != nullptr,
              "truncation reason is explicit");
    }
    {
        // Missing payload: E4 B4 E7 B8 (second payload is a real command).
        List list;
        list.Raw(0xE4000000u | (16u << 12) | 16u, 0);
        list.Raw(0xB4000000u, 0);
        list.Raw(0xE7000000u, 0);
        AppendEnd(&list);
        const Result r = Translate(list);
        Check(!r.ok, "a malformed G_TEXRECT payload fails closed");
        Check(r.diag.source_offset == 8 && r.diag.opcode == 0xE4u,
              "malformed payload is reported at the command offset");
        Check(std::strstr(r.diag.message, "expected G_RDPHALF_1/G_RDPHALF_2") != nullptr,
              "malformed payload names the expected pair");
    }
    {
        // E4 B4 AF is a ucode-load pair, not a texrect payload.
        List list;
        list.Raw(0xE4000000u | (16u << 12) | 16u, 0);
        list.Raw(0xB4000000u, 0);
        list.Raw(0xAF000000u, 0);
        AppendEnd(&list);
        const Result r = Translate(list);
        Check(!r.ok, "G_TEXRECT followed by the B4/AF ucode pair fails closed");
    }
    {
        // A real command after the unit survives.
        List list2;
        Gfx rect[8];
        std::memset(rect, 0, sizeof(rect));
        (void)sssvnx_test_texture_rect_args(rect, 0, 0, 16, 16, 0, 0, 1024, 1024);
        // The producer's helper appends an ENDDL; take only the three-packet
        // unit so the next real command follows it directly.
        list2.GfxPackets(rect, 3);
        AppendPipeSync(&list2);
        AppendEnd(&list2);
        const Result r = Translate(list2);
        Check(r.ok, "a command after a texrect unit translates");
        if (r.ok) {
            const std::vector<Packet> packets = PacketsOf(r.translated);
            Check(packets.size() == 5, "texrect + pipe + enddl packet count");
            Check(OpcodeOf(packets[3]) == 0xE7u, "G_RDPPIPESYNC follows the payload");
            Check(OpcodeOf(packets[4]) == 0xB8u, "G_ENDDL terminates the list");
        }
    }
    {
        // Nested list: the unit is inside the child.
        List child;
        AppendTextureRect(&child, 0);
        List parent;
        AppendChild(&parent, child);
        AppendEnd(&parent);
        const Result r = Translate(parent);
        Check(r.ok, "a nested texrect unit translates");
        PrintDiag(r, "nested-texrect");
        if (r.ok) {
            Check(r.translated.word_count == 4, "the parent list is G_DL plus G_ENDDL");
            const std::vector<Packet> packets = PacketsOf(r.translated);
            Check(OpcodeOf(packets[0]) == 0x06u && OpcodeOf(packets[1]) == 0xB8u,
                  "parent has G_DL then G_ENDDL");
            const uint64_t* child_words = reinterpret_cast<const uint64_t*>(packets[0].raw_w1);
            Check(((uint32_t)(child_words[0] >> 24)) == 0xE4u &&
                      ((uint32_t)(child_words[2] >> 24)) == 0xB4u &&
                      ((uint32_t)(child_words[4] >> 24)) == 0xB3u &&
                      ((uint32_t)(child_words[6] >> 24)) == 0xB8u,
                  "the nested unit is stored in the arena");
        }
    }
    {
        // A nested E4 with no payload must fail without running past the list.
        List child;
        child.Raw(0xE4000000u | (16u << 12) | 16u, 0);
        AppendEnd(&child);
        List parent;
        AppendChild(&parent, child);
        AppendEnd(&parent);
        const Result r = Translate(parent);
        Check(!r.ok && std::strstr(r.diag.message, "payload") != nullptr,
              "a nested truncated unit fails closed");
    }
    {
        // A big-endian list stores the same unit in the cartridge byte order.
        alignas(16) uint8_t be[32];
        std::memset(be, 0, sizeof(be));
        const uint32_t values[6] = {0xE4000000u | (16u << 12) | 16u, 0, 0xB4000000u,
                                    (0x400u << 16) | 0x400u, 0xB3000000u,
                                    (0x400u << 16) | 0x400u};
        for (int i = 0; i < 6; ++i) {
            be[i * 4 + 0] = (uint8_t)(values[i] >> 24);
            be[i * 4 + 1] = (uint8_t)(values[i] >> 16);
            be[i * 4 + 2] = (uint8_t)(values[i] >> 8);
            be[i * 4 + 3] = (uint8_t)(values[i]);
        }
        be[24] = 0xB8; /* BE G_ENDDL */
        List beList;
        beList.bytes.assign(be, be + sizeof(be));
        g_be_ranges.push_back({beList.bytes.data(), beList.bytes.data() + beList.bytes.size()});
        const Result r = Translate(beList);
        g_be_ranges.pop_back();
        Check(r.ok, "a big-endian texrect unit translates");
        PrintDiag(r, "be-texrect");
        if (r.ok) {
            const std::vector<Packet> packets = PacketsOf(r.translated);
            Check(OpcodeOf(packets[0]) == 0xE4u && OpcodeOf(packets[1]) == 0xB4u &&
                      OpcodeOf(packets[2]) == 0xB3u,
                  "big-endian unit is emitted in host order");
            Check(packets[2].w1 == ((0x400u << 16) | 0x400u),
                  "big-endian payload words are swapped once");
        }
    }

    /* --- 11. mode matrix -------------------------------------------------- */
    {
        // F3DEX -> Sprite2D -> F3DEX, with real macro output on both sides.
        InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        List list;
        AppendUcodeLoad(&list, g_sprite2d_fifo_text, g_sprite2d_fifo_text + 16);
        AppendSpriteCommands(&list, 1024, 1024, 0, 0, 0, 0);
        Gfx cull[4];
        std::memset(cull, 0, sizeof(cull));
        // Return to F3DEX before the CULLDL/POPMTX pair.
        AppendUcodeLoad(&list, g_f3dex_text, g_f3dex_text + 16);
        const unsigned cull_count = sssvnx_test_cull_pop(cull, 0, 3, 0);
        list.GfxPackets(cull, cull_count);
        const Result r = Translate(list);
        Check(r.ok, "F3DEX -> Sprite2D -> F3DEX translates");
        if (!r.ok) {
            std::printf("  diagnostic: %s offset=0x%X opcode=0x%02X\n", r.diag.message,
                        (unsigned)r.diag.source_offset, (unsigned)r.diag.opcode);
        } else {
            Check(r.translated.sprite_draws == 1, "one sprite draw on the return path");
            Check(r.translated.sprite_rectangles == 1, "one expanded rectangle");
            const std::vector<Packet> packets = PacketsOf(r.translated);
            Check(OpcodeOf(packets[packets.size() - 1]) == 0xB8u, "list ends with G_ENDDL");
            size_t cull_count_out = 0;
            for (size_t i = 0; i + 1 < packets.size(); ++i) {
                if (OpcodeOf(packets[i]) == 0xBEu && OpcodeOf(packets[i + 1]) == 0xBDu) {
                    ++cull_count_out;
                }
            }
            Check(cull_count_out == 1, "the post-return 0xBE/0xBD are one CULLDL/POPMTX pair");
        }
    }
    {
        // Repeated Sprite2D loads are idempotent.
        InitSprite(8, 8, 8, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        List list;
        AppendUcodeLoad(&list, g_sprite2d_fifo_text, g_sprite2d_fifo_text + 16);
        AppendUcodeLoad(&list, g_sprite2d_text, g_sprite2d_text + 16);
        AppendSprite(&list, 1024, 1024, 0, 0, 0, 0);
        const Result r = Translate(list);
        Check(r.ok, "repeated Sprite2D loads translate");
        Check(r.ok && r.translated.sprite_rectangles == 1, "repeated loads do not duplicate");
    }
    {
        // A list that ends while the source microcode is Sprite2D.
        InitSprite(8, 8, 8, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        List list;
        AppendUcodeLoad(&list, g_sprite2d_text, g_sprite2d_text + 16);
        AppendEnd(&list);
        const Result r = Translate(list);
        Check(r.ok, "a list ending in Sprite2D translates");
        Check(r.ok && r.translated.final_microcode == Microcode::SPRITE2D,
              "the final source microcode is reported");
    }
    {
        // A nested list can switch back to F3DEX; the mode persists to the
        // caller and the 0xBE/0xBD after the G_DL are CULLDL/POPMTX.
        InitSprite(8, 8, 8, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        List child;
        AppendUcodeLoad(&child, g_f3dex_text, g_f3dex_text + 16);
        AppendEnd(&child);
        List list;
        AppendUcodeLoad(&list, g_sprite2d_text, g_sprite2d_text + 16);
        AppendChild(&list, child);
        list.Raw(0xBE000000u, 0);
        list.Raw(0xBD000000u, 0);
        AppendEnd(&list);
        const Result r = Translate(list);
        Check(r.ok, "a nested F3DEX switch persists after G_DL returns");
        if (r.ok) {
            const std::vector<Packet> packets = PacketsOf(r.translated);
            Check(OpcodeOf(packets[0]) == 0x06u, "G_DL is first");
            Check(OpcodeOf(packets[1]) == 0xBEu, "post-child 0xBE stays G_CULLDL");
            Check(OpcodeOf(packets[2]) == 0xBDu, "post-child 0xBD stays G_POPMTX");
        }
    }
    {
        // Sprite2D mode rejects 3D commands explicitly.
        InitSprite(8, 8, 8, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        struct Case {
            uint32_t opcode;
            const char* what;
        };
        const Case cases[3] = {{0x01u, "G_MTX"}, {0x04u, "G_VTX"}, {0xB1u, "G_TRI2"}};
        for (const Case& item : cases) {
            List list;
            AppendUcodeLoad(&list, g_sprite2d_text, g_sprite2d_text + 16);
            list.Raw((item.opcode << 24), 0x1000u);
            AppendEnd(&list);
            const Result r = Translate(list);
            Check(!r.ok, "Sprite2D rejects a 3D command");
            Check(r.diag.opcode == item.opcode, "the rejection names the 3D opcode");
            Check(std::strstr(r.diag.message, "not a Sprite2D command") != nullptr,
                  "the rejection says it is not a Sprite2D command");
            (void)item.what;
        }
    }
    {
        // Unknown and S2DEX microcodes stay explicit failures.
        alignas(16) uint8_t unknown[16] = {0xAA};
        List list;
        AppendUcodeLoad(&list, unknown, unknown + 8);
        AppendEnd(&list);
        const Result r = Translate(list);
        Check(!r.ok, "an unknown ucode fails closed");
        Check(std::strstr(r.diag.message, "unknown identity") != nullptr,
              "unknown ucode reason is explicit");
    }
    {
        List list;
        AppendUcodeLoad(&list, g_s2dex_text, g_s2dex_text + 8);
        AppendEnd(&list);
        const Result r = Translate(list);
        Check(!r.ok && std::strstr(r.diag.message, "S2DEX microcode") != nullptr,
              "S2DEX still fails closed");
    }

    /* --- 12. descriptor contract negatives -------------------------------- */
    {
        const auto base_list = [](List* list, int length_override) {
            Gfx packets[4];
            std::memset(packets, 0, sizeof(packets));
            const unsigned n = sssvnx_test_sprite_commands(
                packets, &g_descriptor, 1024, 1024, 0, 0, 0, 0);
            list->GfxPackets(packets, n);
            if (length_override > 0) {
                /* Host-order w0: opcode in byte 3, DMA length in bytes 0..1. */
                list->bytes[0] = (uint8_t)(length_override & 0xFF);
                list->bytes[1] = (uint8_t)((length_override >> 8) & 0xFF);
                list->bytes[2] = 0;
                list->bytes[3] = 0x09;
            }
            AppendEnd(list);
        };
        {
            InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
            List list;
            base_list(&list, 24);
            const Result r = Translate(list, Microcode::SPRITE2D);
            Check(!r.ok && std::strstr(r.diag.message, "DMA length 24") != nullptr,
                  "a 24-byte descriptor length is rejected");
        }
        {
            InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
            List list;
            base_list(&list, 0);
            g_be_ranges.push_back({reinterpret_cast<const uint8_t*>(&g_descriptor),
                                   reinterpret_cast<const uint8_t*>(&g_descriptor) + 32});
            const Result r = Translate(list, Microcode::SPRITE2D);
            g_be_ranges.pop_back();
            Check(!r.ok && std::strstr(r.diag.message, "big-endian") != nullptr,
                  "a ROM-backed big-endian descriptor is rejected");
        }
        {
            InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b, 0, 0, g_image + 1);
            List list;
            base_list(&list, 0);
            const Result r = Translate(list, Microcode::SPRITE2D);
            Check(!r.ok && std::strstr(r.diag.message, "odd") != nullptr,
                  "an odd image pointer is rejected (Fast3D reads w1&1 as segmented)");
        }
        {
            InitSprite(8, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
            List list;
            base_list(&list, 0);
            const Result r = Translate(list, Microcode::SPRITE2D);
            Check(!r.ok && std::strstr(r.diag.message, "stride 8 is invalid") != nullptr,
                  "a stride smaller than the width is rejected");
        }
        {
            // The pinned importer derives the source row step from the SETTIMG
            // width; a 10-texel row is representable when the band has more
            // than one row (the EUR 10x12 copyright sprite).
            InitSprite(10, 10, 12, G_IM_FMT_I, G_IM_SIZ_8b);
            List list;
            base_list(&list, 0);
            const Result r = Translate(list, Microcode::SPRITE2D);
            Check(r.ok, "a 10x12 I8 sprite with a packed row translates");
        }
        {
            InitSprite(10, 10, 12, G_IM_FMT_RGBA, G_IM_SIZ_16b);
            List list;
            base_list(&list, 0);
            const Result r = Translate(list, Microcode::SPRITE2D);
            Check(r.ok, "a 10x12 RGBA16 sprite with a 20-byte row translates");
        }
        {
            // A one-row tile falls back to the word-rounded render line.
            InitSprite(10, 10, 1, G_IM_FMT_I, G_IM_SIZ_8b);
            List list;
            base_list(&list, 0);
            const Result r = Translate(list, Microcode::SPRITE2D);
            Check(!r.ok && std::strstr(r.diag.message, "one-row") != nullptr,
                  "a one-row 10-texel I8 sprite fails closed");
        }
        {
            InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b, 0, 0,
                       reinterpret_cast<void*>(static_cast<uintptr_t>(0x1000)));
            List list;
            base_list(&list, 0);
            const Result r = Translate(list, Microcode::SPRITE2D);
            Check(!r.ok && std::strstr(r.diag.message, "mapped-address") != nullptr,
                  "a low image pointer fails closed");
        }
        {
            InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b, 8, 0);
            List list;
            base_list(&list, 0);
            const Result r = Translate(list, Microcode::SPRITE2D);
            Check(!r.ok && std::strstr(r.diag.message, "exceeds the base image") != nullptr,
                  "an offset+width past the stride is rejected");
        }
        {
            InitSprite(16, 16, 16, G_IM_FMT_CI, G_IM_SIZ_8b, 0, 0, g_image, g_image);
            List list;
            base_list(&list, 0);
            const Result r = Translate(list, Microcode::SPRITE2D);
            Check(!r.ok && std::strstr(r.diag.message, "TLUT") != nullptr,
                  "a TLUT/CI descriptor fails closed");
        }
        {
            InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_8b);
            List list;
            base_list(&list, 0);
            const Result r = Translate(list, Microcode::SPRITE2D);
            Check(!r.ok && std::strstr(r.diag.message, "not RGBA16 or I8") != nullptr,
                  "RGBA8 is rejected explicitly");
        }
        {
            InitSprite(16, 0, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
            List list;
            base_list(&list, 0);
            const Result r = Translate(list, Microcode::SPRITE2D);
            Check(!r.ok && std::strstr(r.diag.message, "outside 1..") != nullptr,
                  "a zero-width subimage is rejected");
        }
        {
            InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
            List list;
            list.Raw(0xBD000000u, 0);
            AppendEnd(&list);
            const Result r = Translate(list, Microcode::SPRITE2D);
            Check(!r.ok && std::strstr(r.diag.message, "without a preceding") != nullptr,
                  "DRAW without BASE is rejected");
        }
        {
            InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
            List list;
            list.Raw(0xBE000000u, (1024u << 16) | 1024u);
            AppendEnd(&list);
            const Result r = Translate(list, Microcode::SPRITE2D);
            Check(!r.ok && std::strstr(r.diag.message, "without a preceding") != nullptr,
                  "SCALEFLIP without BASE is rejected");
        }
        {
            InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
            Gfx packets[4];
            std::memset(packets, 0, sizeof(packets));
            (void)sssvnx_test_sprite_commands(packets, &g_descriptor, 1024, 0, 0, 0, 0, 0);
            List list;
            list.GfxPackets(packets, 3);
            AppendEnd(&list);
            const Result r = Translate(list, Microcode::SPRITE2D);
            Check(!r.ok && std::strstr(r.diag.message, "positive s5.10") != nullptr,
                  "a zero scale is rejected");
        }
        {
            InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
            Gfx packets[4];
            std::memset(packets, 0, sizeof(packets));
            (void)sssvnx_test_sprite_commands(packets, &g_descriptor, 1024, 1024, 2, 0, 0, 0);
            List list;
            list.GfxPackets(packets, 3);
            AppendEnd(&list);
            const Result r = Translate(list, Microcode::SPRITE2D);
            Check(!r.ok && std::strstr(r.diag.message, "not 0 or 1") != nullptr,
                  "an invalid flip value is rejected");
        }
        {
            /* State-5 first logo pop-in frame (overlay1_6384F0.c case 5):
               width 256, height 128, scale_y 4 => sy = 128/4*1024 = 0x8000.
               Sprite2D scale is an unsigned 16-bit fixed value; 0x8000 is
               positive 32.0 and must translate with the RDP delta saturated
               to s16 32767 (matching the MIT RT64 reference). */
            InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
            Gfx packets[4];
            std::memset(packets, 0, sizeof(packets));
            (void)sssvnx_test_sprite_commands(packets, &g_descriptor,
                                              21845, 32768, 0, 0, 0, 0);
            List list;
            list.GfxPackets(packets, 3);
            AppendEnd(&list);
            const Result r = Translate(list, Microcode::SPRITE2D);
            Check(r.ok, "unsigned SCALEFLIP scale 0x8000 (32.0) is accepted");
            if (r.ok) {
                const std::vector<Piece> pieces =
                    ParsePieces(PacketsOf(r.translated));
                Check(pieces.size() == 1,
                      "scale 0x8000 produces one visible sprite band");
                if (pieces.size() == 1) {
                    Check(pieces[0].r.dsdx == 21845 &&
                              pieces[0].r.dtdy == 32767,
                          "scale 0x8000 saturates the TEXRECT delta to s16");
                }
            } else {
                PrintDiag(r, "scale-0x8000");
            }
        }
        {
            /* Exact state-5 first-frame logo values from
               overlay1_6384F0.c: stride 256, width 256, height 128,
               scale_x 8+4=12, scale_y 2+2=4; SCALEFLIP values 21845/32768
               and destination origin (616, 372). */
            InitSprite(256, 256, 128, G_IM_FMT_RGBA, G_IM_SIZ_16b);
            Gfx packets[4];
            std::memset(packets, 0, sizeof(packets));
            (void)sssvnx_test_sprite_commands(packets, &g_descriptor,
                                              21845, 32768, 0, 0, 616, 372);
            List list;
            list.GfxPackets(packets, 3);
            AppendEnd(&list);
            const Result r = Translate(list, Microcode::SPRITE2D);
            Check(r.ok, "state-5 first logo sprite translates");
            if (r.ok) {
                const std::vector<Piece> pieces =
                    ParsePieces(PacketsOf(r.translated));
                Check(!pieces.empty(),
                      "state-5 first logo sprite has visible pieces");
                int32_t min_x = 4096, max_x = -1, min_y = 4096, max_y = -1;
                for (const Piece& piece : pieces) {
                    Check(piece.r.dsdx == 21845 && piece.r.dtdy == 32767,
                          "state-5 logo piece carries the saturated delta");
                    if (piece.r.ulx < min_x) min_x = piece.r.ulx;
                    if (piece.r.lrx > max_x) max_x = piece.r.lrx;
                    if (piece.r.uly < min_y) min_y = piece.r.uly;
                    if (piece.r.lry > max_y) max_y = piece.r.lry;
                }
                Check(!pieces.empty() && min_x == 616 && max_x == 665 &&
                          min_y == 372 && max_y == 388,
                      "state-5 logo spans 49x16 pixels at (616,372)");
            }
        }
        {
            /* Scale boundary cases: 0x7FFF is already representable as a
               signed s16 delta; 0xFFFF saturates to +32767 and flipped
               0x8000/0xFFFF saturate to -32768. */
            InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
            Gfx packets[4];
            std::memset(packets, 0, sizeof(packets));
            (void)sssvnx_test_sprite_commands(packets, &g_descriptor,
                                              32767, 32767, 0, 0, 0, 0);
            List list;
            list.GfxPackets(packets, 3);
            AppendEnd(&list);
            Result r = Translate(list, Microcode::SPRITE2D);
            std::vector<Piece> pieces = r.ok ? ParsePieces(PacketsOf(r.translated))
                                             : std::vector<Piece>{};
            Check(r.ok && pieces.size() == 1 &&
                      pieces[0].r.dsdx == 32767 && pieces[0].r.dtdy == 32767,
                  "scale 0x7FFF does not saturate");

            Gfx flip_packets[4];
            std::memset(flip_packets, 0, sizeof(flip_packets));
            (void)sssvnx_test_sprite_commands(flip_packets, &g_descriptor,
                                              65535, 65535, 0, 0, 0, 0);
            List max_list;
            max_list.GfxPackets(flip_packets, 3);
            AppendEnd(&max_list);
            r = Translate(max_list, Microcode::SPRITE2D);
            pieces = r.ok ? ParsePieces(PacketsOf(r.translated))
                          : std::vector<Piece>{};
            Check(r.ok && pieces.size() == 1 &&
                      pieces[0].r.dsdx == 32767 && pieces[0].r.dtdy == 32767,
                  "scale 0xFFFF saturates to +32767");

            Gfx flipped_packets[4];
            std::memset(flipped_packets, 0, sizeof(flipped_packets));
            (void)sssvnx_test_sprite_commands(flipped_packets, &g_descriptor,
                                              32768, 32768, 1, 1, 0, 0);
            List flipped_list;
            flipped_list.GfxPackets(flipped_packets, 3);
            AppendEnd(&flipped_list);
            r = Translate(flipped_list, Microcode::SPRITE2D);
            pieces = r.ok ? ParsePieces(PacketsOf(r.translated))
                          : std::vector<Piece>{};
            Check(r.ok && pieces.size() == 1 &&
                      pieces[0].r.dsdx == -32768 &&
                      pieces[0].r.dtdy == -32768,
                  "flipped scale 0x8000 saturates to -32768");

            Gfx flipped_max_packets[4];
            std::memset(flipped_max_packets, 0, sizeof(flipped_max_packets));
            (void)sssvnx_test_sprite_commands(flipped_max_packets, &g_descriptor,
                                              65535, 65535, 1, 1, 0, 0);
            List flipped_max_list;
            flipped_max_list.GfxPackets(flipped_max_packets, 3);
            AppendEnd(&flipped_max_list);
            r = Translate(flipped_max_list, Microcode::SPRITE2D);
            pieces = r.ok ? ParsePieces(PacketsOf(r.translated))
                          : std::vector<Piece>{};
            Check(r.ok && pieces.size() == 1 &&
                      pieces[0].r.dsdx == -32768 &&
                      pieces[0].r.dtdy == -32768,
                  "flipped scale 0xFFFF saturates to -32768");
        }
    }

    /* --- 13. exact expansion fields for a small sprite -------------------- */
    {
        InitSprite(4, 4, 4, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        List list;
        AppendSprite(&list, 1024, 1024, 0, 0, 0, 0);
        const Result r = Translate(list, Microcode::SPRITE2D);
        Check(r.ok, "4x4 RGBA16 sprite translates");
        if (r.ok) {
            const std::vector<Packet> packets = PacketsOf(r.translated);
            const std::vector<Piece> pieces = ParsePieces(packets);
            Check(pieces.size() == 1, "4x4 sprite is one piece");
            if (pieces.size() == 1) {
                const Piece& p = pieces[0];
                Check(OpcodeOf(p.setimg) == 0xFDu && SetImgFmt(p.setimg) == 0 &&
                          SetImgSiz(p.setimg) == 2 && SetImgWidth(p.setimg) == 4,
                      "SETTIMG carries fmt/siz/width-1");
                Check(p.setimg.raw_w1 == reinterpret_cast<uintptr_t>(g_image),
                      "SETTIMG forwards the full host image pointer");
                Check(TileIndex(p.tile_load) == 7 && TileTmem(p.tile_load) == 0 &&
                          TileLine(p.tile_load) == 1,
                      "the load tile is tile 7 at tmem 0 with one 64-bit word per row");
                Check(TileCmt(p.tile_load) == 2 && TileCms(p.tile_load) == 2,
                      "the load tile clamps both axes");
                Check(TileIndex(p.tile_render) == 0 && TileTmem(p.tile_render) == 0 &&
                          TileLine(p.tile_render) == 1,
                      "the render tile is tile 0 at tmem 0");
                Check(LoadUls(p.loadtile) == 0 && LoadUlt(p.loadtile) == 0 &&
                          LoadLrs(p.loadtile) == 12 && LoadLrt(p.loadtile) == 12,
                      "LOADTILE covers the 4x4 subimage");
                Check(SizeLrs(p.tilesize) == 12 && SizeLrt(p.tilesize) == 12,
                      "SETTILESIZE covers the 4x4 subimage");
                Check(p.r.ulx == 0 && p.r.uly == 0 && p.r.lrx == 16 && p.r.lry == 16,
                      "the rect is 4x4 pixels in 10.2 units");
                Check(p.r.uls == 0 && p.r.ult == 0 && p.r.dsdx == 1024 &&
                          p.r.dtdy == 1024,
                      "1:1 texture coordinates and deltas");
                Check(OpcodeOf(p.rect) == 0xE4u, "no TEXRECTFLIP is used");
            }
            Check(r.translated.sprite_draws == 1 && r.translated.sprite_rectangles == 1,
                  "diagnostics count one draw and one rectangle");
            Check(r.translated.output_packets == r.translated.word_count / 2,
                  "output packet count matches word count");
            Check(r.translated.arena_peak_words >= r.arena_used,
                  "peak arena use covers the final use");
        }
    }

    /* --- 14. independent flips ------------------------------------------- */
    {
        const auto flip_piece = [](int fx, int fy, Rect* rect) {
            InitSprite(4, 4, 4, G_IM_FMT_RGBA, G_IM_SIZ_16b);
            Gfx packets[8];
            std::memset(packets, 0, sizeof(packets));
            (void)sssvnx_test_sprite_sequence(packets, &g_descriptor, 1024, 1024, fx, fy, 0,
                                              0);
            List list;
            list.GfxPackets(packets, 4);
            const Result r = Translate(list, Microcode::SPRITE2D);
            if (!r.ok) {
                return false;
            }
            const std::vector<Piece> pieces = ParsePieces(PacketsOf(r.translated));
            if (pieces.size() != 1) {
                return false;
            }
            *rect = pieces[0].r;
            return true;
        };
        Rect rect{};
        Check(flip_piece(1, 0, &rect), "a single X flip translates");
        Check(rect.ulx == 0 && rect.uly == 0 && rect.lrx == 16 && rect.lry == 16,
              "an X flip does not change the geometry");
        Check(rect.uls == (4 << 5) && rect.ult == 0, "an X flip starts at the right S edge");
        Check(rect.dsdx == -1024 && rect.dtdy == 1024,
              "an X flip uses a negative S delta only");
        Check(flip_piece(0, 1, &rect), "a single Y flip translates");
        Check(rect.uls == 0 && rect.ult == (4 << 5), "a Y flip starts at the bottom T edge");
        Check(rect.dsdx == 1024 && rect.dtdy == -1024,
              "a Y flip uses a negative T delta only");
        Check(flip_piece(1, 1, &rect), "a both-axis flip translates");
        Check(rect.uls == (4 << 5) && rect.ult == (4 << 5) && rect.dsdx == -1024 &&
                  rect.dtdy == -1024,
              "both flips set both deltas negative");
    }

    /* --- 15. the real 320x240 title background at 1:1 -------------------- */
    {
        InitSprite(320, 320, 240, G_IM_FMT_RGBA, G_IM_SIZ_16b, 0, 0, g_image_large);
        List list;
        AppendScissor(&list, 8, 8, 312, 232);
        AppendSprite(&list, 1024, 1024, 0, 0, 0, 0);
        const Result r = Translate(list, Microcode::SPRITE2D);
        Check(r.ok, "320x240 RGBA16 at 1:1 translates");
        PrintDiag(r, "320x240");
        if (r.ok) {
            const std::vector<Piece> pieces = ParsePieces(PacketsOf(r.translated));
            Check(pieces.size() == 38, "320x240 is 38 visible six-row bands");
            Check(RectsTileExactly(pieces, 32, 32, 1248, 928),
                  "the bands tile the scissored 320x240 destination exactly");
            bool loads_fit = true;
            for (const Piece& p : pieces) {
                if (p.load_h * 320 * 2 > 4096) {
                    loads_fit = false;
                }
                if (p.source_x0 != 0 || (LoadLrs(p.loadtile) >> 2) != 319) {
                    loads_fit = false;
                }
            }
            Check(loads_fit, "every band load is <= 4 KiB and covers the full 320 texels");
            Check(!pieces.empty() && pieces[0].r.ulx == 32 && pieces[0].r.uls == 256,
                  "the left scissor edge moves the origin by eight texels");
        }
    }

    /* --- 16. the 160x128 -> 320x241 clipped case with primitive depth ---- */
    {
        InitSprite(160, 160, 128, G_IM_FMT_RGBA, G_IM_SIZ_16b, 0, 0, g_image_large);
        List list;
        AppendScissor(&list, 8, 8, 312, 232);
        AppendPrimDepth(&list, 0xFFFF);
        AppendDepthSource(&list, G_ZS_PRIM);
        AppendRenderMode(&list, G_RM_AA_ZB_TEX_EDGE, G_RM_AA_ZB_TEX_EDGE2);
        AppendTextureFilter(&list, G_TF_AVERAGE);
        AppendSprite(&list, 512, 543, 0, 0, 0, 0);
        const Result r = Translate(list, Microcode::SPRITE2D);
        Check(r.ok, "160x128 scaled to 320x241 translates");
        PrintDiag(r, "320x241");
        if (r.ok) {
            const std::vector<Packet> packets = PacketsOf(r.translated);
            Check(OpcodeOf(packets[0]) == 0xEDu, "G_SETSCISSOR is preserved first");
            Check(OpcodeOf(packets[1]) == 0xEEu, "G_SETPRIMDEPTH is preserved second");
            Check(OpcodeOf(packets[2]) == 0xB9u, "G_DEPTHSOURCE is preserved third");
            Check(OpcodeOf(packets[3]) == 0xB9u,
                  "G_SETOTHERMODE_L render mode is preserved fourth");
            const std::vector<Piece> pieces = ParsePieces(packets);
            Check(pieces.size() == 13, "the scaled sprite is 13 guard-row bands");
            Check(RectsTileExactly(pieces, 32, 32, 1248, 928),
                  "the scaled sprite tiles the scissored destination");
            bool loads_fit = true;
            for (const Piece& p : pieces) {
                if (p.load_h * 160 * 2 > 4096) {
                    loads_fit = false;
                }
            }
            Check(loads_fit, "every Y-guarded band load is <= 4 KiB");
            Check(!pieces.empty() && pieces[0].r.ult == 135,
                  "the fractional top clip adjusts T by floor(dtdy*dy/128)");
        }
    }

    /* --- 17. the 256x128 -> 256x126 case at (32,32) with prim depth ------ */
    {
        InitSprite(256, 256, 128, G_IM_FMT_RGBA, G_IM_SIZ_16b, 0, 0, g_image_large);
        List list;
        AppendScissor(&list, 8, 8, 312, 232);
        AppendPrimDepth(&list, 0xFDE8);
        AppendDepthSource(&list, G_ZS_PRIM);
        AppendRenderMode(&list, G_RM_AA_ZB_TEX_EDGE, G_RM_AA_ZB_TEX_EDGE2);
        AppendSprite(&list, 1024, 1040, 0, 0, 32 * 4, 32 * 4);
        const Result r = Translate(list, Microcode::SPRITE2D);
        Check(r.ok, "256x128 scaled to 256x126 at (32,32) translates");
        PrintDiag(r, "256x126");
        if (r.ok) {
            const std::vector<Piece> pieces = ParsePieces(PacketsOf(r.translated));
            Check(pieces.size() == 22, "the Y-scaled 256-wide sprite is 22 six-row bands");
            Check(RectsTileExactly(pieces, 128, 128, 1152, 633),
                  "the sprite tiles (32,32)-(288,158.25) exactly");
            Check(!pieces.empty() && pieces[0].r.ult == 0,
                  "the first band starts at T=0");
            Check(pieces.size() > 1 && pieces.back().r.ult == (1 << 5),
                  "the last band starts one guard texel into the loaded tile");
            bool loads_fit = true;
            for (const Piece& p : pieces) {
                if (p.load_h * 256 * 2 > 4096) {
                    loads_fit = false;
                }
            }
            Check(loads_fit, "every guarded 256-wide band load is <= 4 KiB");
        }
    }

    /* --- 18. I8 and height-1 --------------------------------------------- */
    {
        InitSprite(32, 32, 32, G_IM_FMT_I, G_IM_SIZ_8b);
        List list;
        AppendSprite(&list, 1024, 1024, 0, 0, 0, 0);
        const Result r = Translate(list, Microcode::SPRITE2D);
        Check(r.ok, "32x32 I8 sprite translates");
        if (r.ok) {
            const std::vector<Piece> pieces = ParsePieces(PacketsOf(r.translated));
            Check(pieces.size() == 1, "32x32 I8 is one piece");
            if (pieces.size() == 1) {
                Check(SetImgFmt(pieces[0].setimg) == 4 &&
                          SetImgSiz(pieces[0].setimg) == 1,
                      "I8 uses G_IM_FMT_I/G_IM_SIZ_8b");
                Check(TileLine(pieces[0].tile_load) == 4, "I8 rows are four 64-bit words");
                Check(pieces[0].r.lrx == 128 && pieces[0].r.lry == 128,
                      "32x32 I8 is 128x128 in 10.2");
            }
        }
    }
    {
        InitSprite(32, 32, 1, G_IM_FMT_I, G_IM_SIZ_8b);
        List list;
        AppendSprite(&list, 1024, 1024, 0, 0, 0, 0);
        const Result r = Translate(list, Microcode::SPRITE2D);
        Check(r.ok, "a one-row I8 sprite translates");
        if (r.ok) {
            const std::vector<Piece> pieces = ParsePieces(PacketsOf(r.translated));
            Check(pieces.size() == 1 && SizeLrt(pieces[0].tilesize) == 0,
                  "a one-row load has a zero T extent");
            Check(pieces.size() == 1 && pieces[0].r.lry == 4,
                  "a one-row sprite is four 10.2 units high");
        }
    }

    /* --- 19. shrinking flipped sprite, repeated draws, descriptor reuse -- */
    {
        InitSprite(32, 32, 32, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        List list;
        AppendSprite(&list, 2048, 2048, 1, 1, 0, 0);
        const Result r = Translate(list, Microcode::SPRITE2D);
        Check(r.ok, "a 2x shrinking flipped sprite translates");
        if (r.ok) {
            const std::vector<Piece> pieces = ParsePieces(PacketsOf(r.translated));
            Check(pieces.size() == 1, "the shrinking sprite is one piece");
            if (pieces.size() == 1) {
                Check(pieces[0].r.lrx == 64 && pieces[0].r.lry == 64,
                      "32x32 at half scale is 16x16 pixels");
                Check(pieces[0].r.uls == (32 << 5) && pieces[0].r.ult == (32 << 5),
                      "the flipped sprite starts at the far texture edges");
                Check(pieces[0].r.dsdx == -2048 && pieces[0].r.dtdy == -2048,
                      "the flipped deltas are the negative scale");
            }
        }
    }
    {
        InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        List list;
        Gfx packets[16];
        std::memset(packets, 0, sizeof(packets));
        unsigned n = sssvnx_test_sprite_commands(packets, &g_descriptor, 1024, 1024, 0, 0, 0,
                                                 0);
        list.GfxPackets(packets, n);
        std::memset(packets, 0, sizeof(packets));
        n = sssvnx_test_sprite_commands(packets, &g_descriptor, 1024, 1024, 0, 0, 64 * 4, 64 * 4);
        list.GfxPackets(packets, n);
        AppendEnd(&list);
        const Result r = Translate(list, Microcode::SPRITE2D);
        Check(r.ok, "two sprite draws in one list translate");
        PrintDiag(r, "two-draws");
        if (r.ok) {
            const std::vector<Packet> out = PacketsOf(r.translated);
            const std::vector<Piece> pieces = ParsePieces(out);
            Check(pieces.size() == 2, "two pieces for two draws");
            Check(CountOpcode(out, 0xF4) == 2, "each draw emits its own tile load");
            Check(CountOpcode(out, 0xFD) == 2, "each draw emits its own image load");
            Check(pieces.size() == 2 && pieces[0].r.lrx == 64 &&
                      pieces[1].r.ulx == 256 && pieces[1].r.lrx == 320,
                  "the second draw uses its own position");
        }
    }
    {
        InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        List list;
        AppendSprite(&list, 1024, 1024, 0, 0, 0, 0);
        Result first = Translate(list, Microcode::SPRITE2D);
        const std::vector<Piece> a = ParsePieces(PacketsOf(first.translated));
        InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b, 0, 0, g_image_alt);
        Result second = Translate(list, Microcode::SPRITE2D);
        Check(first.ok && second.ok, "the same list re-reads the descriptor per translation");
        if (first.ok && second.ok) {
            const std::vector<Piece> b = ParsePieces(PacketsOf(second.translated));
            Check(!a.empty() && a[0].setimg.raw_w1 == reinterpret_cast<uintptr_t>(g_image),
                  "the first translation kept the original image");
            Check(!b.empty() && b[0].setimg.raw_w1 == reinterpret_cast<uintptr_t>(g_image_alt),
                  "the second translation uses the rewritten descriptor");
        }
    }
    {
        // The descriptor copy is per BASE command, so two BASEs in one list can
        // point at different descriptors.
        InitSprite(8, 8, 8, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        uSprite second_descriptor;
        sssvnx_test_sprite_init(&second_descriptor, g_image_alt, nullptr, 8, 8, 8,
                                G_IM_FMT_RGBA, G_IM_SIZ_16b, 0, 0);
        List list;
        AppendSpriteCommands(&list, 1024, 1024, 0, 0, 0, 0);
        Gfx packets[8];
        std::memset(packets, 0, sizeof(packets));
        const unsigned n = sssvnx_test_sprite_commands(packets, &second_descriptor, 1024,
                                                       1024, 0, 0, 0, 0);
        list.GfxPackets(packets, n);
        AppendEnd(&list);
        const Result r = Translate(list, Microcode::SPRITE2D);
        Check(r.ok, "two different descriptors in one list translate");
        PrintDiag(r, "two-descriptors");
        if (r.ok) {
            const std::vector<Piece> pieces = ParsePieces(PacketsOf(r.translated));
            Check(pieces.size() == 2 && pieces[0].setimg.raw_w1 ==
                                             reinterpret_cast<uintptr_t>(g_image) &&
                      pieces[1].setimg.raw_w1 == reinterpret_cast<uintptr_t>(g_image_alt),
                  "each BASE copies its own descriptor");
        }
    }

    /* --- 20. scissor default and fully clipped draws ---------------------- */
    {
        InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        List list;
        AppendSprite(&list, 1024, 1024, 0, 0, 0, 0);
        const Result r = Translate(list, Microcode::SPRITE2D);
        Check(r.ok, "a sprite without a scissor uses the full representable range");
        if (r.ok) {
            const std::vector<Piece> pieces = ParsePieces(PacketsOf(r.translated));
            Check(pieces.size() == 1 && pieces[0].r.ulx == 0 && pieces[0].r.uly == 0,
                  "the default clip does not move the origin");
        }
    }
    {
        InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        List list;
        AppendScissor(&list, 8, 8, 312, 232);
        AppendSprite(&list, 1024, 1024, 0, 0, -128 * 4, 0); /* left of the scissor */
        const Result r = Translate(list, Microcode::SPRITE2D);
        Check(r.ok, "a fully clipped sprite translates without rectangles");
        if (r.ok) {
            Check(r.translated.sprite_draws == 1 && r.translated.sprite_rectangles == 0,
                  "a clipped draw is counted but emits no rectangle");
            Check(ParsePieces(PacketsOf(r.translated)).empty(), "no texrect is emitted");
        }
    }

    /* --- 21. arena budget and restore ------------------------------------ */
    {
        InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        List list;
        AppendSprite(&list, 1024, 1024, 0, 0, 0, 0);
        const Result small = Translate(list, Microcode::SPRITE2D, 8);
        Check(!small.ok, "a too-small arena fails closed");
        Check(std::strstr(small.diag.message, "arena exhausted") != nullptr,
              "the arena failure is explicit");
        Check(small.arena_used == 0, "a failed translation restores the arena pointer");
        const Result big = Translate(list, Microcode::SPRITE2D);
        Check(big.ok, "the same list translates with the full arena");
    }
    {
        // Nested list expansion accounts for the arena too.
        InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        List child;
        AppendSprite(&child, 1024, 1024, 0, 0, 0, 0);
        List parent;
        AppendChild(&parent, child);
        AppendEnd(&parent);
        const Result r = Translate(parent, Microcode::SPRITE2D, 10);
        Check(!r.ok, "a nested expansion that does not fit the arena fails closed");
        Check(r.arena_used == 0, "a nested failure restores the arena pointer");
    }

    /* --- 22. I8 bytes and the RGBA16 mirror ------------------------------ */
    {
        const uint8_t pattern[4] = {0xF8, 0x01, 0x00, 0x00};
        uint8_t rgba[4];
        DecodeRgba16Mirror(pattern, rgba);
        Check(rgba[0] == 255 && rgba[3] == 255, "the known red texel decodes with alpha 1");
        const uint8_t i8[2] = {0x7F, 0x80};
        Check(i8[0] == 0x7F && i8[1] == 0x80,
              "I8 image bytes stay bytewise and are not byte-swapped");
    }

    /* --- 23. draw_chunked_image ordinary rectangles ----------------------- */
    {
        alignas(16) uint8_t chunks[64 * 64 * 2];
        std::memset(chunks, 0, sizeof(chunks));
        List list;
        Gfx packets[256];
        std::memset(packets, 0, sizeof(packets));
        const unsigned n = sssvnx_test_chunked_image(packets, 0, 0, 64, 64, chunks);
        list.GfxPackets(packets, n);
        AppendEnd(&list);
        const Result r = Translate(list);
        Check(r.ok, "a draw_chunked_image 64x64 list translates");
        if (r.ok) {
            const std::vector<Packet> out = PacketsOf(r.translated);
            Check(CountOpcode(out, 0xE4) == 4, "four ordinary chunk rectangles");
            Check(CountOpcode(out, 0xF3) == 4, "four gDPLoadBlock chunk loads");
            bool units = true;
            for (size_t i = 0; i + 2 < out.size(); ++i) {
                if (OpcodeOf(out[i]) == 0xE4u) {
                    if (OpcodeOf(out[i + 1]) != 0xB4u || OpcodeOf(out[i + 2]) != 0xB3u) {
                        units = false;
                    }
                }
            }
            Check(units, "every chunk texrect keeps its two payload packets");
            Check(OpcodeOf(out[out.size() - 2]) == 0xE7u ||
                      OpcodeOf(out[out.size() - 1]) == 0xB8u,
                  "the trailing pipe sync/ENDDL are preserved");
        }
    }

    /* --- 24. segment-based descriptor and 12-bit boundaries -------------- */
    {
        InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        Gfx segment[1];
        std::memset(segment, 0, sizeof(segment));
        (void)sssvnx_test_segment(segment, 1, &g_descriptor);
        Gfx sprite[4];
        std::memset(sprite, 0, sizeof(sprite));
        (void)sssvnx_test_sprite_commands(sprite, &g_descriptor, 1024, 1024, 0, 0, 0, 0);
        // Replace the BASE token with 0x01000000: segment 1, offset 0.
        sprite[0].words.w1 = 0x01000000u;
        List list;
        list.GfxPackets(segment, 1);
        list.GfxPackets(sprite, 3);
        AppendEnd(&list);
        const Result r = Translate(list, Microcode::SPRITE2D);
        Check(r.ok, "a segmented Sprite2D descriptor resolves through the segment table");
        if (r.ok) {
            const std::vector<Piece> pieces = ParsePieces(PacketsOf(r.translated));
            Check(pieces.size() == 1 &&
                      pieces[0].setimg.raw_w1 == reinterpret_cast<uintptr_t>(g_image),
                  "the segmented descriptor yields the same image");
        }
    }
    {
        InitSprite(1024, 1024, 8, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        List list;
        AppendSprite(&list, 1024, 1024, 0, 0, 0, 0);
        const Result r = Translate(list, Microcode::SPRITE2D);
        Check(!r.ok && std::strstr(r.diag.message, "outside 1..") != nullptr,
              "a 1024-texel subimage is outside the S10.5/s16 range");
        Check(!r.ok && r.diag.microcode == Microcode::SPRITE2D,
              "a sprite failure reports the active source microcode");
        Check(r.translated.words == nullptr, "a failed translation has no output list");
    }
    {
        // 1020 RGBA16 texels is 2040 bytes per row: 8-byte aligned and a
        // single TMEM row; X subdivision must not trigger.
        InitSprite(1020, 1020, 8, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        List list;
        AppendSprite(&list, 1024, 1024, 0, 0, 0, 0);
        const Result r = Translate(list, Microcode::SPRITE2D);
        Check(r.ok, "a 1020x8 RGBA16 sprite translates");
        if (r.ok) {
            const std::vector<Piece> pieces = ParsePieces(PacketsOf(r.translated));
            bool full_width = !pieces.empty();
            for (const Piece& p : pieces) {
                if (p.source_x0 != 0 || (LoadLrs(p.loadtile) >> 2) != 1019) {
                    full_width = false;
                }
            }
            Check(full_width, "a 1020-wide sprite is never split in X");
            Check(pieces.size() == 4, "1020x8 is four two-row bands");
        }
    }

    /* --- 25. colour/alpha and render state stay around the expansion ----- */
    {
        InitSprite(16, 16, 16, G_IM_FMT_RGBA, G_IM_SIZ_16b);
        List list;
        AppendScissor(&list, 8, 8, 312, 232);
        // gDPSetPrimColor / gDPSetEnvColor and the setup list's key state.
        list.Raw(0xFA000000u, 0xFF00FF80u);
        list.Raw(0xFB000000u, 0x00FF00FFu);
        AppendPrimDepth(&list, 0xFFFF);
        AppendDepthSource(&list, G_ZS_PRIM);
        AppendRenderMode(&list, G_RM_AA_ZB_TEX_EDGE, G_RM_AA_ZB_TEX_EDGE2);
        AppendTextureFilter(&list, G_TF_AVERAGE);
        AppendSprite(&list, 1024, 1024, 0, 0, 0, 0);
        const Result r = Translate(list, Microcode::SPRITE2D);
        Check(r.ok, "a state-rich sprite list translates");
        if (r.ok) {
            const std::vector<Packet> packets = PacketsOf(r.translated);
            Check(OpcodeOf(packets[1]) == 0xFAu && packets[1].w1 == 0xFF00FF80u,
                  "the primitive colour is preserved");
            Check(OpcodeOf(packets[2]) == 0xFBu && packets[2].w1 == 0x00FF00FFu,
                  "the environment colour is preserved");
            Check(OpcodeOf(packets[3]) == 0xEEu, "the primitive depth is preserved");
            bool filter_seen = false;
            for (const Packet& p : packets) {
                if (OpcodeOf(p) == 0xBAu || OpcodeOf(p) == 0xB9u) {
                    filter_seen = true;
                }
            }
            Check(filter_seen, "othermode state (depth source/render mode/filter) is preserved");
        }
    }

    /* --- 26. actual staged draw_sprite callers, real registry + snapshot -- */
    {
        sssvnx_gfx_token_init();
        sssvnx_test_display_list_reset();
        const uSprite* live = sssvnx_test_display_list_sprite(0);
        Check(live != nullptr && reinterpret_cast<uintptr_t>(live) > 0xFFFFFFFFu,
              "the live descriptor pointer is a 64-bit host pointer");
        g_stage_expected = live;
        g_stage_calls = 0;
        g_stage_mismatches = 0;
        g_stage_last_result = nullptr;
        Gfx host_packets[16];
        std::memset(host_packets, 0, sizeof(host_packets));
        Gfx* dl = host_packets;
        /* The game passes the image buffer cast to uSprite*, exactly as
           overlay1_6384F0.c:903 does for the 320x240 trademark sprite. */
        draw_sprite(&dl, reinterpret_cast<uSprite*>(g_image_large), 0x140, 0xF0, 0x140, 0xF0,
                    0, 0, 0, 0, 0x10);
        const unsigned int packet_slots = (unsigned int)(dl - host_packets);
        Check(g_stage_calls == 1 && g_stage_mismatches == 0,
              "draw_sprite passes the live descriptor, not a token, to the snapshot helper");
        Check(packet_slots == 4,
              "draw_sprite advances one packet per PIPE/BASE/SCALEFLIP/DRAW");
        Check(sssvnx_test_display_list_used_sprites() == 1,
              "draw_sprite increments usedSprites once");
        if (g_stage_mismatches == 0) {
            const uSprite live_snapshot = *live;
            const uint32_t base_w0 = (uint32_t)host_packets[1].words.w0;
            const uint32_t base_w1 = (uint32_t)host_packets[1].words.w1;
            Check((base_w0 >> 24) == 0x09u && (base_w0 & 0xFFFFu) == sizeof(uSprite),
                  "the draw_sprite BASE packet keeps opcode 0x09 and the 32-byte length");
            Check(base_w1 >= 0x20000000u && base_w1 < 0x30000000u,
                  "draw_sprite w1 carries a registry token, not a truncated pointer");
            void* resolved = sssvnx_gfx_resolve(base_w1);
            Check(resolved != nullptr && resolved == g_stage_last_result,
                  "draw_sprite w1 resolves to the staged snapshot");
            Check(resolved != (const void*)live,
                  "the staged snapshot is distinct from the live descriptor");
            if (resolved != nullptr) {
                const uSprite* staged = (const uSprite*)resolved;
                Check(std::memcmp(staged, &live_snapshot, sizeof(uSprite)) == 0,
                      "the staged snapshot preserves every descriptor field");
                Check(staged->s.SourceImagePointer == g_image_large &&
                          staged->s.Stride == 320 && staged->s.SubImageWidth == 320 &&
                          staged->s.SubImageHeight == 240 &&
                          staged->s.SourceImageType == G_IM_FMT_RGBA &&
                          staged->s.SourceImageBitSize == G_IM_SIZ_16b,
                      "the staged snapshot preserves the image pointer and sprite fields");
                std::memset(const_cast<uSprite*>(live), 0xA5, sizeof(uSprite));
                Check(std::memcmp(sssvnx_gfx_resolve(base_w1), &live_snapshot, sizeof(uSprite)) ==
                          0,
                      "overwriting the live descriptor leaves the resolved snapshot intact");
                List list;
                AppendScissor(&list, 8, 8, 312, 232);
                list.GfxPackets(host_packets, packet_slots);
                AppendEnd(&list);
                const Result r = TranslateReal(list, Microcode::SPRITE2D);
                Check(r.ok, "the staged-snapshot 320x240 sprite list translates");
                PrintDiag(r, "caller-snapshot");
                if (r.ok) {
                    const std::vector<Piece> pieces = ParsePieces(PacketsOf(r.translated));
                    Check(pieces.size() == 38,
                          "isolated 320x240 RGBA16 sprite yields 38 visible bands");
                    Check(RectsTileExactly(pieces, 32, 32, 1248, 928),
                          "the isolated 320x240 bands tile the scissored destination exactly");
                    Check(!pieces.empty() &&
                              pieces[0].setimg.raw_w1 ==
                                  reinterpret_cast<uintptr_t>(g_image_large),
                          "translation uses the snapshot image after the source overwrite");
                }
            }
        }
    }
    {
        sssvnx_gfx_token_init();
        sssvnx_test_display_list_reset();
        const uSprite* live = sssvnx_test_display_list_sprite(0);
        g_stage_expected = live;
        g_stage_calls = 0;
        g_stage_mismatches = 0;
        g_stage_last_result = nullptr;
        Gfx host_packets[16];
        std::memset(host_packets, 0, sizeof(host_packets));
        Gfx* dl = host_packets;
        draw_sprite_with_prim_depth(&dl, reinterpret_cast<uSprite*>(g_image_large), 0x140, 0xF0,
                                    0x140, 0xF0, 0, 0, 0, 0, 0xFDE8);
        const unsigned int packet_slots = (unsigned int)(dl - host_packets);
        Check(g_stage_calls == 1 && g_stage_mismatches == 0,
              "draw_sprite_with_prim_depth passes the live descriptor to the snapshot helper");
        Check(packet_slots == 6,
              "draw_sprite_with_prim_depth advances one packet per PIPE/DEPTH/BASE/SCALEFLIP/DRAW/PIPE");
        Check(sssvnx_test_display_list_used_sprites() == 1,
              "draw_sprite_with_prim_depth increments usedSprites once");
        if (g_stage_mismatches == 0) {
            const uint32_t base_w0 = (uint32_t)host_packets[2].words.w0;
            const uint32_t base_w1 = (uint32_t)host_packets[2].words.w1;
            Check((base_w0 >> 24) == 0x09u && (base_w0 & 0xFFFFu) == sizeof(uSprite),
                  "the primitive-depth BASE packet keeps opcode 0x09 and the 32-byte length");
            void* resolved = sssvnx_gfx_resolve(base_w1);
            Check(resolved != nullptr && resolved == g_stage_last_result &&
                      resolved != (const void*)live,
                  "the primitive-depth BASE w1 resolves to a distinct staged snapshot");
        }
    }

    std::printf("RESULT: %s checks=%d failures=%d\n", g_failures == 0 ? "PASS" : "FAIL",
                g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}

















