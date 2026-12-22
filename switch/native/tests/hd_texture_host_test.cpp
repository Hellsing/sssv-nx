/* Host regression for the optional HD texture pack core.
 *
 * Uses synthetic fake PNG payloads, a fake asset table and a fake texture
 * registry. Exercises manifest validation, category isolation/fallback,
 * pointer+format identity, integer-scaled UV metadata, memory bounds, off/on/off
 * cache restoration and stable resource paths. No game ROM, pack artwork or
 * console is used.
 */
#include "hd_texture_core.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

using namespace sssv_hd;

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

struct FakeAsset {
    std::vector<uint8_t> storage;
    uint32_t data_size = 0;
};

struct Registered {
    uint32_t width = 0;
    uint32_t height = 0;
    float hbs = 0.0f;
    float vps = 0.0f;
    std::string asset;
    uint32_t offset = 0;
    uint32_t source_bytes = 0;
    std::string resource_path;
    std::string emit_path;
    std::vector<uint8_t> rgba;
};

struct Context {
    std::map<std::string, FakeAsset> assets;
    std::map<std::string, Registered> registered;
    int register_calls = 0;
    int unregister_calls = 0;
    int decode_calls = 0;
    int resolve_calls = 0;
    std::string fail_register_asset;
    bool fail_register_once = false;

    static bool ResolveAsset(void* user, const char* name, const void** base,
                             uint32_t* capacity, uint32_t* data_size) {
        auto* self = static_cast<Context*>(user);
        ++self->resolve_calls;
        auto it = self->assets.find(name);
        if (it == self->assets.end()) return false;
        *base = it->second.storage.data();
        *capacity = static_cast<uint32_t>(it->second.storage.size());
        *data_size = it->second.data_size ? it->second.data_size : *capacity;
        return true;
    }

    static bool DecodePng(void* user, const uint8_t* bytes, size_t size,
                          uint32_t expected_width, uint32_t expected_height,
                          std::vector<uint8_t>* rgba, char* reason,
                          size_t reason_cap) {
        auto* self = static_cast<Context*>(user);
        ++self->decode_calls;
        if (size < 24 || std::memcmp(bytes, "PNGFAKE!", 8) != 0) {
            std::snprintf(reason, reason_cap, "bad-magic");
            return false;
        }
        uint32_t w = 0, h = 0;
        std::memcpy(&w, bytes + 8, 4);
        std::memcpy(&h, bytes + 12, 4);
        if (w != expected_width || h != expected_height) {
            std::snprintf(reason, reason_cap, "bad-dims");
            return false;
        }
        const uint8_t seed = bytes[16];
        if (expected_width > kMaxDimension || expected_height > kMaxDimension) {
            std::snprintf(reason, reason_cap, "too-large");
            return false;
        }
        rgba->resize(static_cast<size_t>(w) * h * 4);
        for (uint32_t y = 0; y < h; ++y) {
            for (uint32_t x = 0; x < w; ++x) {
                const size_t p = (static_cast<size_t>(y) * w + x) * 4;
                (*rgba)[p + 0] = static_cast<uint8_t>(seed + x);
                (*rgba)[p + 1] = static_cast<uint8_t>(seed + y);
                (*rgba)[p + 2] = static_cast<uint8_t>(seed ^ 0x5Au);
                (*rgba)[p + 3] = 0xFFu;
            }
        }
        return true;
    }

    static bool RegisterTexture(void* user, const Callbacks::RegisterInfo& info,
                                char* reason, size_t reason_cap) {
        auto* self = static_cast<Context*>(user);
        ++self->register_calls;
        if ((self->fail_register_once && !self->fail_register_asset.empty() &&
             info.asset == self->fail_register_asset) ||
            self->fail_register_asset == info.asset) {
            self->fail_register_once = false;
            std::snprintf(reason, reason_cap, "injected");
            return false;
        }
        Registered r;
        r.width = info.hd_width;
        r.height = info.hd_height;
        r.hbs = info.h_byte_scale;
        r.vps = info.v_pixel_scale;
        r.asset = info.asset;
        r.offset = info.offset;
        r.source_bytes = info.source_bytes;
        r.resource_path = info.resource_path;
        r.emit_path = info.emit_path;
        r.rgba.assign(info.rgba, info.rgba + info.rgba_size);
        self->registered[info.resource_path] = std::move(r);
        return true;
    }

    static void UnregisterTexture(void* user, const char* resource_path) {
        auto* self = static_cast<Context*>(user);
        ++self->unregister_calls;
        self->registered.erase(resource_path);
    }

    Callbacks CallbacksFor() {
        Callbacks cb{};
        cb.user = this;
        cb.resolve_asset = &Context::ResolveAsset;
        cb.decode_png = &Context::DecodePng;
        cb.register_texture = &Context::RegisterTexture;
        cb.unregister_texture = &Context::UnregisterTexture;
        return cb;
    }
};

std::filesystem::path MakeRoot(const char* name) {
    auto root = std::filesystem::temp_directory_path() /
                ("sssv_hd_test_" + std::string(name));
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root);
    return root;
}

