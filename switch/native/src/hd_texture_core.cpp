#include "hd_texture_core.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace sssv_hd {
namespace {

constexpr const char* kManifestName = "manifest.json";
constexpr const char* kManifestAbsentReason = "manifest-absent";
constexpr const char* kFormatName = "sssvnx-hd-textures";
constexpr uint32_t kCategoryOrder[5] = {kWorld, kHud, kMenu, kTitle, kFont};

int category_slot(uint32_t category) {
    for (int i = 0; i < 5; ++i) {
        if (kCategoryOrder[i] == category) return i;
    }
    return -1;
}

void clear_category_statuses(CategoryStatus statuses[5]) {
    for (int i = 0; i < 5; ++i) {
        statuses[i] = CategoryStatus{};
        statuses[i].category = kCategoryOrder[i];
    }
}

void set_reason(char* out, size_t cap, const char* text) {
    if (out == nullptr || cap == 0) return;
    size_t n = 0;
    if (text != nullptr) {
        while (text[n] != '\0' && n + 1 < cap) {
            out[n] = text[n];
            ++n;
        }
    }
    out[n] = '\0';
}

void set_reasonf(char* out, size_t cap, const char* fmt, ...) {
    if (out == nullptr || cap == 0) return;
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(out, cap, fmt, args);
    va_end(args);
}

bool valid_asset_name(const std::string& name) {
    if (name.empty() || name.size() > 96) return false;
    if (!((name[0] >= 'A' && name[0] <= 'Z') ||
          (name[0] >= 'a' && name[0] <= 'z') || name[0] == '_')) {
        return false;
    }
    for (char c : name) {
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '_')) {
            return false;
        }
    }
    return true;
}

bool valid_relative_path(const std::string& file) {
    if (file.empty() || file.size() > 200) return false;
    if (file.front() == '/' || file.find('\\') != std::string::npos ||
        file.find(':') != std::string::npos || file.find('\0') != std::string::npos) {
        return false;
    }
    size_t start = 0;
    int depth = 0;
    while (start <= file.size()) {
        size_t slash = file.find('/', start);
        const std::string part = file.substr(
            start, slash == std::string::npos ? std::string::npos : slash - start);
        if (part.empty() || part == "." || part == "..") return false;
        for (char c : part) {
            const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                            (c >= '0' && c <= '9') || c == '_' || c == '-' ||
                            c == '.';
            if (!ok) return false;
        }
        if (part == ".") return false;
        ++depth;
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    if (depth < 2) return false; /* require <category>/<file>.png */
    if (file.size() < 4 || file.substr(file.size() - 4) != ".png") return false;
    return true;
}

bool read_file_bounded(const std::string& path, uint32_t max_bytes,
                       std::vector<uint8_t>* out, char* reason, size_t reason_cap,
                       const char* missing_reason = nullptr) {
    errno = 0;
    FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) {
        const int open_errno = errno;
        set_reason(reason, reason_cap,
                   open_errno == ENOENT && missing_reason != nullptr
                       ? missing_reason
                       : "open-failed");
        return false;
    }
    if (std::fseek(f, 0, SEEK_END) != 0) {
        std::fclose(f);
        set_reason(reason, reason_cap, "seek-failed");
        return false;
    }
    long size = std::ftell(f);
    if (size < 0 || static_cast<uint64_t>(size) > max_bytes) {
        std::fclose(f);
        set_reason(reason, reason_cap, size < 0 ? "size-failed" : "too-large");
        return false;
    }
    if (std::fseek(f, 0, SEEK_SET) != 0) {
        std::fclose(f);
        set_reason(reason, reason_cap, "rewind-failed");
        return false;
    }
    out->resize(static_cast<size_t>(size));
    if (size > 0 && std::fread(out->data(), 1, static_cast<size_t>(size), f) !=
                        static_cast<size_t>(size)) {
        std::fclose(f);
        set_reason(reason, reason_cap, "read-failed");
        return false;
    }
    std::fclose(f);
    return true;
}

