/*
 * Host regression for SSSV-NX framebuffer readback/conversion and the
 * guest<->renderer-owner synchronization contract.
 *
 * Compiles the real production modules:
 *   switch/native/src/framebuffer_readback.c
 *   switch/native/src/framebuffer_sync.cpp
 * with WSL GCC ASan+UBSan. This is a host memory-layout/conversion and
 * synchronization proof, not a Switch GPU readback proof.
 */

#include "../src/framebuffer_readback.h"
#include "../src/framebuffer_sync.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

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

std::mutex g_failLock;
std::string g_lastFailure;
int g_failureCount = 0;

std::string LastFailure() {
    std::lock_guard<std::mutex> lock(g_failLock);
    return g_lastFailure;
}

void ResetFailure() {
    std::lock_guard<std::mutex> lock(g_failLock);
    g_lastFailure.clear();
    g_failureCount = 0;
}

uint16_t PackRgba5551(uint32_t r, uint32_t g, uint32_t b, uint32_t a) {
    return (uint16_t)(((r & 31u) << 11) | ((g & 31u) << 6) | ((b & 31u) << 1) | (a & 1u));
}

/* Deterministic source pattern over the full upscaled frame. Pillarbox bars
   use a poison colour that must never reach the native 320x240 output. */
uint16_t PatternAt(uint32_t sx, uint32_t sy_top, const SssvFramebufferGeometry& g) {
    if (sx < g.content_x || sx >= g.content_x + g.content_width ||
        sy_top < g.content_y || sy_top >= g.content_y + g.content_height) {
        return 0x7C1Fu; /* poison bar colour, not produced by the active pattern */
    }
    return PackRgba5551(sx & 31u, sy_top & 31u, (sx + sy_top * 3u) & 31u,
                        (sx ^ sy_top) & 1u);
}

std::vector<uint16_t> MakePatternSource(uint32_t w, uint32_t h,
                                        const SssvFramebufferGeometry& g) {
    std::vector<uint16_t> source((size_t)w * h, 0);
    for (uint32_t sy_top = 0; sy_top < h; ++sy_top) {
        uint32_t bu_row = h - 1u - sy_top;
        for (uint32_t sx = 0; sx < w; ++sx) {
            source[(size_t)bu_row * w + sx] = PatternAt(sx, sy_top, g);
        }
    }
    return source;
}

struct TargetBuilder {
    SssvFramebufferTarget t{};
    TargetBuilder() {
        t.framebuffer_id = 0;
        t.source_width = 1280;
        t.source_height = 720;
        t.view_width = 1280;
        t.view_height = 720;
        t.viewport_x = 0;
        t.viewport_y = 0;
        t.viewport_width = 1280;
        t.viewport_height = 720;
    }
};

void WriteCanary(std::vector<uint8_t>& buffer, size_t offset, uint8_t seed) {
    for (size_t i = 0; i < 32; ++i) {
        buffer[offset + i] = (uint8_t)(seed + i * 7u);
    }
}

bool CanaryIntact(const std::vector<uint8_t>& buffer, size_t offset, uint8_t seed) {
    for (size_t i = 0; i < 32; ++i) {
        if (buffer[offset + i] != (uint8_t)(seed + i * 7u)) {
            return false;
        }
    }
    return true;
}

/* Host fake of the SDK/deko3d readback backend. */
struct FakeBackend {
    SssvFramebufferTarget target{};
    std::vector<uint16_t> source;
    int query_rc = SSSV_FB_OK;
    std::string query_reason;
    int read_rc = SSSV_FB_OK;
    std::string read_reason;
    bool leave_untouched = false;
    bool partial_write = false;
    int query_calls = 0;
    int read_calls = 0;
    int freeze_calls = 0;
    int last_fb_id = -1;
    uint32_t last_w = 0;
    uint32_t last_h = 0;
};

int FakeQuery(void* user, SssvFramebufferTarget* out, char* reason, size_t reason_size) {
    FakeBackend* fake = static_cast<FakeBackend*>(user);
    ++fake->query_calls;
    if (fake->query_rc != SSSV_FB_OK) {
        if (reason && reason_size) {
            std::snprintf(reason, reason_size, "%s", fake->query_reason.c_str());
        }
        return SSSV_FB_ERR;
    }
    *out = fake->target;
    return SSSV_FB_OK;
}

