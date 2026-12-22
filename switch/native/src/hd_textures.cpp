#include "hd_textures.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <libultraship/libultraship.h>
#include <ship/Context.h>
#include <ship/resource/ResourceManager.h>
#include <fast/interpreter.h>
#include <fast/resource/type/Texture.h>
#include <stb_image.h>

#include "hd_texture_core.h"
#include "sssvnx_assets.h"
#include "sssvnx_level.h"
#include "sssvnx_paths.h"

extern "C" {
/* Game-linked runtime buffers that hold RNC-decompressed images, level
   object data (segment 5) or the decompressed Comic Sans atlas. They are
   optional weak references so host / non-game builds still link this
   translation unit. */
extern unsigned char fontbuffer[57008] __attribute__((weak));
extern unsigned char D_80302E88[0xad578] __attribute__((weak));
extern unsigned char gfxspecific[SSSVNX_LEVEL_OBJECTS_CAPACITY]
    __attribute__((weak));
}

namespace {

std::atomic<uint32_t> g_cleared_revision{0};
std::atomic<uint32_t> g_last_logged_revision{0xFFFFFFFFu};
std::mutex g_request_mutex;
uint32_t g_requested_mask = 0;
bool g_request_pending = false;
uint32_t g_last_applied_mask = 0;
bool g_have_last_applied_mask = false;

bool ResolveAsset(void* /*user*/, const char* name, const void** base,
                  uint32_t* capacity, uint32_t* data_size) {
    if (name == nullptr || base == nullptr || capacity == nullptr ||
        data_size == nullptr) {
        return false;
    }
    if (std::strcmp(name, "fontbuffer") == 0) {
        if (reinterpret_cast<const void*>(fontbuffer) == nullptr) return false;
        *base = fontbuffer;
        *capacity = sizeof(fontbuffer);
        *data_size = sizeof(fontbuffer);
        return true;
    }
    if (std::strcmp(name, "D_80302E88") == 0) {
        if (reinterpret_cast<const void*>(D_80302E88) == nullptr) return false;
        *base = D_80302E88;
        *capacity = sizeof(D_80302E88);
        *data_size = sizeof(D_80302E88);
        return true;
    }
    if (std::strcmp(name, "gfxspecific") == 0) {
        if (reinterpret_cast<const void*>(gfxspecific) == nullptr) return false;
        *base = gfxspecific;
        *capacity = sizeof(gfxspecific);
        *data_size = sizeof(gfxspecific);
        return true;
    }
    for (uint32_t i = 0; i < g_sssvnx_asset_count; ++i) {
        const SssvnxAssetDescriptor& d = g_sssvnx_assets[i];
        if (d.name == nullptr || std::strcmp(d.name, name) != 0) continue;
        if (d.dest == nullptr) return false;
        const bool allowed =
            d.kind == SSSVNX_AK_IMAGE_RAW || d.kind == SSSVNX_AK_IMAGE_BIN ||
            d.kind == SSSVNX_AK_RAW8;
        if (!allowed) return false;
        *base = d.dest;
        *capacity = d.capacity;
        *data_size = d.size <= d.capacity ? d.size : d.capacity;
        return true;
    }
    return false;
}

bool DecodePng(void* /*user*/, const uint8_t* bytes, size_t size,
               uint32_t expected_width, uint32_t expected_height,
               std::vector<uint8_t>* rgba, char* reason, size_t reason_cap) {
    if (bytes == nullptr || rgba == nullptr || size == 0 ||
        size > 0x7FFFFFFFu || expected_width == 0 || expected_height == 0 ||
        expected_width > sssv_hd::kMaxDimension ||
        expected_height > sssv_hd::kMaxDimension) {
        if (reason != nullptr && reason_cap != 0) std::snprintf(reason, reason_cap, "decode-arg");
        return false;
    }
    int w = 0, h = 0, channels = 0;
    if (!stbi_info_from_memory(bytes, static_cast<int>(size), &w, &h, &channels)) {
        if (reason != nullptr && reason_cap != 0) {
            std::snprintf(reason, reason_cap, "png-info:%s", stbi_failure_reason());
        }
        return false;
    }
    if (w <= 0 || h <= 0 || static_cast<uint32_t>(w) != expected_width ||
        static_cast<uint32_t>(h) != expected_height) {
        if (reason != nullptr && reason_cap != 0) {
            std::snprintf(reason, reason_cap, "png-dimensions:%dx%d", w, h);
        }
        return false;
    }
    const uint64_t need = static_cast<uint64_t>(expected_width) *
                          expected_height * 4ull;
    if (need == 0 || need > sssv_hd::kMaxDecodedBytes) {
        if (reason != nullptr && reason_cap != 0) std::snprintf(reason, reason_cap, "png-size");
        return false;
    }
    unsigned char* pixels = stbi_load_from_memory(bytes, static_cast<int>(size),
                                                  &w, &h, &channels, 4);
    if (pixels == nullptr) {
        if (reason != nullptr && reason_cap != 0) {
            std::snprintf(reason, reason_cap, "png-load:%s", stbi_failure_reason());
        }
        return false;
    }
    if (w <= 0 || h <= 0 || static_cast<uint32_t>(w) != expected_width ||
        static_cast<uint32_t>(h) != expected_height) {
        stbi_image_free(pixels);
        if (reason != nullptr && reason_cap != 0) std::snprintf(reason, reason_cap, "png-decoded-dimensions");
        return false;
    }
    rgba->assign(pixels, pixels + static_cast<size_t>(need));
    stbi_image_free(pixels);
    return true;
}

bool RegisterTexture(void* /*user*/, const sssv_hd::Callbacks::RegisterInfo& info,
                     char* reason, size_t reason_cap) {
    Ship::Context* context = Ship::Context::GetRawInstance();
    if (context == nullptr) {
        if (reason != nullptr && reason_cap != 0) std::snprintf(reason, reason_cap, "no-context");
        return false;
    }
    auto rm = context->GetResourceManager();
    if (rm == nullptr) {
        if (reason != nullptr && reason_cap != 0) std::snprintf(reason, reason_cap, "no-resource-manager");
        return false;
    }
    if (info.resource_path == nullptr || info.rgba == nullptr ||
        info.rgba_size != static_cast<size_t>(info.hd_width) * info.hd_height * 4u) {
        if (reason != nullptr && reason_cap != 0) std::snprintf(reason, reason_cap, "texture-arg");
        return false;
    }
    try {
        auto init = std::make_shared<Ship::ResourceInitData>();
        init->Path = info.resource_path;
        init->Type = 0;
        init->ResourceVersion = 0;
        init->Id = 0;
        init->IsCustom = true;
        init->Format = RESOURCE_FORMAT_BINARY;
        init->ByteOrder = Ship::Endianness::Native;
        auto texture = std::make_shared<Fast::Texture>(init);
        texture->Type = Fast::TextureType::RGBA32bpp;
        texture->Width = static_cast<uint16_t>(info.hd_width);
        texture->Height = static_cast<uint16_t>(info.hd_height);
        texture->Flags = TEX_FLAG_LOAD_AS_IMG;
        texture->HByteScale = info.h_byte_scale;
        texture->VPixelScale = info.v_pixel_scale;
        auto buffer = std::make_shared<std::vector<char>>(info.rgba_size);
        if (!buffer->empty()) {
            std::memcpy(buffer->data(), info.rgba, info.rgba_size);
        }
        texture->mImageBuffer = buffer;
        texture->ImageData = reinterpret_cast<uint8_t*>(buffer->data());
        texture->ImageDataSize = static_cast<uint32_t>(buffer->size());
        rm->CacheExternalResource(info.resource_path, texture);
        return true;
    } catch (...) {
        if (reason != nullptr && reason_cap != 0) std::snprintf(reason, reason_cap, "allocation");
        return false;
    }
}

void UnregisterTexture(void* /*user*/, const char* resource_path) {
    if (resource_path == nullptr) return;
    Ship::Context* context = Ship::Context::GetRawInstance();
    if (context == nullptr) return;
    auto rm = context->GetResourceManager();
    if (rm != nullptr) {
        rm->UnloadResource(resource_path);
    }
}

sssv_hd::Callbacks MakeCallbacks() {
    sssv_hd::Callbacks callbacks{};
    callbacks.user = nullptr;
    callbacks.resolve_asset = &ResolveAsset;
    callbacks.decode_png = &DecodePng;
    callbacks.register_texture = &RegisterTexture;
    callbacks.unregister_texture = &UnregisterTexture;
    return callbacks;
}

struct GroupDefinition {
    const char* name;
    uint32_t mask;
};

constexpr GroupDefinition kGroups[] = {
    {"world", SSSV_HD_CAT_WORLD},
    {"interface", SSSV_HD_CAT_HUD | SSSV_HD_CAT_MENU | SSSV_HD_CAT_TITLE},
    {"text", SSSV_HD_CAT_FONT},
};

struct GroupSummary {
    uint32_t requested = 0;
    uint32_t active = 0;
    uint32_t loaded = 0;
    uint32_t expected = 0;
    uint64_t hits = 0;
    const char* status = "off";
    char reason[160] = "";
};

GroupSummary SummarizeGroup(const sssv_hd::StatusSnapshot& snapshot,
                            uint32_t mask) {
    GroupSummary summary;
    bool requested_any = false;
    bool requested_missing = false;
    for (int i = 0; i < 5; ++i) {
        const uint32_t bit = 1u << i;
        if ((mask & bit) == 0u) continue;
        const sssv_hd::CategoryStatus& category = snapshot.categories[i];
        summary.hits += category.hits;
        if (!category.requested) continue;
        requested_any = true;
        summary.expected += category.manifest_entries;
        summary.loaded += category.loaded_entries;
        if (!category.active) requested_missing = true;
        if (summary.reason[0] == '\0' && category.reason[0] != '\0') {
            std::snprintf(summary.reason, sizeof(summary.reason), "%s",
                          category.reason);
        }
    }
    if (!requested_any) {
        summary.status = "off";
        return summary;
    }
    summary.requested = 1;
    summary.active = requested_missing ? 0u : 1u;
    if (requested_missing && summary.loaded == 0) {
        summary.status = "fail";
    } else if (requested_missing) {
        summary.status = "partial";
    } else if (summary.expected == 0) {
        summary.status = "missing";
    } else if (summary.loaded == summary.expected) {
        summary.status = "ok";
    } else {
        summary.status = "partial";
    }
    if (summary.reason[0] == '\0' &&
        (requested_missing || summary.expected == 0)) {
        std::snprintf(summary.reason, sizeof(summary.reason), "no-entries");
    }
    return summary;
}

void LogGroupStatus(const sssv_hd::StatusSnapshot& snapshot) {
    for (const GroupDefinition& group : kGroups) {
        const GroupSummary summary = SummarizeGroup(snapshot, group.mask);
        std::printf("SSSV_NATIVE_HD group=%s requested=%u active=%u "
                    "entries=%u/%u hits=%llu status=%s reason=%s\n",
                    group.name, (unsigned)summary.requested,
                    (unsigned)summary.active, (unsigned)summary.loaded,
                    (unsigned)summary.expected,
                    (unsigned long long)summary.hits, summary.status,
                    summary.reason[0] != '\0' ? summary.reason : "-");
    }
    std::fflush(stdout);
}

void FillStatus(SssvHdStatus* out, const sssv_hd::StatusSnapshot& snapshot) {
    std::memset(out, 0, sizeof(*out));
    out->requested_mask = snapshot.requested_categories;
    out->active_mask = snapshot.active_categories;
    out->revision = snapshot.revision;
    out->loaded_entries = snapshot.loaded_entries;
    out->failed_categories = snapshot.failed_categories;
    out->ok = snapshot.ok ? 1u : 0u;
    std::snprintf(out->reason, sizeof(out->reason), "%s", snapshot.reason);
    for (int i = 0; i < 5; ++i) {
        const sssv_hd::CategoryStatus& category = snapshot.categories[i];
        out->categories[i].requested = category.requested ? 1u : 0u;
        out->categories[i].active = category.active ? 1u : 0u;
        out->categories[i].manifest_entries = category.manifest_entries;
        out->categories[i].loaded_entries = category.loaded_entries;
        out->categories[i].hits = category.hits;
        std::snprintf(out->categories[i].reason,
                      sizeof(out->categories[i].reason), "%s",
                      category.reason);
    }
}

}  // namespace