/* Compact one-shot SHA-256 (public specification, no external dependency). */
uint32_t rotr32(uint32_t v, uint32_t n) { return (v >> n) | (v << (32u - n)); }

std::string sha256_hex_impl(const uint8_t* data, size_t len) {
    static const uint32_t k[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu,
        0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u,
        0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u,
        0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
        0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u,
        0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
        0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
        0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u,
        0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u, 0x1e376c08u,
        0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu,
        0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
        0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
    };
    uint32_t h[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                     0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
    std::vector<uint8_t> msg(data, data + len);
    msg.push_back(0x80u);
    while ((msg.size() % 64u) != 56u) msg.push_back(0u);
    const uint64_t bit_len = static_cast<uint64_t>(len) * 8ull;
    for (int i = 7; i >= 0; --i) {
        msg.push_back(static_cast<uint8_t>((bit_len >> (i * 8)) & 0xFFu));
    }
    for (size_t chunk = 0; chunk < msg.size(); chunk += 64u) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            const uint8_t* p = &msg[chunk + static_cast<size_t>(i) * 4u];
            w[i] = (static_cast<uint32_t>(p[0]) << 24) |
                   (static_cast<uint32_t>(p[1]) << 16) |
                   (static_cast<uint32_t>(p[2]) << 8) |
                   static_cast<uint32_t>(p[3]);
        }
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^
                                (w[i - 15] >> 3);
            const uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^
                                (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
        uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
            const uint32_t ch = (e & f) ^ (~e & g);
            const uint32_t t1 = hh + S1 + ch + k[i] + w[i];
            const uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    static const char* hex = "0123456789abcdef";
    std::string out;
    out.reserve(64);
    for (int i = 0; i < 8; ++i) {
        for (int shift = 28; shift >= 0; shift -= 4) {
            out.push_back(hex[(h[i] >> shift) & 0xFu]);
        }
    }
    return out;
}

struct SourceFormat {
    const char* name;
    uint32_t bits;
    uint32_t gbi_fmt;
};

constexpr SourceFormat kFormats[] = {
    {"rgba16", 16, 0}, {"rgba32", 32, 0}, {"i4", 4, 4},   {"i8", 8, 4},
    {"ia4", 4, 3},     {"ia8", 8, 3},     {"ia16", 16, 3}, {"ci4", 4, 2},
    {"ci8", 8, 2},
};

const SourceFormat* find_format(const std::string& name) {
    for (const SourceFormat& f : kFormats) {
        if (name == f.name) return &f;
    }
    return nullptr;
}

bool parse_u32(const nlohmann::json& obj, const char* key, uint32_t* out) {
    auto it = obj.find(key);
    if (it == obj.end() || !it->is_number_integer()) return false;
    const long long v = it->get<long long>();
    if (v < 0 || v > 0xFFFFFFFFLL) return false;
    *out = static_cast<uint32_t>(v);
    return true;
}

struct ManifestEntry {
    uint32_t category_bit = 0;
    std::string category_name;
    std::string asset;
    uint32_t offset = 0;
    std::string format_name;
    uint32_t source_width = 0;
    uint32_t source_height = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    std::string file;
    std::string sha256;
    std::array<uint8_t, 32> source_probe{};
    uint8_t source_probe_len = 0;
};

int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool validate_manifest_entry(const nlohmann::json& j, ManifestEntry* out,
                             char* reason, size_t reason_cap) {
    if (!j.is_object()) {
        set_reason(reason, reason_cap, "entry-not-object");
        return false;
    }
    auto get_string = [&](const char* key, std::string* value) -> bool {
        auto it = j.find(key);
        if (it == j.end() || !it->is_string()) return false;
        *value = it->get<std::string>();
        return true;
    };
    if (!get_string("category", &out->category_name) ||
        !get_string("asset", &out->asset) || !get_string("format", &out->format_name) ||
        !get_string("file", &out->file) || !get_string("sha256", &out->sha256)) {
        set_reason(reason, reason_cap, "entry-missing-field");
        return false;
    }
    out->category_bit = category_from_string(out->category_name);
    if (out->category_bit == 0) {
        set_reason(reason, reason_cap, "entry-category");
        return false;
    }
    if (!valid_asset_name(out->asset)) {
        set_reason(reason, reason_cap, "entry-asset-name");
        return false;
    }
    if (!valid_relative_path(out->file)) {
        set_reason(reason, reason_cap, "entry-file-path");
        return false;
    }
    const std::string prefix = out->category_name + "/";
    if (out->file.rfind(prefix, 0) != 0) {
        set_reason(reason, reason_cap, "entry-file-category-mismatch");
        return false;
    }
    if (!parse_u32(j, "offset", &out->offset) ||
        !parse_u32(j, "source_width", &out->source_width) ||
        !parse_u32(j, "source_height", &out->source_height) ||
        !parse_u32(j, "width", &out->width) || !parse_u32(j, "height", &out->height)) {
        set_reason(reason, reason_cap, "entry-numeric-field");
        return false;
    }
    if (find_format(out->format_name) == nullptr) {
        set_reason(reason, reason_cap, "entry-format");
        return false;
    }
    if (out->source_width == 0 || out->source_height == 0 ||
        out->source_width > kMaxDimension || out->source_height > kMaxDimension ||
        out->width == 0 || out->height == 0 || out->width > kMaxDimension ||
        out->height > kMaxDimension) {
        set_reason(reason, reason_cap, "entry-dimensions");
        return false;
    }
    if (out->width % out->source_width != 0 || out->height % out->source_height != 0) {
        set_reason(reason, reason_cap, "entry-non-integer-scale");
        return false;
    }
    const uint32_t sx = out->width / out->source_width;
    const uint32_t sy = out->height / out->source_height;
    if (sx < 1 || sy < 1 || sx > kMaxScale || sy > kMaxScale) {
        set_reason(reason, reason_cap, "entry-scale-bounds");
        return false;
    }
    if (out->sha256.size() != 64) {
        set_reason(reason, reason_cap, "entry-sha256-length");
        return false;
    }
    for (char c : out->sha256) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
              (c >= 'A' && c <= 'F'))) {
            set_reason(reason, reason_cap, "entry-sha256-hex");
            return false;
        }
    }
    for (char& c : out->sha256) {
        if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
    }
    auto probe_it = j.find("source_probe");
    if (probe_it != j.end()) {
        if (!probe_it->is_string()) {
            set_reason(reason, reason_cap, "entry-probe");
            return false;
        }
        const std::string probe_hex = probe_it->get<std::string>();
        if (probe_hex.size() < 32 || probe_hex.size() > 64 ||
            (probe_hex.size() % 2) != 0) {
            set_reason(reason, reason_cap, "entry-probe");
            return false;
        }
        const size_t bytes = probe_hex.size() / 2;
        for (size_t i = 0; i < bytes; ++i) {
            const int hi = hex_nibble(probe_hex[i * 2]);
            const int lo = hex_nibble(probe_hex[i * 2 + 1]);
            if (hi < 0 || lo < 0) {
                set_reason(reason, reason_cap, "entry-probe");
                return false;
            }
            out->source_probe[i] = static_cast<uint8_t>((hi << 4) | lo);
        }
        out->source_probe_len = static_cast<uint8_t>(bytes);
    }
    if ((out->asset == "D_80302E88" || out->asset == "gfxspecific") &&
        out->source_probe_len == 0) {
        set_reason(reason, reason_cap, "entry-probe-required");
        return false;
    }
    return true;
}

}  // namespace