int FakeRead(void* user, int fb_id, uint32_t width, uint32_t height,
             uint16_t* out, char* reason, size_t reason_size) {
    FakeBackend* fake = static_cast<FakeBackend*>(user);
    ++fake->read_calls;
    fake->last_fb_id = fb_id;
    fake->last_w = width;
    fake->last_h = height;
    if (fake->read_rc != SSSV_FB_OK) {
        if (reason && reason_size) {
            std::snprintf(reason, reason_size, "%s", fake->read_reason.c_str());
        }
        return SSSV_FB_ERR;
    }
    if (fake->leave_untouched) {
        return SSSV_FB_OK;
    }
    if (fake->source.size() != (size_t)width * height) {
        if (reason && reason_size) {
            std::snprintf(reason, reason_size, "fake-source-size");
        }
        return SSSV_FB_ERR;
    }
    const size_t copy_pixels = fake->partial_write
                                   ? fake->source.size() / 2u
                                   : fake->source.size();
    std::memcpy(out, fake->source.data(), copy_pixels * sizeof(uint16_t));
    return SSSV_FB_OK;
}

void FakeInvalidate(void* user) {
    FakeBackend* fake = static_cast<FakeBackend*>(user);
    ++fake->freeze_calls;
}

SssvFramebufferReadbackOps MakeOps(FakeBackend* fake) {
    SssvFramebufferReadbackOps ops{};
    ops.user = fake;
    ops.query_target = &FakeQuery;
    ops.read_framebuffer = &FakeRead;
    ops.invalidate_texture_cache = &FakeInvalidate;
    return ops;
}

void TestGeometry() {
    char reason[128] = {0};
    SssvFramebufferGeometry g{};

    TargetBuilder b;
    Check(sssv_native_fb_geometry(&b.t, &g, reason, sizeof(reason)) == SSSV_FB_OK,
          "1280x720 geometry succeeds");
    Check(g.source_width == 1280 && g.source_height == 720, "1280x720 source dims");
    Check(g.content_x == 160 && g.content_y == 0, "1280x720 content origin (pillarbox 160)");
    Check(g.content_width == 960 && g.content_height == 720,
          "1280x720 content rect is full-height 4:3 960x720");

    TargetBuilder d;
    d.t.source_width = 1920;
    d.t.source_height = 1080;
    d.t.view_width = 1920;
    d.t.view_height = 1080;
    d.t.viewport_width = 1920;
    d.t.viewport_height = 1080;
    Check(sssv_native_fb_geometry(&d.t, &g, reason, sizeof(reason)) == SSSV_FB_OK,
          "1920x1080 geometry succeeds");
    Check(g.content_x == 240 && g.content_width == 1440 && g.content_height == 1080,
          "1920x1080 content rect 1440x1080 at x=240");

    TargetBuilder n;
    n.t.source_width = 320;
    n.t.source_height = 240;
    n.t.view_width = 320;
    n.t.view_height = 240;
    n.t.viewport_width = 320;
    n.t.viewport_height = 240;
    Check(sssv_native_fb_geometry(&n.t, &g, reason, sizeof(reason)) == SSSV_FB_OK,
          "320x240 geometry succeeds");
    Check(g.content_x == 0 && g.content_width == 320 && g.content_height == 240,
          "320x240 content fills the target");

    TargetBuilder bad = b;
    bad.t.view_width = 320;
    bad.t.view_height = 300; /* narrower than 4:3 */
    Check(sssv_native_fb_geometry(&bad.t, &g, reason, sizeof(reason)) == SSSV_FB_ERR,
          "aspect narrower than 4:3 fails closed");
    Check(reason[0] != '\0', "geometry failure has a reason");

    TargetBuilder zero = b;
    zero.t.source_width = 0;
    Check(sssv_native_fb_geometry(&zero.t, &g, reason, sizeof(reason)) == SSSV_FB_ERR,
          "zero source width fails closed");

    TargetBuilder out = b;
    out.t.viewport_x = 200;
    Check(sssv_native_fb_geometry(&out.t, &g, reason, sizeof(reason)) == SSSV_FB_ERR,
          "viewport extending past source fails closed");

    Check(sssv_native_fb_geometry(nullptr, &g, reason, sizeof(reason)) == SSSV_FB_ERR,
          "null target fails closed");
    Check(sssv_native_fb_geometry(&b.t, nullptr, reason, sizeof(reason)) == SSSV_FB_ERR,
          "null geometry output fails closed");
}