void WriteFakePng(const std::filesystem::path& path, uint32_t width,
                  uint32_t height, uint8_t seed) {
    std::filesystem::create_directories(path.parent_path());
    std::vector<uint8_t> bytes(24, 0);
    std::memcpy(bytes.data(), "PNGFAKE!", 8);
    std::memcpy(bytes.data() + 8, &width, 4);
    std::memcpy(bytes.data() + 12, &height, 4);
    bytes[16] = seed;
    bytes[17] = 0x55;
    bytes[18] = 0xAA;
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
}

struct EntrySpec {
    std::string category;
    std::string asset;
    uint32_t offset = 0;
    std::string format = "rgba16";
    uint32_t source_width = 32;
    uint32_t source_height = 32;
    uint32_t width = 64;
    uint32_t height = 64;
    std::string file;
    uint8_t seed = 1;
    bool write_file = true;
    bool corrupt_sha = false;
    std::vector<uint8_t> file_override;
    std::string source_probe;
};

std::string ProbeHex(uint8_t seed) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    for (int i = 0; i < 32; ++i) {
        const uint8_t v = static_cast<uint8_t>(seed + i);
        out.push_back(digits[v >> 4]);
        out.push_back(digits[v & 0xF]);
    }
    return out;
}

void FillProbe(std::vector<uint8_t>& storage, size_t offset, uint8_t seed) {
    for (int i = 0; i < 32; ++i) {
        storage[offset + static_cast<size_t>(i)] =
            static_cast<uint8_t>(seed + i);
    }
}

nlohmann::json BuildManifest(const std::filesystem::path& root,
                             const std::vector<EntrySpec>& specs) {
    nlohmann::json doc;
    doc["format"] = "sssvnx-hd-textures";
    doc["version"] = 1;
    doc["entries"] = nlohmann::json::array();
    int index = 0;
    for (const EntrySpec& s : specs) {
        ++index;
        std::string rel = s.file.empty()
                              ? (s.category + "/" + std::to_string(index) + ".png")
                              : s.file;
        std::vector<uint8_t> bytes;
        if (!s.file_override.empty()) {
            bytes = s.file_override;
        } else {
            WriteFakePng(root / rel, s.width, s.height, s.seed);
            std::ifstream in(root / rel, std::ios::binary);
            bytes.assign(std::istreambuf_iterator<char>(in),
                         std::istreambuf_iterator<char>());
        }
        const std::string digest = sha256_hex(bytes.data(), bytes.size());
        nlohmann::json e;
        e["category"] = s.category;
        e["asset"] = s.asset;
        e["offset"] = s.offset;
        e["format"] = s.format;
        e["source_width"] = s.source_width;
        e["source_height"] = s.source_height;
        e["width"] = s.width;
        e["height"] = s.height;
        e["file"] = rel;
        e["sha256"] = s.corrupt_sha
                          ? std::string(64, '0')
                          : digest;
        if (!s.source_probe.empty()) e["source_probe"] = s.source_probe;
        doc["entries"].push_back(e);
    }
    std::ofstream out(root / "manifest.json");
    out << doc.dump(2);
    return doc;
}

Context MakeContext() {
    Context ctx;
    ctx.assets["asset_a"].storage.assign(8192, 0);
    ctx.assets["asset_hud"].storage.assign(4096, 0);
    ctx.assets["fontbuffer"].storage.assign(57008, 0);
    ctx.assets["D_80302E88"].storage.assign(0xad578, 0);
    for (int i = 0; i < 8; ++i) {
        auto& a = ctx.assets["bulk" + std::to_string(i)];
        a.storage.assign(4096, 0);
    }
    return ctx;
}