std::string sha256_hex(const uint8_t* data, size_t len) {
    return sha256_hex_impl(data, len);
}

const char* category_directory(uint32_t category) {
    switch (category) {
        case kWorld: return "hd-world";
        case kHud: return "hd-hud";
        case kMenu: return "hd-menu";
        case kTitle: return "hd-title";
        case kFont: return "hd-font";
        default: return nullptr;
    }
}

uint32_t category_from_string(const std::string& text) {
    if (text == "hd-world") return kWorld;
    if (text == "hd-hud") return kHud;
    if (text == "hd-menu") return kMenu;
    if (text == "hd-title") return kTitle;
    if (text == "hd-font") return kFont;
    return 0;
}

uint32_t category_mask_from_directories(uint32_t categories) {
    return categories;
}

Manager& instance() {
    static Manager manager;
    return manager;
}

uint32_t Manager::revision() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return revision_;
}

uint32_t Manager::active_categories() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return active_categories_;
}

size_t Manager::loaded_entry_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_.size();
}

StatusSnapshot Manager::status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    StatusSnapshot snapshot;
    snapshot.requested_categories = requested_categories_;
    snapshot.active_categories = active_categories_;
    snapshot.revision = revision_;
    snapshot.loaded_entries = static_cast<uint32_t>(entries_.size());
    snapshot.failed_categories = failed_categories_;
    snapshot.ok = last_ok_;
    set_reason(snapshot.reason, sizeof(snapshot.reason), last_reason_);
    for (int i = 0; i < 5; ++i) {
        snapshot.categories[i] = category_status_[i];
        snapshot.categories[i].hits = category_hits_[i];
    }
    return snapshot;
}