void TestConversionPatternAndRows() {
    TargetBuilder b;
    SssvFramebufferGeometry g{};
    char reason[128] = {0};
    Check(sssv_native_fb_geometry(&b.t, &g, reason, sizeof(reason)) == SSSV_FB_OK,
          "geometry setup for conversion");
    std::vector<uint16_t> source = MakePatternSource(1280, 720, g);

    std::vector<uint8_t> buffer(32 + SSSV_NATIVE_FB_BYTES + 32, 0xCC);
    WriteCanary(buffer, 0, 0x11);
    WriteCanary(buffer, 32 + SSSV_NATIVE_FB_BYTES, 0x44);
    uint8_t* dst = buffer.data() + 32;
    Check(sssv_native_fb_convert(source.data(), &g, dst, SSSV_NATIVE_FB_BYTES,
                                 reason, sizeof(reason)) == SSSV_FB_OK,
          "full conversion succeeds");
    Check(CanaryIntact(buffer, 0, 0x11), "prefix canary preserved");
    Check(CanaryIntact(buffer, 32 + SSSV_NATIVE_FB_BYTES, 0x44),
          "suffix canary preserved");

    bool all_match = true;
    bool any_bad = false;
    for (uint32_t ny = 0; ny < 240 && all_match; ++ny) {
        uint32_t sy_top = ((2u * ny + 1u) * g.content_height) / (2u * 240u);
        for (uint32_t nx = 0; nx < 320; ++nx) {
            uint32_t sx = g.content_x +
                          ((2u * nx + 1u) * g.content_width) / (2u * 320u);
            uint16_t expected = PatternAt(sx, g.content_y + sy_top, g);
            size_t di = ((size_t)ny * 320u + nx) * 2u;
            uint16_t stored = (uint16_t)((dst[di] << 8) | dst[di + 1]);
            if (stored != expected) {
                all_match = false;
                any_bad = true;
                break;
            }
        }
    }
    Check(all_match, "every native pixel matches centre-sampled source (channels, stride, rows, endianness)");
    Check(!any_bad, "no poison pillarbox pixel reached the native output");

    /* Confirm the poison bar colour really would fail if sampled. */
    bool poison_seen_in_source = false;
    for (uint32_t y = 0; y < 720 && !poison_seen_in_source; ++y) {
        if (source[(size_t)(719u - y) * 1280u + 0] == 0x7C1Fu) poison_seen_in_source = true;
    }
    Check(poison_seen_in_source, "synthetic source carries pillarbox poison");
}

void TestOrientationChannelsEndianAlpha() {
    SssvFramebufferGeometry g{};
    char reason[128] = {0};
    TargetBuilder b;
    Check(sssv_native_fb_geometry(&b.t, &g, reason, sizeof(reason)) == SSSV_FB_OK,
          "geometry setup for corner test");
    std::vector<uint16_t> source((size_t)1280 * 720, PackRgba5551(0, 0, 0, 1));

    auto put_top = [&](uint32_t sx, uint32_t sy_top, uint16_t v) {
        source[(size_t)(720u - 1u - sy_top) * 1280u + sx] = v;
    };
    /* Native sample centres for 3x scale: x=160+3*nx+1, y=3*ny+1. */
    put_top(161, 1, PackRgba5551(31, 0, 0, 1));    /* native (0,0): red opaque */
    put_top(1118, 1, PackRgba5551(0, 31, 0, 1));   /* native (319,0): green opaque */
    put_top(161, 718, PackRgba5551(0, 0, 31, 1));  /* native (0,239): blue opaque */
    put_top(1118, 718, PackRgba5551(0, 0, 0, 0));  /* native (319,239): transparent black */
    put_top(160 + 3 * 160 + 1, 3 * 120 + 1, PackRgba5551(17, 9, 23, 1));

    std::vector<uint8_t> out(SSSV_NATIVE_FB_BYTES, 0xAA);
    Check(sssv_native_fb_convert(source.data(), &g, out.data(), out.size(),
                                 reason, sizeof(reason)) == SSSV_FB_OK,
          "corner conversion succeeds");
    auto pixel_bytes = [&](uint32_t nx, uint32_t ny) {
        size_t i = ((size_t)ny * 320u + nx) * 2u;
        return std::pair<uint8_t, uint8_t>(out[i], out[i + 1]);
    };
    auto p00 = pixel_bytes(0, 0);
    auto p3190 = pixel_bytes(319, 0);
    auto p0239 = pixel_bytes(0, 239);
    auto p319239 = pixel_bytes(319, 239);
    auto pmid = pixel_bytes(160, 120);
    Check(p00.first == 0xF8 && p00.second == 0x01,
          "native (0,0) red 0xF801 big-endian bytes F8 01 (top row, channel order)");
    Check(p3190.first == 0x07 && p3190.second == 0xC1,
          "native (319,0) green 0x07C1 big-endian");
    Check(p0239.first == 0x00 && p0239.second == 0x3F,
          "native (0,239) blue 0x003F (bottom row, vertical flip correct)");
    Check(p319239.first == 0x00 && p319239.second == 0x00,
          "native (319,239) transparent black alpha bit 0");
    uint16_t expected_mid = PackRgba5551(17, 9, 23, 1);
    Check(pmid.first == (uint8_t)(expected_mid >> 8) &&
              pmid.second == (uint8_t)(expected_mid & 0xFF),
          "middle native pixel channel packing and BE storage");
}