void TestOffAndValidPack() {
    auto root = MakeRoot("valid");
    Context ctx = MakeContext();
    Manager manager;
    Callbacks cb = ctx.CallbacksFor();
    ConfigResult off = manager.configure(0, root.string(), cb);
    Check(off.ok && off.loaded_entries == 0 && ctx.register_calls == 0 &&
              ctx.decode_calls == 0 && ctx.resolve_calls == 0,
          "mask 0 performs no pack I/O or callbacks");
    Check(manager.resolve(ctx.assets["asset_a"].storage.data(), 0) == nullptr,
          "off resolves no replacement");
    const uint32_t rev0 = manager.revision();

    const uint32_t font_offset = (0x110u + 65u) * 128u;
    std::vector<EntrySpec> specs = {
        {"hd-world", "asset_a", 0, "rgba16", 32, 32, 64, 64, "hd-world/a.png", 0x11},
        {"hd-world", "asset_a", 2048, "i4", 64, 64, 256, 256, "hd-world/b.png", 0x22},
        {"hd-hud", "asset_hud", 0, "rgba16", 16, 16, 32, 32, "hd-hud/h.png", 0x33},
        {"hd-font", "fontbuffer", font_offset, "i4", 16, 16, 256, 256,
         "hd-font/g.png", 0x44},
        {"hd-title", "D_80302E88", 0x50000, "rgba16", 256, 128, 1024, 512,
         "hd-title/logo.png", 0x55, true, false, {}, ProbeHex(0x80)},
    };
    BuildManifest(root, specs);
    FillProbe(ctx.assets["D_80302E88"].storage, 0x50000, 0x80);
    ConfigResult on = manager.configure(kWorld | kFont | kTitle, root.string(), cb);
    Check(on.ok && on.failed_categories == 0 && on.loaded_entries == 4 &&
              on.active_categories == (kWorld | kFont | kTitle),
          "enabled categories load atomically");
    Check(manager.revision() > rev0, "configuration transition bumps revision");
    Check(ctx.registered.size() == 4, "four HD resources registered");
    Check(ctx.resolve_calls == 4 && ctx.decode_calls == 4,
          "only enabled categories decoded");

    auto registered_for = [&](const std::string& asset, uint32_t offset) {
        for (const auto& [path, r] : ctx.registered) {
            if (r.asset == asset && r.offset == offset) return &r;
        }
        return static_cast<const Registered*>(nullptr);
    };
    const Registered* a0 = registered_for("asset_a", 0);
    const Registered* a1 = registered_for("asset_a", 2048);
    const Registered* font = registered_for("fontbuffer", font_offset);
    const Registered* logo = registered_for("D_80302E88", 0x50000);
    Check(a0 != nullptr && a0->width == 64 && a0->height == 64 &&
              a0->hbs == 4.0f && a0->vps == 2.0f && a0->source_bytes == 2048,
          "RGBA16 2x metadata aligns UV scale");
    Check(a1 != nullptr && a1->width == 256 && a1->height == 256 &&
              a1->hbs == 32.0f && a1->vps == 4.0f && a1->source_bytes == 2048,
          "I4 4x metadata includes bpp conversion");
    Check(font != nullptr && font->hbs == 128.0f && font->vps == 16.0f &&
              font->source_bytes == 128,
          "font glyph metadata uses I4 16x scale");
    Check(logo != nullptr && logo->hbs == 8.0f && logo->vps == 4.0f &&
              logo->source_bytes == 65536,
          "runtime-buffer sprite metadata scales");
    if (a0 != nullptr) {
        Check(a0->rgba.size() == 64u * 64u * 4u && a0->rgba[0] == 0x11 &&
                  a0->rgba[1] == 0x11 && a0->rgba[2] == static_cast<uint8_t>(0x11 ^ 0x5A),
              "decoded pixels delivered unchanged");
    }

    const uint32_t rgba16_w0 = (0xFDu << 24);
    const uint32_t i4_w0 = (0xFD0u << 20) | (4u << 21);
    auto* base_a = ctx.assets["asset_a"].storage.data();
    auto* base_hud = ctx.assets["asset_hud"].storage.data();
    auto* base_font = ctx.assets["fontbuffer"].storage.data();
    auto* base_logo = ctx.assets["D_80302E88"].storage.data();
    const char* p0 = manager.resolve(base_a, rgba16_w0);
    const char* p1 = manager.resolve(base_a + 2048, i4_w0);
    const char* pf = manager.resolve(base_font + font_offset, i4_w0);
    const char* pl = manager.resolve(base_logo + 0x50000, rgba16_w0);
    Check(p0 != nullptr && std::strncmp(p0, "__OTR__hdtex/", 13) == 0,
          "matching source address resolves resource string");
    Check(p1 != nullptr && pf != nullptr && pl != nullptr,
          "offset, fontbuffer and probed runtime-buffer addresses resolve");
    ctx.assets["D_80302E88"].storage[0x50000] ^= 0xFFu;
    Check(manager.resolve(base_logo + 0x50000, rgba16_w0) == nullptr,
          "runtime-buffer content mismatch falls back to stock");
    ctx.assets["D_80302E88"].storage[0x50000] ^= 0xFFu;
    Check(manager.resolve(base_a + 2048, rgba16_w0) == nullptr,
          "same address with wrong format falls back");
    Check(manager.resolve(base_a + 16, rgba16_w0) == nullptr,
          "interior non-entry address falls back");
    Check(manager.resolve(base_hud, rgba16_w0) == nullptr,
          "disabled category address falls back");

    ConfigResult off2 = manager.configure(0, root.string(), cb);
    Check(off2.ok && off2.loaded_entries == 0 && manager.resolve(base_a, rgba16_w0) == nullptr &&
              ctx.registered.empty() && ctx.unregister_calls == 4,
          "turning Off unregisters all HD resources and restores stock fallback");

    ConfigResult on2 = manager.configure(kWorld | kFont | kTitle, root.string(), cb);
    Check(on2.ok && on2.loaded_entries == 4 && ctx.registered.size() == 4 &&
              manager.resolve(base_a, rgba16_w0) != nullptr,
          "re-enabling restores the same resource paths");
    Check(ctx.register_calls == 8,
          "re-enable registers fresh entries after Off");
    ConfigResult cached = manager.configure(kWorld | kFont | kTitle, root.string(), cb);
    Check(cached.revision == on2.revision && ctx.register_calls == 8,
          "unchanged configuration does not re-read/register");
    ConfigResult off3 = manager.configure(0, root.string(), cb);
    Check(off3.ok && manager.revision() > on2.revision &&
              manager.resolve(base_a, rgba16_w0) == nullptr,
          "second Off returns to stock with a new revision");
}