const char* Manager::resolve(const void* addr, uint32_t w0) const {
    if (addr == nullptr) return nullptr;
    const uint32_t gbi_fmt = (w0 >> 21) & 7u;
    std::lock_guard<std::mutex> lock(mutex_);
    /* entries_ is ordered by source address (std::map key insertion). */
    const uintptr_t target = reinterpret_cast<uintptr_t>(addr);
    auto it = std::lower_bound(
        entries_.begin(), entries_.end(), target,
        [](const Entry& e, uintptr_t value) {
            return reinterpret_cast<uintptr_t>(e.source_address) < value;
        });
    if (it == entries_.end() || it->source_address != addr) return nullptr;
    if (it->gbi_fmt != gbi_fmt) return nullptr;
    if (it->source_probe_len != 0 &&
        std::memcmp(addr, it->source_probe.data(), it->source_probe_len) != 0) {
        return nullptr;
    }
    const int slot = category_slot(it->category_bit);
    if (slot >= 0) ++category_hits_[slot];
    return it->emit_path;
}

void Manager::shutdown() {
    std::lock_guard<std::mutex> lock(mutex_);
    entries_.clear();
    registered_paths_.clear();
    active_categories_ = 0;
    requested_categories_ = 0;
    requested_root_.clear();
    configured_ = false;
    path_pool_.clear();
    previous_path_pool_.clear();
    last_result_ = ConfigResult{};
    clear_category_statuses(category_status_);
    for (uint64_t& hits : category_hits_) hits = 0;
    failed_categories_ = 0;
    last_ok_ = false;
    last_reason_[0] = '\0';
}