extern "C" void sssv_native_hd_status(SssvHdStatus* out) {
    if (out == nullptr) return;
    FillStatus(out, sssv_hd::instance().status());
}

extern "C" void sssv_native_hd_request(uint32_t categories) {
    std::lock_guard<std::mutex> lock(g_request_mutex);
    /* Coalesce duplicate requests (GUI init/restore/reapply) so an absent or
       malformed pack is not re-read on every frame. An actual Off -> On or
       mask transition still queues a fresh apply. */
    if ((g_request_pending && g_requested_mask == categories) ||
        (!g_request_pending && g_have_last_applied_mask &&
         g_last_applied_mask == categories)) {
        return;
    }
    g_requested_mask = categories;
    g_request_pending = true;
}

extern "C" void sssv_native_hd_process_pending(void) {
    uint32_t categories = 0;
    bool pending = false;
    {
        std::lock_guard<std::mutex> lock(g_request_mutex);
        if (g_request_pending) {
            pending = true;
            categories = g_requested_mask;
            g_request_pending = false;
        }
    }
    if (pending) sssv_native_hd_apply(categories);
}

extern "C" void sssv_native_hd_apply(uint32_t categories) {
    {
        std::lock_guard<std::mutex> lock(g_request_mutex);
        g_last_applied_mask = categories;
        g_have_last_applied_mask = true;
        /* Do not clear g_request_pending here: process_pending already
           consumed it, and a new request arriving during configure() must
           remain queued for the next frame boundary. */
    }
    sssv_hd::ConfigResult result =
        sssv_hd::instance().configure(categories, SSSVNX_GAME_TEXTURES_DIR, MakeCallbacks());
    const uint32_t last_logged =
        g_last_logged_revision.load(std::memory_order_relaxed);
    if (result.revision != last_logged) {
        g_last_logged_revision.store(result.revision, std::memory_order_relaxed);
        std::printf("SSSV_NATIVE_HD configured mask=0x%X active=0x%X entries=%u "
                    "failed=%u rev=%u ok=%d reason=%s\n",
                    (unsigned)categories, (unsigned)result.active_categories,
                    (unsigned)result.loaded_entries,
                    (unsigned)result.failed_categories, (unsigned)result.revision,
                    result.ok ? 1 : 0,
                    result.reason[0] != '\0' ? result.reason : "-");
        LogGroupStatus(sssv_hd::instance().status());
    }
}

