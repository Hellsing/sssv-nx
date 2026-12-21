/*
 * Portable optional HD texture pack core.
 *
 * This module owns manifest validation, source-address identity, bounded
 * decoding/budget checks and stable resource-path identities.  It performs no
 * GPU or SDK work itself: production passes callbacks that decode PNG through
 * the pinned SDK stb_image and register Fast::Texture resources in the SDK
 * ResourceManager.  The same core is exercised by the host regression with
 * synthetic files, a fake decoder and a fake texture registry.
 *
 * Draw-time lookup (`resolve`) is in-memory only and never touches the SD
 * card.  Files are read only when a category toggle changes configuration.
 */
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace sssv_hd {

enum Category : uint32_t {
    kWorld = 1u << 0,
    kHud = 1u << 1,
    kMenu = 1u << 2,
    kTitle = 1u << 3,
    kFont = 1u << 4,
};

constexpr uint32_t kMaxManifestBytes = 1u * 1024u * 1024u;
constexpr uint32_t kMaxFileBytes = 8u * 1024u * 1024u;
constexpr uint32_t kMaxEntries = 256u;
constexpr uint32_t kMaxDimension = 2048u;
constexpr uint32_t kMaxScale = 64u;
constexpr uint64_t kMaxDecodedBytes = 64ull * 1024ull * 1024ull;

struct Callbacks {
    void* user = nullptr;
    /* Resolve a source asset symbol to its host storage.  capacity is the
       writable BSS slot size, data_size is the canonical extracted payload
       size.  Returns false when unknown. */
    bool (*resolve_asset)(void* user, const char* name, const void** base,
                          uint32_t* capacity, uint32_t* data_size) = nullptr;
    /* Decode a PNG payload to RGBA8.  expected_width/height are the manifest
       HD dimensions; output must be exactly expected_width*height*4 bytes. */
    bool (*decode_png)(void* user, const uint8_t* bytes, size_t size,
                       uint32_t expected_width, uint32_t expected_height,
                       std::vector<uint8_t>* rgba, char* reason,
                       size_t reason_cap) = nullptr;
    struct RegisterInfo {
        const char* resource_path; /* stripped path for ResourceManager cache */
        const char* emit_path;     /* "__OTR__<resource_path>" display list string */
        const char* asset;
        uint32_t offset;
        uint32_t source_width;
        uint32_t source_height;
        uint32_t source_bytes;
        uint32_t hd_width;
        uint32_t hd_height;
        float h_byte_scale;
        float v_pixel_scale;
        const uint8_t* rgba;
        size_t rgba_size;
    };
    bool (*register_texture)(void* user, const RegisterInfo& info, char* reason,
                             size_t reason_cap) = nullptr;
    void (*unregister_texture)(void* user, const char* resource_path) = nullptr;
};

struct CategoryStatus {
    uint32_t category = 0;
    bool requested = false;
    bool active = false;
    uint32_t manifest_entries = 0;
    uint32_t loaded_entries = 0;
    uint64_t hits = 0;
    char reason[160] = "";
};

struct ConfigResult {
    bool ok = false;
    uint32_t revision = 0;
    uint32_t active_categories = 0;
    uint32_t loaded_entries = 0;
    uint32_t failed_categories = 0;
    char reason[192] = "";
    CategoryStatus categories[5];
};

struct StatusSnapshot {
    uint32_t requested_categories = 0;
    uint32_t active_categories = 0;
    uint32_t revision = 0;
    uint32_t loaded_entries = 0;
    uint32_t failed_categories = 0;
    bool ok = false;
    char reason[192] = "";
    CategoryStatus categories[5];
};

class Manager {
  public:
    ConfigResult configure(uint32_t categories, const std::string& root,
                           const Callbacks& callbacks);
    /* Returns the persistent "__OTR__hdtex/..." string for a source pointer and
       G_SETIMG w0, or nullptr for fallback to stock rendering. */
    const char* resolve(const void* addr, uint32_t w0) const;
    uint32_t revision() const;
    uint32_t active_categories() const;
    size_t loaded_entry_count() const;
    /* In-memory status only: per-category requested/active/loaded/reason and
       draw-time resolution hit counts since the last configuration change. */
    StatusSnapshot status() const;
    void shutdown();

  private:
    struct AssetSource {
        const void* base = nullptr;
        uint32_t capacity = 0;
        uint32_t data_size = 0;
    };
    struct Entry {
        const void* source_address = nullptr;
        uint32_t gbi_fmt = 0;
        uint32_t category_bit = 0;
        const char* emit_path = nullptr;
        const char* resource_path = nullptr;
        /* Optional source-content probe for shared scratch buffers. */
        std::array<uint8_t, 32> source_probe{};
        uint8_t source_probe_len = 0;
    };
    mutable std::mutex mutex_;
    uint32_t revision_ = 0;
    uint32_t requested_categories_ = 0;
    uint32_t active_categories_ = 0;
    std::string requested_root_;
    bool configured_ = false;
    ConfigResult last_result_;
    CategoryStatus category_status_[5];
    mutable uint64_t category_hits_[5] = {0, 0, 0, 0, 0};
    uint32_t failed_categories_ = 0;
    bool last_ok_ = false;
    char last_reason_[192] = "";
    std::vector<Entry> entries_;
    std::vector<std::string> registered_paths_;
    /* Current and previous generations of stable path strings. Two
       generations keep in-flight translated G_SETIMG pointers valid while
       bounding repeated toggle reloads. */
    std::vector<std::unique_ptr<std::string>> path_pool_;
    std::vector<std::unique_ptr<std::string>> previous_path_pool_;
};

Manager& instance();

std::string sha256_hex(const uint8_t* data, size_t len);
const char* category_directory(uint32_t category);
uint32_t category_from_string(const std::string& text);
uint32_t category_mask_from_directories(uint32_t categories);

}  // namespace sssv_hd