void TestCapacityBoundsAndErrors() {
    SssvFramebufferGeometry g{};
    char reason[128] = {0};
    TargetBuilder b;
    Check(sssv_native_fb_geometry(&b.t, &g, reason, sizeof(reason)) == SSSV_FB_OK,
          "geometry setup for bounds");
    std::vector<uint16_t> source = MakePatternSource(1280, 720, g);

    std::vector<uint8_t> small(32 + SSSV_NATIVE_FB_BYTES - 1 + 32, 0x99);
    WriteCanary(small, 0, 0x22);
    WriteCanary(small, 32 + SSSV_NATIVE_FB_BYTES - 1, 0x55);
    Check(sssv_native_fb_convert(source.data(), &g, small.data() + 32,
                                 SSSV_NATIVE_FB_BYTES - 1,
                                 reason, sizeof(reason)) == SSSV_FB_ERR,
          "destination one byte short is rejected");
    bool small_untouched = CanaryIntact(small, 0, 0x22) &&
                           CanaryIntact(small, 32 + SSSV_NATIVE_FB_BYTES - 1, 0x55);
    for (size_t i = 32; i < 32 + SSSV_NATIVE_FB_BYTES - 1; ++i) {
        if (small[i] != 0x99) small_untouched = false;
    }
    Check(small_untouched, "failed conversion leaves destination and canaries untouched");

    SssvFramebufferGeometry bad = g;
    bad.content_x = 500;
    Check(sssv_native_fb_convert(source.data(), &bad, small.data() + 32,
                                 SSSV_NATIVE_FB_BYTES, reason, sizeof(reason)) == SSSV_FB_ERR,
          "out-of-bounds content geometry rejected");
    Check(sssv_native_fb_convert(nullptr, &g, small.data() + 32,
                                 SSSV_NATIVE_FB_BYTES, reason, sizeof(reason)) == SSSV_FB_ERR,
          "null source rejected");
    Check(sssv_native_fb_convert(source.data(), &g, nullptr,
                                 SSSV_NATIVE_FB_BYTES, reason, sizeof(reason)) == SSSV_FB_ERR,
          "null destination rejected");
    Check(sssv_native_fb_convert(source.data(), &g, small.data() + 32,
                                 SSSV_NATIVE_FB_BYTES, nullptr, 0) == SSSV_FB_OK,
          "null reason buffer is tolerated on valid conversion");

    /* Capture orchestration: success path. */
    FakeBackend fake;
    fake.target = b.t;
    fake.source = MakePatternSource(1280, 720, g);
    SssvFramebufferReadbackOps ops = MakeOps(&fake);
    std::vector<uint8_t> captureBuf(32 + SSSV_NATIVE_FB_BYTES + 32, 0xEE);
    WriteCanary(captureBuf, 0, 0x66);
    WriteCanary(captureBuf, 32 + SSSV_NATIVE_FB_BYTES, 0x77);
    reason[0] = '\0';
    Check(sssv_native_fb_capture(&ops, captureBuf.data() + 32,
                                 reason, sizeof(reason)) == SSSV_FB_OK,
          "capture succeeds with complete fake backend");
    Check(fake.query_calls == 1 && fake.read_calls == 1 && fake.freeze_calls == 1,
          "capture calls query, read and cache invalidation exactly once");
    Check(fake.last_fb_id == 0 && fake.last_w == 1280 && fake.last_h == 720,
          "capture passes selected fb id and full source dimensions to readback");
    Check(CanaryIntact(captureBuf, 0, 0x66) &&
              CanaryIntact(captureBuf, 32 + SSSV_NATIVE_FB_BYTES, 0x77),
          "capture preserves destination canaries");
    std::vector<uint8_t> direct_ref(SSSV_NATIVE_FB_BYTES, 0);
    Check(sssv_native_fb_convert(fake.source.data(), &g, direct_ref.data(),
                                 direct_ref.size(), reason,
                                 sizeof(reason)) == SSSV_FB_OK,
          "direct conversion for capture comparison");
    Check(std::memcmp(captureBuf.data() + 32, direct_ref.data(),
                      SSSV_NATIVE_FB_BYTES) == 0,
          "captured bytes equal direct conversion");

    /* Capture failure paths leave destination untouched and skip invalidation. */
    struct FailureCase {
        const char* name;
        int query_rc;
        int read_rc;
        bool untouched;
        bool bad_target;
        bool oversize;
        bool partial;
        const char* expected_reason;
    };
    const FailureCase cases[] = {
        {"query failure", SSSV_FB_ERR, SSSV_FB_OK, false, false, false, false, "query-fail"},
        {"read failure", SSSV_FB_OK, SSSV_FB_ERR, false, false, false, false, "read-fail"},
        {"sentinel unchanged", SSSV_FB_OK, SSSV_FB_OK, true, false, false, false, "unchanged"},
        {"partial readback", SSSV_FB_OK, SSSV_FB_OK, false, false, false, true, "incomplete"},
        {"bad geometry", SSSV_FB_OK, SSSV_FB_OK, false, true, false, false, "out-of-bounds"},
        {"oversized source", SSSV_FB_OK, SSSV_FB_OK, false, false, true, false, "too-large"},
    };
    for (const FailureCase& c : cases) {
        FakeBackend f = fake;
        f.freeze_calls = 0;
        f.read_calls = 0;
        f.query_calls = 0;
        f.target = b.t;
        f.query_rc = c.query_rc;
        f.query_reason = "query-fail";
        f.read_rc = c.read_rc;
        f.read_reason = "read-fail";
        f.leave_untouched = c.untouched;
        f.partial_write = c.partial;
        if (c.bad_target) {
            f.target.viewport_x = 400;
        }
        if (c.oversize) {
            f.target.source_width = 4096;
            f.target.source_height = 2048;
            f.target.view_width = 4096;
            f.target.view_height = 2048;
            f.target.viewport_width = 4096;
            f.target.viewport_height = 2048;
        }
        SssvFramebufferReadbackOps fops = MakeOps(&f);
        std::vector<uint8_t> buf(32 + SSSV_NATIVE_FB_BYTES + 32, 0xDD);
        WriteCanary(buf, 0, 0x31);
        WriteCanary(buf, 32 + SSSV_NATIVE_FB_BYTES, 0x41);
        char freason[128] = {0};
        Check(sssv_native_fb_capture(&fops, buf.data() + 32,
                                     freason, sizeof(freason)) == SSSV_FB_ERR,
              c.name);
        Check(f.freeze_calls == 0, "failed capture does not invalidate texture cache");
        Check(CanaryIntact(buf, 0, 0x31) &&
                  CanaryIntact(buf, 32 + SSSV_NATIVE_FB_BYTES, 0x41),
              "failed capture preserves canaries");
        bool untouched = true;
        for (size_t i = 32; i < 32 + SSSV_NATIVE_FB_BYTES; ++i) {
            if (buf[i] != 0xDD) untouched = false;
        }
        Check(untouched, "failed capture leaves destination untouched");
        Check(std::strstr(freason, c.expected_reason) != nullptr,
              "failed capture reports a specific reason");
    }

    Check(sssv_native_fb_capture(&ops, nullptr, reason, sizeof(reason)) == SSSV_FB_ERR,
          "capture rejects null destination");
    SssvFramebufferReadbackOps missing = ops;
    missing.read_framebuffer = nullptr;
    Check(sssv_native_fb_capture(&missing, captureBuf.data() + 32,
                                 reason, sizeof(reason)) == SSSV_FB_ERR,
          "capture rejects missing backend read callback");

    /* Direct geometry calls reject oversized view dimensions without overflow. */
    SssvFramebufferTarget huge = b.t;
    huge.view_width = 0x80000000u;
    huge.view_height = 0x80000000u;
    reason[0] = '\0';
    Check(sssv_native_fb_geometry(&huge, &g, reason, sizeof(reason)) == SSSV_FB_ERR,
          "geometry rejects oversized view dimensions");
    Check(std::strstr(reason, "too-large") != nullptr,
          "oversized view dimensions report a specific reason");
}