void TestMalformedAndFallback() {
    {
        auto root = MakeRoot("missing");
        Context ctx = MakeContext();
        Manager m;
        ConfigResult r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && r.loaded_entries == 0 && r.failed_categories == 1 &&
                  ctx.register_calls == 0,
              "missing manifest falls back with no registrations");
    }
    {
        auto root = MakeRoot("badjson");
        { std::ofstream f(root / "manifest.json"); f << "{not json"; }
        Context ctx = MakeContext();
        Manager m;
        ConfigResult r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && r.loaded_entries == 0 && ctx.register_calls == 0,
              "malformed manifest JSON falls back");
    }
    {
        auto root = MakeRoot("traversal");
        Context ctx = MakeContext();
        BuildManifest(root, {{"hd-world", "asset_a", 0, "rgba16", 32, 32, 64, 64,
                              "../evil.png", 1}});
        Manager m;
        ConfigResult r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && r.loaded_entries == 0 && ctx.register_calls == 0,
              "path traversal manifest entry fails closed");
    }
    {
        auto root = MakeRoot("duplicate");
        Context ctx = MakeContext();
        BuildManifest(root, {
            {"hd-world", "asset_a", 0, "rgba16", 32, 32, 64, 64, "", 1},
            {"hd-world", "asset_a", 0, "rgba16", 32, 32, 64, 64, "", 2},
        });
        Manager m;
        ConfigResult r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && r.loaded_entries == 0 && ctx.register_calls == 0,
              "duplicate source identity fails closed");
    }
    {
        auto root = MakeRoot("category_mismatch");
        Context ctx = MakeContext();
        BuildManifest(root, {{"hd-world", "asset_a", 0, "rgba16", 32, 32, 64, 64,
                              "hd-hud/wrong.png", 1}});
        Manager m;
        ConfigResult r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && r.loaded_entries == 0,
              "file/category directory mismatch fails closed");
    }
    {
        auto root = MakeRoot("sha_vectors");
        const uint8_t empty[1] = {0};
        Check(sha256_hex(empty, 0) ==
                  "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
              "SHA-256 empty known vector");
        std::vector<uint8_t> a55(55, 'a'), a56(56, 'a'), a64(64, 'a');
        Check(sha256_hex(a55.data(), a55.size()) ==
                  "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318",
              "SHA-256 55-byte padding vector");
        Check(sha256_hex(a56.data(), a56.size()) ==
                  "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a",
              "SHA-256 56-byte padding vector");
        Check(sha256_hex(a64.data(), a64.size()) ==
                  "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb",
              "SHA-256 64-byte padding vector");
        Context ctx = MakeContext();
        Manager m;
        Check(m.resolve(nullptr, 0u) == nullptr, "null source address falls back");
    }
    {
        auto root = MakeRoot("badsha");
        Context ctx = MakeContext();
        EntrySpec bad{"hd-world", "asset_a", 0, "rgba16", 32, 32, 64, 64, "", 1};
        bad.corrupt_sha = true;
        BuildManifest(root, {bad});
        Manager m;
        ConfigResult r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && r.loaded_entries == 0 && r.failed_categories == 1 &&
                  ctx.registered.empty(),
              "SHA-256 mismatch rejects the category");
    }
    {
        auto root = MakeRoot("format_type");
        {
            std::ofstream f(root / "manifest.json");
            f << R"({"format":null,"version":1,"entries":[]})";
        }
        Context ctx = MakeContext();
        Manager m;
        ConfigResult r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && r.loaded_entries == 0 && ctx.register_calls == 0,
              "non-string manifest format falls back without throwing");
        {
            std::ofstream f(root / "manifest.json");
            f << R"({"format":7,"version":1,"entries":[]})";
        }
        r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && r.loaded_entries == 0,
              "numeric manifest format falls back without throwing");
        {
            std::ofstream f(root / "manifest.json");
            f << R"({"format":"sssvnx-hd-textures","version":4294967297,"entries":[]})";
        }
        r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && std::strcmp(r.reason, "manifest-header") == 0,
              "out-of-range manifest version is not narrowed to 1");
    }
    {
        auto root = MakeRoot("missing_entry_file");
        nlohmann::json doc;
        doc["format"] = "sssvnx-hd-textures";
        doc["version"] = 1;
        doc["entries"] = nlohmann::json::array();
        doc["entries"].push_back({
            {"category", "hd-world"}, {"asset", "asset_a"}, {"offset", 0},
            {"format", "rgba16"}, {"source_width", 32}, {"source_height", 32},
            {"width", 64}, {"height", 64}, {"file", "hd-world/missing.png"},
            {"sha256", std::string(64, '0')},
        });
        { std::ofstream f(root / "manifest.json"); f << doc.dump(2); }
        Context ctx = MakeContext();
        Manager m;
        ConfigResult r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && std::strncmp(r.reason, "file-open-failed:hd-world/missing.png", 37) == 0,
              "missing referenced file reports an uncorrupted reason");
        std::filesystem::create_directories(root / "hd-world");
        {
            std::ofstream f(root / "hd-world" / "missing.png", std::ios::binary);
            f.seekp(static_cast<std::streamoff>(kMaxFileBytes));
            f.put('\0');
        }
        r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && std::strncmp(r.reason, "file-too-large:hd-world/missing.png", 35) == 0,
              "oversized referenced file is rejected before reading");
    }
    {
        auto root = MakeRoot("manifest_limits");
        {
            std::ofstream f(root / "manifest.json", std::ios::binary);
            std::string big(static_cast<size_t>(kMaxManifestBytes) + 1, ' ');
            f.write(big.data(), static_cast<std::streamsize>(big.size()));
        }
        Context ctx = MakeContext();
        Manager m;
        ConfigResult r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && std::strcmp(r.reason, "too-large") == 0,
              "oversized manifest is rejected before parsing");
        nlohmann::json doc;
        doc["format"] = "sssvnx-hd-textures";
        doc["version"] = 1;
        doc["entries"] = nlohmann::json::array();
        for (uint32_t i = 0; i <= kMaxEntries; ++i) doc["entries"].push_back(nullptr);
        { std::ofstream f(root / "manifest.json"); f << doc.dump(); }
        r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && std::strcmp(r.reason, "manifest-header") == 0,
              "more than max entries is rejected");
    }
    {
        auto root = MakeRoot("empty_manifest");
        { std::ofstream f(root / "manifest.json");
          f << R"({"format":"sssvnx-hd-textures","version":1,"entries":[]})"; }
        Context ctx = MakeContext();
        Manager m;
        ConfigResult r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && r.loaded_entries == 0 && r.failed_categories == 0 &&
                  std::strcmp(r.reason, "no-entries") == 0,
              "empty manifest reports no-entries stock fallback");
    }
    {
        auto root = MakeRoot("empty_category");
        BuildManifest(root, {{"hd-hud", "asset_hud", 0, "rgba16", 16, 16, 32, 32,
                              "hd-hud/h.png", 1}});
        Context ctx = MakeContext();
        Manager m;
        ConfigResult r = m.configure(kWorld | kHud, root.string(),
                                     ctx.CallbacksFor());
        Check(r.ok && r.failed_categories == 0 &&
                  r.active_categories == kHud && r.loaded_entries == 1,
              "requested category with no entries is not counted active");
    }
    {
        auto root = MakeRoot("source_bounds");
        BuildManifest(root, {{"hd-world", "asset_a", 8000, "rgba16", 32, 32,
                              64, 64, "hd-world/a.png", 1}});
        Context ctx = MakeContext();
        Manager m;
        ConfigResult r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && r.failed_categories == 1 &&
                  std::strncmp(r.reason, "source-bounds:asset_a", 21) == 0 &&
                  ctx.register_calls == 0,
              "source offset plus source size exceeding capacity fails closed");
    }
    {
        auto root = MakeRoot("source_probe_bounds");
        BuildManifest(root, {{
            "hd-world", "asset_a", 8188, "i4", 8, 1, 64, 64,
            "hd-world/a.png", 1, true, false, {}, ProbeHex(0x10),
        }});
        Context ctx = MakeContext();
        Manager m;
        ConfigResult r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && r.failed_categories == 1 &&
                  std::strncmp(r.reason, "source-probe-bounds:asset_a", 27) == 0 &&
                  ctx.register_calls == 0,
              "source probe extending past asset capacity fails closed");
        if (r.ok) {
            (void)m.resolve(ctx.assets["asset_a"].storage.data() + 8188,
                            0xFD000000u);
        }
    }
    {
        auto root = MakeRoot("duplicate_resource");
        BuildManifest(root, {
            {"hd-world", "asset_a", 0, "rgba16", 32, 32, 64, 64, "", 1},
            {"hd-world", "asset_a", 4096, "rgba16", 32, 32, 64, 64, "", 1},
        });
        Context ctx = MakeContext();
        Manager m;
        ConfigResult r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && std::strcmp(r.reason, "manifest-duplicate-resource") == 0 &&
                  ctx.register_calls == 0,
              "duplicate content+dimension resource path is rejected");
    }
    {
        auto root = MakeRoot("probe_required");
        BuildManifest(root, {{"hd-title", "D_80302E88", 0x50000, "rgba16", 256, 128,
                              1024, 512, "hd-title/logo.png", 1}});
        Context ctx = MakeContext();
        Manager m;
        ConfigResult r = m.configure(kTitle, root.string(), ctx.CallbacksFor());
        Check(!r.ok && std::strcmp(r.reason, "entry-probe-required") == 0,
              "shared runtime buffer entry requires a source probe");
    }
    {
        auto root = MakeRoot("gfxspecific_probe_required");
        BuildManifest(root, {{"hd-world", "gfxspecific", 0x4210, "rgba16", 32, 32,
                              64, 64, "hd-world/a.png", 1}});
        Context ctx = MakeContext();
        Manager m;
        ConfigResult r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && std::strcmp(r.reason, "entry-probe-required") == 0,
              "shared segment-5 runtime buffer entry requires a source probe");
    }
    {
        auto root = MakeRoot("cleanup_retry");
        Context ctx = MakeContext();
        Manager m;
        BuildManifest(root, {{"hd-world", "asset_a", 0, "rgba16", 32, 32, 64, 64,
                              "hd-world/a.png", 1}});
        ConfigResult first = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(first.ok && ctx.registered.size() == 1 &&
                  m.resolve(ctx.assets["asset_a"].storage.data(), 0xFD000000u) != nullptr,
              "initial valid configuration resolves");
        { std::ofstream f(root / "manifest.json"); f << "{bad"; }
        ConfigResult failed = m.configure(kWorld | kHud, root.string(),
                                          ctx.CallbacksFor());
        Check(!failed.ok && ctx.registered.empty() &&
                  m.resolve(ctx.assets["asset_a"].storage.data(), 0xFD000000u) == nullptr &&
                  ctx.unregister_calls >= 1,
              "failed reconfigure unregisters old resources and restores stock");
        BuildManifest(root, {
            {"hd-world", "asset_a", 0, "rgba16", 32, 32, 64, 64,
             "hd-world/a.png", 1},
            {"hd-hud", "asset_hud", 0, "rgba16", 16, 16, 32, 32,
             "hd-hud/h.png", 2},
        });
        ConfigResult retried = m.configure(kWorld | kHud, root.string(),
                                           ctx.CallbacksFor());
        Check(retried.ok && ctx.registered.size() == 2,
              "failed configuration is not cached; same mask retries after repair");
        const int decodes = ctx.decode_calls;
        ConfigResult cached_ok = m.configure(kWorld | kHud, root.string(),
                                             ctx.CallbacksFor());
        Check(cached_ok.ok && cached_ok.revision == retried.revision &&
                  ctx.decode_calls == decodes,
              "successful unchanged configuration is cached");
        ConfigResult invalid = m.configure(kWorld | kHud | 0x80000000u, root.string(),
                                           ctx.CallbacksFor());
        Check(!invalid.ok && std::strcmp(invalid.reason, "invalid-category-mask") == 0 &&
                  ctx.registered.empty() &&
                  m.resolve(ctx.assets["asset_a"].storage.data(), 0xFD000000u) == nullptr,
              "invalid mask releases existing resources and falls back");
        auto root2 = MakeRoot("cleanup_retry_other_root");
        BuildManifest(root2, {{"hd-world", "asset_a", 0, "rgba16", 32, 32, 64, 64,
                               "hd-world/a2.png", 7}});
        ConfigResult switched = m.configure(kWorld, root2.string(),
                                            ctx.CallbacksFor());
        Check(switched.ok && switched.revision > invalid.revision &&
                  ctx.registered.size() == 1,
              "same mask with a different root reloads the pack");
    }
    {
        auto root = MakeRoot("budget");
        Context ctx = MakeContext();
        std::vector<EntrySpec> specs;
        for (int i = 0; i < 5; ++i) {
            EntrySpec s{"hd-world", "bulk" + std::to_string(i), 0, "rgba16",
                        32, 32, 2048, 2048, "", static_cast<uint8_t>(i)};
            specs.push_back(s);
        }
        BuildManifest(root, specs);
        Manager m;
        ConfigResult r = m.configure(kWorld, root.string(), ctx.CallbacksFor());
        Check(!r.ok && r.loaded_entries == 0 && r.failed_categories == 1 &&
                  ctx.registered.empty() && ctx.unregister_calls >= 4,
              "decoded-memory budget rejects category atomically");
    }
    {
        auto root = MakeRoot("partial");
        Context ctx = MakeContext();
        EntrySpec bad{"hd-world", "asset_a", 0, "rgba16", 32, 32, 64, 64,
                      "hd-world/a.png", 1};
        bad.file_override = std::vector<uint8_t>{'N', 'O', 'T', 'P', 'N', 'G'};
        // Build manifest manually so the override file is hashed and written.
        std::filesystem::create_directories(root / "hd-world");
        {
            std::ofstream f(root / "hd-world" / "a.png", std::ios::binary);
            f.write(reinterpret_cast<const char*>(bad.file_override.data()),
                    static_cast<std::streamsize>(bad.file_override.size()));
        }
        // Overwrite with an entity that references the malformed file and a
        // valid HUD entry.
        nlohmann::json doc;
        doc["format"] = "sssvnx-hd-textures";
        doc["version"] = 1;
        doc["entries"] = nlohmann::json::array();
        const std::string bad_sha = sha256_hex(bad.file_override.data(),
                                               bad.file_override.size());
        doc["entries"].push_back({
            {"category", "hd-world"}, {"asset", "asset_a"}, {"offset", 0},
            {"format", "rgba16"}, {"source_width", 32}, {"source_height", 32},
            {"width", 64}, {"height", 64}, {"file", "hd-world/a.png"},
            {"sha256", bad_sha},
        });
        WriteFakePng(root / "hd-hud" / "h.png", 32, 32, 2);
        std::ifstream in(root / "hd-hud" / "h.png", std::ios::binary);
        std::vector<uint8_t> hud_bytes((std::istreambuf_iterator<char>(in)),
                                       std::istreambuf_iterator<char>());
        doc["entries"].push_back({
            {"category", "hd-hud"}, {"asset", "asset_hud"}, {"offset", 0},
            {"format", "rgba16"}, {"source_width", 16}, {"source_height", 16},
            {"width", 32}, {"height", 32}, {"file", "hd-hud/h.png"},
            {"sha256", sha256_hex(hud_bytes.data(), hud_bytes.size())},
        });
        { std::ofstream f(root / "manifest.json"); f << doc.dump(2); }
        Manager m;
        ConfigResult r = m.configure(kWorld | kHud, root.string(), ctx.CallbacksFor());
        Check(!r.ok && r.loaded_entries == 1 && r.failed_categories == 1 &&
                  r.active_categories == kHud && ctx.registered.size() == 1,
              "one malformed category fails closed while valid category loads");
        Check(m.resolve(ctx.assets["asset_a"].storage.data(), 0xFD000000u) == nullptr,
              "failed category resolves stock fallback");
        Check(m.resolve(ctx.assets["asset_hud"].storage.data(), 0xFD000000u) != nullptr,
              "valid category still resolves");
    }
    {
        auto root = MakeRoot("register_fail");
        Context ctx = MakeContext();
        ctx.fail_register_asset = "asset_a";
        BuildManifest(root, {
            {"hd-world", "asset_a", 0, "rgba16", 32, 32, 64, 64, "hd-world/a.png", 1},
            {"hd-hud", "asset_hud", 0, "rgba16", 16, 16, 32, 32, "hd-hud/h.png", 2},
        });
        Manager m;
        ConfigResult r = m.configure(kWorld | kHud, root.string(), ctx.CallbacksFor());
        Check(r.active_categories == kHud && r.failed_categories == 1 &&
                  ctx.registered.size() == 1,
              "texture registration failure isolates category and falls back");
    }
}