extern "C" const char* sssv_native_hd_resolve_texture(const void* addr, uint32_t w0) {
    return sssv_hd::instance().resolve(addr, w0);
}

extern "C" uint32_t sssv_native_hd_revision(void) {
    return sssv_hd::instance().revision();
}

extern "C" void sssv_native_hd_shutdown(void) {
    {
        std::lock_guard<std::mutex> lock(g_request_mutex);
        g_request_pending = false;
        g_requested_mask = 0;
        g_last_applied_mask = 0;
        g_have_last_applied_mask = false;
    }
    const sssv_hd::StatusSnapshot final_status = sssv_hd::instance().status();
    if (final_status.requested_categories != 0u ||
        final_status.loaded_entries != 0u) {
        const GroupSummary world = SummarizeGroup(final_status, SSSV_HD_CAT_WORLD);
        const GroupSummary ui = SummarizeGroup(
            final_status,
            SSSV_HD_CAT_HUD | SSSV_HD_CAT_MENU | SSSV_HD_CAT_TITLE);
        const GroupSummary text = SummarizeGroup(final_status, SSSV_HD_CAT_FONT);
        std::printf("SSSV_NATIVE_HD summary requested=0x%X active=0x%X "
                    "loaded=%u hits_world=%llu hits_interface=%llu "
                    "hits_text=%llu\n",
                    (unsigned)final_status.requested_categories,
                    (unsigned)final_status.active_categories,
                    (unsigned)final_status.loaded_entries,
                    (unsigned long long)world.hits,
                    (unsigned long long)ui.hits,
                    (unsigned long long)text.hits);
        std::fflush(stdout);
    }
    /* Release cached SDK resources through the same unregister path as an
       Off transition before dropping the in-memory entries. */
    (void)sssv_hd::instance().configure(0u, SSSVNX_GAME_TEXTURES_DIR,
                                        MakeCallbacks());
    sssv_hd::instance().shutdown();
    g_cleared_revision.store(0);
    g_last_logged_revision.store(0xFFFFFFFFu, std::memory_order_relaxed);
}

void sssv_native_hd_sync_renderer(Fast::Interpreter* interpreter) {
    /* Apply queued GUI changes at the renderer frame boundary, before draw. */
    sssv_native_hd_process_pending();
    if (interpreter == nullptr) return;
    const uint32_t rev = sssv_hd::instance().revision();
    uint32_t cleared = g_cleared_revision.load();
    if (cleared == rev) return;
    interpreter->TextureCacheClear();
    g_cleared_revision.store(rev);
}