/* Synchronization tests. */
struct SyncState {
    FakeBackend backend{};
    SssvFramebufferReadbackOps ops{};
    int service_calls = 0;
    std::thread::id service_thread;
    std::atomic<int> order{0};
};

int SyncService(void* user, void* destination, char* reason, size_t reason_size) {
    SyncState* state = static_cast<SyncState*>(user);
    ++state->service_calls;
    state->service_thread = std::this_thread::get_id();
    state->order.fetch_add(1);
    return sssv_native_fb_capture(&state->ops, destination, reason, reason_size);
}

struct BlockingServiceState {
    std::mutex mutex;
    std::condition_variable cv;
    bool entered = false;
    bool release = false;
    int calls = 0;
};

int BlockingService(void* user, void* /*destination*/, char* /*reason*/,
                    size_t /*reason_size*/) {
    BlockingServiceState* state = static_cast<BlockingServiceState*>(user);
    std::unique_lock<std::mutex> lock(state->mutex);
    ++state->calls;
    state->entered = true;
    state->cv.notify_all();
    state->cv.wait(lock, [&] { return state->release; });
    return SSSV_FB_SYNC_OK;
}

void WaitForRequest() {
    for (int i = 0; i < 10000; ++i) {
        if (sssv_native_framebuffer_sync_has_request()) return;
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
}

void TestSyncService() {
    SssvFramebufferGeometry g{};
    char reason[128] = {0};
    TargetBuilder b;
    Check(sssv_native_fb_geometry(&b.t, &g, reason, sizeof(reason)) == SSSV_FB_OK,
          "geometry setup for sync tests");
    std::vector<uint16_t> source = MakePatternSource(1280, 720, g);
    std::vector<uint8_t> ref(SSSV_NATIVE_FB_BYTES, 0);
    Check(sssv_native_fb_convert(source.data(), &g, ref.data(), ref.size(),
                                 reason, sizeof(reason)) == SSSV_FB_OK,
          "reference conversion for sync tests");

    /* Successful request, renderer-owner thread execution, completion order. */
    ResetFailure();
    sssv_native_framebuffer_sync_reset();
    SyncState state;
    state.backend.target = b.t;
    state.backend.source = source;
    state.ops = MakeOps(&state.backend);
    sssv_native_framebuffer_sync_set_service(&SyncService, &state);
    std::vector<uint8_t> dst(32 + SSSV_NATIVE_FB_BYTES + 32, 0x5A);
    WriteCanary(dst, 0, 0x12);
    WriteCanary(dst, 32 + SSSV_NATIVE_FB_BYTES, 0x34);
    std::atomic<int> consumer_rc{-99};
    std::thread::id consumer_thread;
    std::thread guest([&] {
        consumer_thread = std::this_thread::get_id();
        consumer_rc.store(sssv_native_framebuffer_sync_consumer(dst.data() + 32));
    });
    WaitForRequest();
    Check(sssv_native_framebuffer_sync_has_request() == 1, "guest request becomes pending");
    Check(state.service_calls == 0, "service does not run on the guest thread");
    Check(sssv_native_framebuffer_sync_service_one() == 1, "main services pending request");
    Check(sssv_native_framebuffer_sync_service_one() == 0, "second service call is a no-op");
    guest.join();
    Check(consumer_rc.load() == SSSV_FB_SYNC_OK, "guest sees successful sync result");
    Check(state.service_calls == 1, "service callback called once");
    Check(state.service_thread == std::this_thread::get_id(),
          "service callback runs on the renderer-owner (test main) thread");
    Check(consumer_thread != state.service_thread, "guest and renderer threads are distinct");
    Check(state.backend.freeze_calls == 1, "sync invalidates texture cache on success");
    Check(CanaryIntact(dst, 0, 0x12) && CanaryIntact(dst, 32 + SSSV_NATIVE_FB_BYTES, 0x34),
          "sync preserves destination canaries");
    bool dst_matches = true;
    for (size_t i = 0; i < SSSV_NATIVE_FB_BYTES; ++i) {
        if (dst[32 + i] != ref[i]) dst_matches = false;
    }
    Check(dst_matches, "sync wrote coherent native framebuffer");
    Check(g_failureCount == 0, "successful sync records no failure");

    /* Failure propagation: reason reaches sticky failure marker. */
    ResetFailure();
    state.backend.read_rc = SSSV_FB_ERR;
    state.backend.read_reason = "fake-read-failure";
    state.backend.freeze_calls = 0;
    state.service_calls = 0;
    consumer_rc.store(-99);
    std::thread guestFail([&] {
        consumer_rc.store(sssv_native_framebuffer_sync_consumer(dst.data() + 32));
    });
    WaitForRequest();
    Check(sssv_native_framebuffer_sync_service_one() == 1, "failing request still serviced");
    guestFail.join();
    Check(consumer_rc.load() == SSSV_FB_SYNC_FAILED, "guest sees failed sync result");
    Check(g_failureCount == 1, "failed sync reports exactly one sticky failure");
    Check(LastFailure() == "fake-read-failure", "failed sync forwards exact service reason");
    Check(state.backend.freeze_calls == 0, "failed sync does not invalidate texture cache");

    /* Abort wakes a blocked guest without reporting failure. */
    ResetFailure();
    state.backend.read_rc = SSSV_FB_OK;
    state.service_calls = 0;
    consumer_rc.store(-99);
    std::thread guestAbort([&] {
        consumer_rc.store(sssv_native_framebuffer_sync_consumer(dst.data() + 32));
    });
    WaitForRequest();
    sssv_native_framebuffer_sync_abort();
    guestAbort.join();
    Check(consumer_rc.load() == SSSV_FB_SYNC_ABORTED, "abort wakes guest with ABORTED");
    Check(g_failureCount == 0, "abort is not reported as a run failure");

    /* Abort during an in-flight service waits for service completion and
       reports ABORTED without a sticky failure or destination release. */
    ResetFailure();
    sssv_native_framebuffer_sync_reset();
    BlockingServiceState blocking;
    sssv_native_framebuffer_sync_set_service(&BlockingService, &blocking);
    consumer_rc.store(-99);
    std::thread guestBlocking([&] {
        consumer_rc.store(sssv_native_framebuffer_sync_consumer(dst.data() + 32));
    });
    WaitForRequest();
    std::thread serviceThread([&] {
        sssv_native_framebuffer_sync_service_one();
    });
    {
        std::unique_lock<std::mutex> lock(blocking.mutex);
        blocking.cv.wait(lock, [&] { return blocking.entered; });
    }
    sssv_native_framebuffer_sync_abort();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    Check(consumer_rc.load() == -99,
          "consumer stays blocked while aborted service is in flight");
    {
        std::lock_guard<std::mutex> lock(blocking.mutex);
        blocking.release = true;
    }
    blocking.cv.notify_all();
    serviceThread.join();
    guestBlocking.join();
    Check(blocking.calls == 1, "blocking service called once");
    Check(consumer_rc.load() == SSSV_FB_SYNC_ABORTED,
          "abort during in-flight service returns ABORTED");
    Check(g_failureCount == 0,
          "abort during in-flight service is not a run failure");

    /* Two simultaneous guest consumers are serialized and each receives its
       own coherent destination. */
    ResetFailure();
    sssv_native_framebuffer_sync_reset();
    state.backend.read_rc = SSSV_FB_OK;
    state.backend.source = source;
    state.service_calls = 0;
    sssv_native_framebuffer_sync_set_service(&SyncService, &state);
    std::vector<uint8_t> dstB(32 + SSSV_NATIVE_FB_BYTES + 32, 0x6B);
    WriteCanary(dstB, 0, 0x56);
    WriteCanary(dstB, 32 + SSSV_NATIVE_FB_BYTES, 0x78);
    std::atomic<int> rcA{-99};
    std::atomic<int> rcB{-99};
    std::thread guestA([&] {
        rcA.store(sssv_native_framebuffer_sync_consumer(dst.data() + 32));
    });
    WaitForRequest();
    std::thread guestB([&] {
        rcB.store(sssv_native_framebuffer_sync_consumer(dstB.data() + 32));
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    Check(sssv_native_framebuffer_sync_service_one() == 1,
          "first concurrent consumer serviced");
    WaitForRequest();
    Check(sssv_native_framebuffer_sync_service_one() == 1,
          "second concurrent consumer serviced after first releases");
    guestA.join();
    guestB.join();
    Check(rcA.load() == SSSV_FB_SYNC_OK && rcB.load() == SSSV_FB_SYNC_OK,
          "both concurrent consumers receive OK");
    Check(state.service_calls == 2, "concurrent consumers produce two services");
    Check(std::memcmp(dst.data() + 32, ref.data(), ref.size()) == 0 &&
              std::memcmp(dstB.data() + 32, ref.data(), ref.size()) == 0,
          "both concurrent destinations hold the coherent frame");
    Check(CanaryIntact(dstB, 0, 0x56) &&
              CanaryIntact(dstB, 32 + SSSV_NATIVE_FB_BYTES, 0x78),
          "second concurrent destination canaries preserved");
    Check(g_failureCount == 0, "concurrent success records no failure");

    /* Repeated requests with changed frames must not reuse stale data. */
    ResetFailure();
    sssv_native_framebuffer_sync_reset();
    state.backend.read_rc = SSSV_FB_OK;
    state.backend.source = MakePatternSource(1280, 720, g);
    state.backend.freeze_calls = 0;
    state.service_calls = 0;
    sssv_native_framebuffer_sync_set_service(&SyncService, &state);
    for (int frame = 0; frame < 3; ++frame) {
        /* Vary every pixel deterministically per frame. */
        for (size_t i = 0; i < state.backend.source.size(); ++i) {
            state.backend.source[i] = (uint16_t)(state.backend.source[i] ^ (frame * 0x0421u));
        }
        std::vector<uint8_t> expected(SSSV_NATIVE_FB_BYTES, 0);
        Check(sssv_native_fb_convert(state.backend.source.data(), &g, expected.data(),
                                     expected.size(), reason, sizeof(reason)) == SSSV_FB_OK,
              "repeated frame reference conversion");
        std::fill(dst.begin() + 32, dst.begin() + 32 + SSSV_NATIVE_FB_BYTES, 0x00);
        consumer_rc.store(-99);
        std::thread guestRepeat([&] {
            consumer_rc.store(sssv_native_framebuffer_sync_consumer(dst.data() + 32));
        });
        WaitForRequest();
        Check(sssv_native_framebuffer_sync_service_one() == 1, "repeated request serviced");
        guestRepeat.join();
        Check(consumer_rc.load() == SSSV_FB_SYNC_OK, "repeated sync succeeds");
        Check(std::memcmp(dst.data() + 32, expected.data(), expected.size()) == 0,
              "repeated transition receives fresh frame, not stale data");
        Check(CanaryIntact(dst, 0, 0x12) &&
                  CanaryIntact(dst, 32 + SSSV_NATIVE_FB_BYTES, 0x34),
              "repeated sync preserves canaries");
    }
    Check(state.backend.freeze_calls == 3, "each repeated transition invalidates texture cache");

    /* Missing service and null destination fail closed. */
    ResetFailure();
    sssv_native_framebuffer_sync_reset();
    sssv_native_framebuffer_sync_set_service(nullptr, nullptr);
    Check(sssv_native_framebuffer_sync_consumer(dst.data() + 32) == SSSV_FB_SYNC_FAILED,
          "missing renderer service fails closed");
    Check(g_failureCount == 1, "missing service records failure");
    ResetFailure();
    sssv_native_framebuffer_sync_reset();
    sssv_native_framebuffer_sync_set_service(&SyncService, &state);
    Check(sssv_native_framebuffer_sync_consumer(nullptr) == SSSV_FB_SYNC_FAILED,
          "null destination fails closed");
    Check(g_failureCount == 1, "null destination records failure");

    /* Clean up the service and reset. */
    sssv_native_framebuffer_sync_abort();
    sssv_native_framebuffer_sync_set_service(nullptr, nullptr);
    sssv_native_framebuffer_sync_reset();
}

/* Negative control: the previous incorrect behaviour (read a 320x240 slice
   from the top-left of the upscaled frame with no crop/downscale/flip/BE swap)
   must be detected by the same expected pattern. */
bool LegacyNaiveCopy(const std::vector<uint16_t>& source_bottom_up,
                     uint8_t* out, size_t out_bytes) {
    if (out_bytes < SSSV_NATIVE_FB_BYTES) return false;
    /* Naive: take the first 320x240 entries in SDK order (bottom-up, host order)
       and write them as host-order uint16 values. */
    for (size_t i = 0; i < 320u * 240u; ++i) {
        uint16_t v = source_bottom_up[i];
        out[2 * i] = (uint8_t)(v & 0xFF);
        out[2 * i + 1] = (uint8_t)(v >> 8);
    }
    return true;
}

void TestNegativeControl() {
    SssvFramebufferGeometry g{};
    char reason[128] = {0};
    TargetBuilder b;
    Check(sssv_native_fb_geometry(&b.t, &g, reason, sizeof(reason)) == SSSV_FB_OK,
          "geometry setup for negative control");
    std::vector<uint16_t> source = MakePatternSource(1280, 720, g);
    std::vector<uint8_t> expected(SSSV_NATIVE_FB_BYTES, 0);
    Check(sssv_native_fb_convert(source.data(), &g, expected.data(), expected.size(),
                                 reason, sizeof(reason)) == SSSV_FB_OK,
          "reference conversion for negative control");
    std::vector<uint8_t> legacy(SSSV_NATIVE_FB_BYTES, 0);
    Check(LegacyNaiveCopy(source, legacy.data(), legacy.size()),
          "legacy naive copy runs");
    Check(std::memcmp(legacy.data(), expected.data(), expected.size()) != 0,
          "legacy top-left/host-order/unisized copy differs from native contract");
    std::printf("NEGATIVE_CONTROL: %s legacy naive framebuffer copy rejected\n",
                std::memcmp(legacy.data(), expected.data(), expected.size()) != 0
                    ? "PASS"
                    : "FAIL");
}

} // namespace

/* Sticky failure hook contract: production framebuffer_sync.cpp calls this
   symbol; tests record the reason. */
extern "C" void sssv_native_gfx_mark_failure(const char* reason) {
    std::lock_guard<std::mutex> lock(g_failLock);
    ++g_failureCount;
    g_lastFailure = reason != nullptr ? reason : "";
}

int main() {
    TestGeometry();
    TestConversionPatternAndRows();
    TestOrientationChannelsEndianAlpha();
    TestCapacityBoundsAndErrors();
    TestSyncService();
    TestNegativeControl();
    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