void TestStatusAndHits() {
    {
        auto root = MakeRoot("status_valid");
        Context ctx = MakeContext();
        Manager manager;
        Callbacks cb = ctx.CallbacksFor();
        BuildManifest(root, {
            {"hd-world", "asset_a", 0, "rgba16", 32, 32, 64, 64,
             "hd-world/a.png", 1},
            {"hd-world", "asset_a", 2048, "i4", 64, 64, 256, 256,
             "hd-world/b.png", 2},
            {"hd-hud", "asset_hud", 0, "rgba16", 16, 16, 32, 32,
             "hd-hud/h.png", 3},
            {"hd-font", "fontbuffer", (0x110u + 65u) * 128u, "i4", 16, 16,
             256, 256, "hd-font/g.png", 4},
        });
        ConfigResult on = manager.configure(kWorld | kHud, root.string(), cb);
        Check(on.ok && on.loaded_entries == 3 &&
                  on.categories[0].active && on.categories[0].loaded_entries == 2 &&
                  on.categories[0].manifest_entries == 2 &&
                  on.categories[1].active && on.categories[1].loaded_entries == 1 &&
                  on.categories[4].requested == false &&
                  on.categories[4].manifest_entries == 1,
              "configure status reports per-category requested/active/loaded counts");
        StatusSnapshot st = manager.status();
        Check(st.requested_categories == (kWorld | kHud) &&
                  st.active_categories == (kWorld | kHud) && st.ok &&
                  st.loaded_entries == 3 && st.failed_categories == 0 &&
                  st.categories[0].loaded_entries == 2 &&
                  st.categories[0].hits == 0 && st.categories[1].hits == 0,
              "status snapshot starts with zero hit counts");
        auto* base_a = ctx.assets["asset_a"].storage.data();
        auto* base_hud = ctx.assets["asset_hud"].storage.data();
        const uint32_t rgba16_w0 = (0xFDu << 24);
        const uint32_t i4_w0 = (0xFD0u << 20) | (4u << 21);
        Check(manager.resolve(base_a, rgba16_w0) != nullptr,
              "world hit 1 resolves");
        Check(manager.resolve(base_a + 2048, i4_w0) != nullptr,
              "world hit 2 resolves");
        Check(manager.resolve(base_hud, rgba16_w0) != nullptr,
              "hud hit resolves");
        Check(manager.resolve(base_a + 16, rgba16_w0) == nullptr,
              "non-matching resolve does not count as a hit");
        st = manager.status();
        Check(st.categories[0].hits == 2 && st.categories[1].hits == 1 &&
                  st.categories[4].hits == 0,
              "status distinguishes registered entries from actual draw hits");
        ConfigResult cached = manager.configure(kWorld | kHud, root.string(), cb);
        Check(cached.ok && manager.status().categories[0].hits == 2,
              "cached configuration preserves hit counters");
        ConfigResult off = manager.configure(0, root.string(), cb);
        st = manager.status();
        Check(off.ok && st.requested_categories == 0 && st.active_categories == 0 &&
                  st.loaded_entries == 0 && st.categories[0].hits == 0 &&
                  st.categories[1].hits == 0 && !st.categories[0].requested &&
                  !st.categories[0].active,
              "Off clears per-category status and hit counters");
        manager.configure(kWorld, root.string(), cb);
        manager.resolve(base_a, rgba16_w0);
        manager.shutdown();
        st = manager.status();
        Check(st.requested_categories == 0 && st.loaded_entries == 0 &&
                  st.categories[0].hits == 0 && st.categories[0].loaded_entries == 0,
              "shutdown clears status and hit counters");
    }
    {
        auto root = MakeRoot("status_partial");
        Context ctx = MakeContext();
        Manager manager;
        BuildManifest(root, {
            {"hd-hud", "asset_hud", 0, "rgba16", 16, 16, 32, 32,
             "hd-hud/h.png", 1},
        });
        ConfigResult r = manager.configure(kWorld | kHud, root.string(),
                                           ctx.CallbacksFor());
        StatusSnapshot st = manager.status();
        Check(r.ok && st.active_categories == kHud &&
                  st.categories[0].requested && !st.categories[0].active &&
                  st.categories[0].manifest_entries == 0 &&
                  std::strcmp(st.categories[0].reason, "no-entries") == 0,
              "requested category missing from manifest is visible in status");
    }
    {
        auto root = MakeRoot("status_failed");
        Context ctx = MakeContext();
        EntrySpec bad{"hd-world", "asset_a", 0, "rgba16", 32, 32, 64, 64,
                      "hd-world/a.png", 1};
        bad.corrupt_sha = true;
        BuildManifest(root, {bad});
        Manager manager;
        ConfigResult r = manager.configure(kWorld, root.string(),
                                           ctx.CallbacksFor());
        StatusSnapshot st = manager.status();
        Check(!r.ok && st.categories[0].requested &&
                  !st.categories[0].active &&
                  st.categories[0].loaded_entries == 0 &&
                  std::strncmp(st.categories[0].reason, "sha256:", 7) == 0 &&
                  st.categories[0].hits == 0,
              "failed category keeps its own failure reason in status");
    }
    {
        auto root = MakeRoot("status_missing_manifest");
        Context ctx = MakeContext();
        Manager manager;
        ConfigResult r = manager.configure(kWorld | kFont, root.string(),
                                           ctx.CallbacksFor());
        StatusSnapshot st = manager.status();
        Check(!r.ok && st.categories[0].requested && !st.categories[0].active &&
                  st.categories[4].requested && !st.categories[4].active &&
                  std::strcmp(st.categories[0].reason, "manifest-absent") == 0 &&
                  std::strcmp(st.categories[4].reason, "manifest-absent") == 0,
              "missing manifest reports manifest-absent for every requested category");
    }
    {
        auto root = MakeRoot("status_absent_cached");
        Context ctx = MakeContext();
        Manager manager;
        ConfigResult first = manager.configure(kWorld, root.string(),
                                               ctx.CallbacksFor());
        Check(!first.ok && std::strcmp(first.reason, "manifest-absent") == 0,
              "absent manifest is distinguished from a malformed manifest");
        BuildManifest(root, {{"hd-world", "asset_a", 0, "rgba16", 32, 32,
                              64, 64, "hd-world/a.png", 1}});
        ConfigResult cached = manager.configure(kWorld, root.string(),
                                                ctx.CallbacksFor());
        Check(!cached.ok && std::strcmp(cached.reason, "manifest-absent") == 0 &&
                  cached.revision == first.revision && ctx.register_calls == 0,
              "absent pack is cached for the same mask without disk retries");
        ConfigResult off = manager.configure(0, root.string(), ctx.CallbacksFor());
        Check(off.ok, "Off transition succeeds after an absent pack");
        ConfigResult retried = manager.configure(kWorld, root.string(),
                                                 ctx.CallbacksFor());
        Check(retried.ok && retried.loaded_entries == 1 &&
                  retried.revision > off.revision && ctx.registered.size() == 1,
              "Off then On retries and loads a newly installed pack");
        ConfigResult malformed_root = [&]() {
            auto bad_root = MakeRoot("status_malformed_retry");
            {
                std::ofstream f(bad_root / "manifest.json");
                f << "{bad";
            }
            ConfigResult bad = manager.configure(kHud, bad_root.string(),
                                                 ctx.CallbacksFor());
            Check(!bad.ok && std::strcmp(bad.reason, "manifest-json") == 0,
                  "malformed manifest reports a distinct parse reason");
            BuildManifest(bad_root, {{"hd-hud", "asset_hud", 0, "rgba16", 16, 16,
                                      32, 32, "hd-hud/h.png", 2}});
            ConfigResult repaired = manager.configure(kHud, bad_root.string(),
                                                      ctx.CallbacksFor());
            Check(repaired.ok && repaired.loaded_entries == 1,
                  "malformed manifest still retries after repair");
            return repaired;
        }();
        (void)malformed_root;
    }
}

}  // namespace

int main() {
    TestOffAndValidPack();
    TestMalformedAndFallback();
    TestStatusAndHits();
    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