ConfigResult Manager::configure(uint32_t categories, const std::string& root,
                                const Callbacks& callbacks) {
    std::lock_guard<std::mutex> lock(mutex_);
    ConfigResult result;
    result.revision = revision_;

    auto retire_path_pool = [&]() {
        previous_path_pool_ = std::move(path_pool_);
        path_pool_.clear();
    };
    auto reset_hits = [&]() {
        for (uint64_t& hits : category_hits_) hits = 0;
    };
    auto fail_all = [&](const char* text, uint32_t failed_categories) -> ConfigResult {
        if (!registered_paths_.empty() && callbacks.unregister_texture != nullptr) {
            for (const std::string& old : registered_paths_) {
                callbacks.unregister_texture(callbacks.user, old.c_str());
            }
        }
        registered_paths_.clear();
        entries_.clear();
        reset_hits();
        active_categories_ = 0u;
        requested_categories_ = categories;
        requested_root_ = root;
        configured_ = true;
        ++revision_;
        result.ok = false;
        result.revision = revision_;
        result.active_categories = 0u;
        result.loaded_entries = 0u;
        result.failed_categories = failed_categories;
        set_reason(result.reason, sizeof(result.reason), text);
        clear_category_statuses(category_status_);
        for (int i = 0; i < 5; ++i) {
            const bool requested = (categories & kCategoryOrder[i]) != 0u;
            category_status_[i].requested = requested;
            if (requested) set_reason(category_status_[i].reason,
                                      sizeof(category_status_[i].reason), text);
            result.categories[i] = category_status_[i];
        }
        failed_categories_ = failed_categories;
        last_ok_ = false;
        set_reason(last_reason_, sizeof(last_reason_), text);
        last_result_ = result;
        return result;
    };
    if (categories == 0u) {
        if (configured_ && requested_categories_ == 0u && requested_root_ == root &&
            last_result_.ok) {
            result = last_result_;
            return result;
        }
        if (!registered_paths_.empty() && callbacks.unregister_texture != nullptr) {
            for (const std::string& path : registered_paths_) {
                callbacks.unregister_texture(callbacks.user, path.c_str());
            }
        }
        entries_.clear();
        registered_paths_.clear();
        retire_path_pool();
        reset_hits();
        active_categories_ = 0u;
        requested_categories_ = 0u;
        requested_root_ = root;
        configured_ = true;
        ++revision_;
        result.ok = true;
        result.revision = revision_;
        result.active_categories = 0u;
        result.loaded_entries = 0u;
        clear_category_statuses(category_status_);
        for (int i = 0; i < 5; ++i) result.categories[i] = category_status_[i];
        failed_categories_ = 0;
        last_ok_ = true;
        last_reason_[0] = '\0';
        last_result_ = result;
        return result;
    }
    if (configured_ && requested_categories_ == categories &&
        requested_root_ == root &&
        (last_result_.ok ||
         std::strcmp(last_reason_, kManifestAbsentReason) == 0)) {
        /* Successful configurations and an absent pack are cached for the
           same mask/root. An explicit Off transition or a different mask
           clears/bypasses this so installing a pack while running can be
           picked up without polling the SD card every frame. */
        result = last_result_;
        return result;
    }

    /* Superseded path strings stay alive for one generation so translated
       jobs still referencing them remain valid; the next transition frees
       the older generation. */
    retire_path_pool();

    const uint32_t kAllCategories = kWorld | kHud | kMenu | kTitle | kFont;
    if ((categories & ~kAllCategories) != 0u) {
        return fail_all("invalid-category-mask", 1u);
    }
    if (callbacks.resolve_asset == nullptr || callbacks.decode_png == nullptr ||
        callbacks.register_texture == nullptr) {
        return fail_all("missing-callback", 1u);
    }

    const std::string manifest_path =
        (root.empty() ? std::string(".") : root) + "/" + kManifestName;
    std::vector<uint8_t> manifest_bytes;
    char reason[160] = "";
    if (!read_file_bounded(manifest_path, kMaxManifestBytes, &manifest_bytes,
                           reason, sizeof(reason), kManifestAbsentReason)) {
        return fail_all(reason, 1u);
    }

    nlohmann::json doc;
    try {
        doc = nlohmann::json::parse(manifest_bytes.begin(), manifest_bytes.end());
    } catch (const std::exception&) {
        return fail_all("manifest-json", 1u);
    }
    try {
        bool version_ok = false;
        if (doc.is_object() && doc.contains("format") && doc["format"].is_string() &&
            doc["format"].get<std::string>() == kFormatName &&
            doc.contains("version") && doc["version"].is_number_integer()) {
            if (doc["version"].is_number_unsigned()) {
                version_ok = doc["version"].get<uint64_t>() == 1ull;
            } else {
                version_ok = doc["version"].get<int64_t>() == 1ll;
            }
        }
        if (!doc.is_object() || !version_ok || !doc.contains("entries") ||
            !doc["entries"].is_array() ||
            doc["entries"].size() > kMaxEntries) {
            return fail_all("manifest-header", 1u);
        }
    } catch (const std::exception&) {
        return fail_all("manifest-invalid", 1u);
    }

    std::vector<ManifestEntry> manifest;
    manifest.reserve(doc["entries"].size());
    std::set<std::tuple<std::string, uint32_t>> source_keys;
    std::set<std::string> files;
    std::set<std::string> resource_keys;
    try {
        for (const auto& item : doc["entries"]) {
            ManifestEntry entry;
            if (!validate_manifest_entry(item, &entry, reason, sizeof(reason))) {
                return fail_all(reason, 1u);
            }
            if (!source_keys.emplace(entry.asset, entry.offset).second) {
                return fail_all("manifest-duplicate-source", 1u);
            }
            if (!files.insert(entry.file).second) {
                return fail_all("manifest-duplicate-file", 1u);
            }
            const std::string resource_key =
                entry.sha256 + "_" + std::to_string(entry.width) + "x" +
                std::to_string(entry.height);
            if (!resource_keys.insert(resource_key).second) {
                return fail_all("manifest-duplicate-resource", 1u);
            }
            manifest.push_back(std::move(entry));
        }
    } catch (const std::exception&) {
        return fail_all("manifest-invalid", 1u);
    }

    CategoryStatus statuses[5];
    clear_category_statuses(statuses);
    for (const ManifestEntry& entry : manifest) {
        const int slot = category_slot(entry.category_bit);
        if (slot >= 0) ++statuses[slot].manifest_entries;
    }
    for (int i = 0; i < 5; ++i) {
        statuses[i].requested = (categories & kCategoryOrder[i]) != 0u;
    }
    reset_hits();

    /* Unregister old resources before registering the new configuration.
       Validation below is already complete for the manifest structure; pack
       data validation is per-category and fails back to stock. */
    if (!registered_paths_.empty() && callbacks.unregister_texture != nullptr) {
        for (const std::string& old : registered_paths_) {
            callbacks.unregister_texture(callbacks.user, old.c_str());
        }
    }
    registered_paths_.clear();
    std::vector<Entry> new_entries;
    std::vector<std::string> new_registered;
    uint32_t loaded_categories = 0u;
    uint32_t failed = 0u;
    uint64_t decoded_total = 0u;
    std::string first_error;

    const uint32_t order[] = {kWorld, kHud, kMenu, kTitle, kFont};
    for (uint32_t cat : order) {
        if ((categories & cat) == 0u) continue;
        const int cat_slot = category_slot(cat);
        const char* dir = category_directory(cat);
        const std::string manifest_dir = dir != nullptr ? dir : "?";
        std::vector<const ManifestEntry*> cat_entries;
        for (const ManifestEntry& e : manifest) {
            if (e.category_bit == cat) cat_entries.push_back(&e);
        }
        if (cat_entries.empty()) {
            if (cat_slot >= 0) {
                set_reason(statuses[cat_slot].reason,
                           sizeof(statuses[cat_slot].reason), "no-entries");
            }
            continue;
        }
        bool cat_ok = true;
        std::string cat_error;
        size_t cat_decoded_bytes = 0;
        std::vector<std::unique_ptr<std::string>> cat_paths;
        std::vector<std::unique_ptr<std::string>> cat_emit_paths;
        std::vector<Entry> cat_new_entries;
        std::vector<std::string> cat_registered;
        for (const ManifestEntry* e : cat_entries) {
            char err[160] = "";
            const SourceFormat* fmt = find_format(e->format_name);
            if (fmt == nullptr) {
                set_reason(err, sizeof(err), "format");
                cat_ok = false;
            }
            const void* base = nullptr;
            uint32_t capacity = 0, data_size = 0;
            if (!callbacks.resolve_asset(callbacks.user, e->asset.c_str(), &base,
                                         &capacity, &data_size) ||
                base == nullptr || capacity == 0 || data_size == 0) {
                set_reasonf(err, sizeof(err), "asset-missing:%s", e->asset.c_str());
                cat_ok = false;
            }
            const uint64_t row_bytes =
                (static_cast<uint64_t>(e->source_width) * (fmt != nullptr ? fmt->bits : 8u) + 7ull) / 8ull;
            const uint64_t source_bytes = row_bytes * e->source_height;
            if (cat_ok &&
                (source_bytes > 0xFFFFFFFFull ||
                 static_cast<uint64_t>(e->offset) + source_bytes > capacity ||
                 static_cast<uint64_t>(e->offset) + source_bytes > data_size)) {
                set_reasonf(err, sizeof(err), "source-bounds:%s", e->asset.c_str());
                cat_ok = false;
            }
            if (cat_ok && e->source_probe_len != 0 &&
                (static_cast<uint64_t>(e->source_probe_len) > source_bytes ||
                 static_cast<uint64_t>(e->offset) + e->source_probe_len > capacity ||
                 static_cast<uint64_t>(e->offset) + e->source_probe_len > data_size)) {
                set_reasonf(err, sizeof(err), "source-probe-bounds:%s",
                            e->asset.c_str());
                cat_ok = false;
            }
            std::vector<uint8_t> file_bytes;
            if (cat_ok) {
                const std::string full_path =
                    (root.empty() ? std::string(".") : root) + "/" + e->file;
                char file_err[160] = "";
                if (!read_file_bounded(full_path, kMaxFileBytes, &file_bytes,
                                       file_err, sizeof(file_err))) {
                    set_reasonf(err, sizeof(err), "file-%s:%s", file_err,
                                e->file.c_str());
                    cat_ok = false;
                }
            }
            if (cat_ok) {
                const std::string digest = sha256_hex_impl(file_bytes.data(), file_bytes.size());
                if (digest != e->sha256) {
                    set_reasonf(err, sizeof(err), "sha256:%s", e->file.c_str());
                    cat_ok = false;
                }
            }
            std::vector<uint8_t> rgba;
            if (cat_ok) {
                if (!callbacks.decode_png(callbacks.user, file_bytes.data(), file_bytes.size(),
                                          e->width, e->height, &rgba, err, sizeof(err))) {
                    set_reasonf(err, sizeof(err), "decode:%s", e->file.c_str());
                    cat_ok = false;
                } else if (rgba.size() != static_cast<size_t>(e->width) * e->height * 4u) {
                    set_reasonf(err, sizeof(err), "decoded-size:%s", e->file.c_str());
                    cat_ok = false;
                }
            }
            if (cat_ok) {
                const uint64_t need = static_cast<uint64_t>(e->width) * e->height * 4u;
                if (decoded_total + cat_decoded_bytes + need > kMaxDecodedBytes) {
                    set_reason(err, sizeof(err), "memory-budget");
                    cat_ok = false;
                }
            }
            if (!cat_ok) {
                if (first_error.empty()) first_error = err;
                if (cat_error.empty()) cat_error = err;
                /* Validate all entries in the category so an invalid category
                   fails closed as a whole; stop decoding after first error. */
                break;
            }
            const std::string resource_path =
                std::string("hdtex/") + e->sha256 + "_" +
                std::to_string(e->width) + "x" + std::to_string(e->height);
            auto resource_owned = std::make_unique<std::string>(resource_path);
            auto emit_owned = std::make_unique<std::string>("__OTR__" + resource_path);
            const char* resource_ptr = resource_owned->c_str();
            const char* emit_ptr = emit_owned->c_str();
            const double x_scale =
                static_cast<double>(e->width) / static_cast<double>(e->source_width);
            const double y_scale =
                static_cast<double>(e->height) / static_cast<double>(e->source_height);
            const double bpp_bytes = static_cast<double>(fmt->bits) / 8.0;
            const float h_byte_scale =
                static_cast<float>(x_scale * (4.0 / bpp_bytes));
            const float v_pixel_scale = static_cast<float>(y_scale);
            if (!std::isfinite(h_byte_scale) || !std::isfinite(v_pixel_scale) ||
                h_byte_scale <= 0.0f || v_pixel_scale <= 0.0f ||
                h_byte_scale > 512.0f || v_pixel_scale > 512.0f) {
                set_reasonf(err, sizeof(err), "scale:%s", e->asset.c_str());
                if (first_error.empty()) first_error = err;
                if (cat_error.empty()) cat_error = err;
                cat_ok = false;
                break;
            }
            Callbacks::RegisterInfo info{};
            info.resource_path = resource_ptr;
            info.emit_path = emit_ptr;
            info.asset = e->asset.c_str();
            info.offset = e->offset;
            info.source_width = e->source_width;
            info.source_height = e->source_height;
            info.source_bytes = static_cast<uint32_t>(source_bytes);
            info.hd_width = e->width;
            info.hd_height = e->height;
            info.h_byte_scale = h_byte_scale;
            info.v_pixel_scale = v_pixel_scale;
            info.rgba = rgba.data();
            info.rgba_size = rgba.size();
            char reg_err[160] = "";
            if (!callbacks.register_texture(callbacks.user, info, reg_err,
                                            sizeof(reg_err))) {
                set_reasonf(err, sizeof(err), "register:%s", reg_err[0] ? reg_err : e->asset.c_str());
                if (first_error.empty()) first_error = err;
                if (cat_error.empty()) cat_error = err;
                cat_ok = false;
                break;
            }
            cat_paths.push_back(std::move(resource_owned));
            cat_emit_paths.push_back(std::move(emit_owned));
            cat_registered.push_back(resource_path);
            Entry entry;
            entry.source_address =
                static_cast<const uint8_t*>(base) + e->offset;
            entry.gbi_fmt = fmt->gbi_fmt;
            entry.category_bit = cat;
            entry.emit_path = emit_ptr;
            entry.resource_path = resource_ptr;
            entry.source_probe = e->source_probe;
            entry.source_probe_len = e->source_probe_len;
            cat_new_entries.push_back(entry);
            cat_decoded_bytes += rgba.size();
        }
        if (!cat_ok) {
            if (callbacks.unregister_texture != nullptr) {
                for (const std::string& reg : cat_registered) {
                    callbacks.unregister_texture(callbacks.user, reg.c_str());
                }
            }
            cat_paths.clear();
            cat_emit_paths.clear();
            cat_new_entries.clear();
            first_error = first_error.empty() ? "category" : first_error;
            if (cat_slot >= 0) {
                set_reason(statuses[cat_slot].reason,
                           sizeof(statuses[cat_slot].reason),
                           cat_error.empty() ? "category" : cat_error.c_str());
            }
            ++failed;
            continue;
        }
        decoded_total += cat_decoded_bytes;
        loaded_categories |= cat;
        if (cat_slot >= 0) {
            statuses[cat_slot].active = true;
            statuses[cat_slot].loaded_entries =
                static_cast<uint32_t>(cat_new_entries.size());
        }
        for (auto& p : cat_paths) path_pool_.push_back(std::move(p));
        for (auto& p : cat_emit_paths) path_pool_.push_back(std::move(p));
        for (Entry& entry : cat_new_entries) new_entries.push_back(entry);
        for (const std::string& reg : cat_registered) {
            new_registered.push_back(reg);
        }
    }

    std::sort(new_entries.begin(), new_entries.end(),
              [](const Entry& a, const Entry& b) {
                  return reinterpret_cast<uintptr_t>(a.source_address) <
                         reinterpret_cast<uintptr_t>(b.source_address);
              });
    entries_ = std::move(new_entries);
    registered_paths_ = std::move(new_registered);
    active_categories_ = loaded_categories;
    requested_categories_ = categories;
    requested_root_ = root;
    configured_ = true;
    ++revision_;
    result.ok = failed == 0u && loaded_categories != 0u;
    result.revision = revision_;
    result.active_categories = loaded_categories;
    result.loaded_entries = static_cast<uint32_t>(entries_.size());
    result.failed_categories = failed;
    if (!first_error.empty()) {
        set_reason(result.reason, sizeof(result.reason), first_error.c_str());
    } else if (loaded_categories == 0u) {
        set_reason(result.reason, sizeof(result.reason), "no-entries");
    }
    for (int i = 0; i < 5; ++i) {
        category_status_[i] = statuses[i];
        result.categories[i] = statuses[i];
    }
    failed_categories_ = failed;
    last_ok_ = result.ok;
    set_reason(last_reason_, sizeof(last_reason_), result.reason);
    last_result_ = result;
    return result;
}

}  // namespace sssv_hd
