/* Host validation of the optional HD texture pack core against a real
 * converted pack (PNG decode through the pinned stb_image header).
 *
 * Usage: hd_texture_pack_host_test <pack-root>
 * If <pack-root>/manifest.json is absent the test exits 77 (skip). The test
 * uses synthetic in-memory asset storage and a fake texture registry; it
 * reads no ROM or game data and performs no GPU work.
 */
#include "hd_texture_core.h"

#include <nlohmann/json.hpp>
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <utility>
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

uint32_t GbiFormat(const std::string& format) {
    if (format == "rgba16" || format == "rgba32") return 0;
    if (format == "ci4" || format == "ci8") return 2;
    if (format == "ia4" || format == "ia8" || format == "ia16") return 3;
    if (format == "i4" || format == "i8") return 4;
    return 7;
}

struct FakeAsset {
    std::vector<uint8_t> storage;
};

struct Registered {
    uint32_t width = 0;
    uint32_t height = 0;
    float hbs = 0.0f;
    float vps = 0.0f;
    std::string asset;
    uint32_t offset = 0;
    uint32_t bytes = 0;
};

struct Context {
    std::map<std::string, FakeAsset> assets;
    std::map<std::string, Registered> registered;
    int decode_calls = 0;
    int decode_failures = 0;

    FakeAsset& Asset(const std::string& name) {
        auto it = assets.find(name);
        if (it != assets.end()) return it->second;
        FakeAsset a;
        if (name == "fontbuffer") {
            a.storage.assign(57008, 0);
        } else if (name == "D_80302E88") {
            a.storage.assign(0xad578, 0);
        } else {
            a.storage.assign(0x200000, 0);
        }
        return assets.emplace(name, std::move(a)).first->second;
    }

    static bool Resolve(void* user, const char* name, const void** base,
                        uint32_t* capacity, uint32_t* data_size) {
        auto* self = static_cast<Context*>(user);
        FakeAsset& a = self->Asset(name);
        *base = a.storage.data();
        *capacity = static_cast<uint32_t>(a.storage.size());
        *data_size = *capacity;
        return true;
    }

    static bool Decode(void* user, const uint8_t* bytes, size_t size,
                       uint32_t expected_width, uint32_t expected_height,
                       std::vector<uint8_t>* rgba, char* reason,
                       size_t reason_cap) {
        auto* self = static_cast<Context*>(user);
        ++self->decode_calls;
        int w = 0, h = 0, channels = 0;
        if (!stbi_info_from_memory(bytes, static_cast<int>(size), &w, &h, &channels)) {
            std::snprintf(reason, reason_cap, "png-info:%s", stbi_failure_reason());
            ++self->decode_failures;
            return false;
        }
        if (w <= 0 || h <= 0 || static_cast<uint32_t>(w) != expected_width ||
            static_cast<uint32_t>(h) != expected_height) {
            std::snprintf(reason, reason_cap, "png-dims:%dx%d", w, h);
            ++self->decode_failures;
            return false;
        }
        unsigned char* pixels = stbi_load_from_memory(bytes, static_cast<int>(size),
                                                      &w, &h, &channels, 4);
        if (pixels == nullptr) {
            std::snprintf(reason, reason_cap, "png-load:%s", stbi_failure_reason());
            ++self->decode_failures;
            return false;
        }
        const size_t need = static_cast<size_t>(expected_width) *
                            expected_height * 4u;
        rgba->assign(pixels, pixels + need);
        stbi_image_free(pixels);
        return true;
    }

    static bool Register(void* user, const Callbacks::RegisterInfo& info,
                         char* reason, size_t reason_cap) {
        auto* self = static_cast<Context*>(user);
        if (info.rgba_size != static_cast<size_t>(info.hd_width) *
                                 info.hd_height * 4u) {
            std::snprintf(reason, reason_cap, "size");
            return false;
        }
        if (self->registered.count(info.resource_path) != 0) {
            std::snprintf(reason, reason_cap, "duplicate-path");
            return false;
        }
        Registered r;
        r.width = info.hd_width;
        r.height = info.hd_height;
        r.hbs = info.h_byte_scale;
        r.vps = info.v_pixel_scale;
        r.asset = info.asset;
        r.offset = info.offset;
        r.bytes = info.source_bytes;
        self->registered[info.resource_path] = std::move(r);
        return true;
    }

    static void Unregister(void* user, const char* path) {
        static_cast<Context*>(user)->registered.erase(path);
    }

    Callbacks CallbacksFor() {
        Callbacks cb{};
        cb.user = this;
        cb.resolve_asset = &Context::Resolve;
        cb.decode_png = &Context::Decode;
        cb.register_texture = &Context::Register;
        cb.unregister_texture = &Context::Unregister;
        return cb;
    }
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("SKIP: usage: %s <pack-root>\n", argv[0]);
        return 77;
    }
    const std::string root = argv[1];
    std::string manifest_path = root + "/manifest.json";
    FILE* probe = std::fopen(manifest_path.c_str(), "rb");
    if (probe == nullptr) {
        std::printf("SKIP: manifest not present at %s\n", manifest_path.c_str());
        return 77;
    }
    std::fclose(probe);

    Context ctx;
    Manager manager;
    const Callbacks cb = ctx.CallbacksFor();
    const uint32_t all = kWorld | kHud | kMenu | kTitle | kFont;

    ConfigResult off = manager.configure(0, root, cb);
    Check(off.ok && off.loaded_entries == 0 && ctx.decode_calls == 0 &&
              ctx.registered.empty(),
          "disabled HD config performs no pack decode/register");

    ConfigResult on = manager.configure(all, root, cb);
    if (!on.ok || on.failed_categories != 0) {
        std::printf("FAIL: configure reason=%s active=0x%X failed=%u\n",
                    on.reason, on.active_categories, on.failed_categories);
    }
    Check(on.ok && on.failed_categories == 0, "real converted pack loads cleanly");
    Check(on.active_categories == all, "all five categories active");
    Check(on.loaded_entries > 80 && on.loaded_entries <= kMaxEntries,
          "converted entry count within bounds");
    {
        const StatusSnapshot st = manager.status();
        const uint32_t expected[5] = {12, 5, 3, 1, 70};
        bool counts_ok = st.ok && st.requested_categories == all &&
                         st.active_categories == all &&
                         st.loaded_entries == 91 && st.failed_categories == 0;
        for (int i = 0; i < 5; ++i) {
            counts_ok = counts_ok && st.categories[i].requested &&
                        st.categories[i].active &&
                        st.categories[i].manifest_entries == expected[i] &&
                        st.categories[i].loaded_entries == expected[i] &&
                        st.categories[i].hits == 0;
        }
        Check(counts_ok,
              "status exposes 12/5/3/1/70 loaded entries with zero hits before draw");
    }
    Check(ctx.decode_calls == static_cast<int>(on.loaded_entries) &&
              ctx.decode_failures == 0,
          "every converted PNG decoded through stb_image");
    Check(ctx.registered.size() == on.loaded_entries,
          "unique stable resource path per entry");

    auto parse_hex = [](const std::string& hex) {
        std::vector<uint8_t> out;
        if (hex.size() % 2 != 0) return out;
        auto nibble = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        };
        for (size_t i = 0; i < hex.size(); i += 2) {
            const int hi = nibble(hex[i]);
            const int lo = nibble(hex[i + 1]);
            if (hi < 0 || lo < 0) return std::vector<uint8_t>{};
            out.push_back(static_cast<uint8_t>((hi << 4) | lo));
        }
        return out;
    };

    std::ifstream manifest_stream(manifest_path);
    nlohmann::json manifest = nlohmann::json::parse(manifest_stream);
    std::map<std::pair<std::string, uint32_t>, uint32_t> expected_gbi_fmt;
    std::map<std::pair<std::string, uint32_t>, std::vector<uint8_t>> expected_probes;
    for (const auto& entry : manifest.at("entries")) {
        const auto key = std::make_pair(entry.at("asset").get<std::string>(),
                                        entry.at("offset").get<uint32_t>());
        expected_gbi_fmt[key] =
            GbiFormat(entry.at("format").get<std::string>());
        if (entry.contains("source_probe")) {
            std::vector<uint8_t> probe =
                parse_hex(entry.at("source_probe").get<std::string>());
            Check(probe.size() >= 16 && probe.size() <= 32,
                  "manifest source_probe has bounded decoded length");
            if (!probe.empty()) expected_probes[key] = std::move(probe);
        }
    }

    uint64_t decoded_bytes = 0;
    bool scales_ok = true;
    for (const auto& [path, r] : ctx.registered) {
        decoded_bytes += static_cast<uint64_t>(r.width) * r.height * 4u;
        Check(path.rfind("hdtex/", 0) == 0 && path.size() > 20,
              "resource path uses stable hdtex prefix");
        Check(r.width >= 16 && r.height >= 16 && r.width <= kMaxDimension &&
                  r.height <= kMaxDimension,
              "registered HD dimensions within cap");
        scales_ok = scales_ok && r.hbs > 0.0f && r.vps > 0.0f &&
                    r.hbs <= 512.0f && r.vps <= 512.0f;
    }
    Check(scales_ok, "registered HByteScale/VPixelScale finite and bounded");
    Check(decoded_bytes <= kMaxDecodedBytes, "real pack stays within decoded budget");

    // Validate resolution through the same source-address + G_SETIMG format
    // identity the production translator uses, for every registered entry.
    int resolved = 0;
    int probe_resolved = 0;
    for (const auto& [path, r] : ctx.registered) {
        auto fmt_it = expected_gbi_fmt.find({r.asset, r.offset});
        Check(fmt_it != expected_gbi_fmt.end(),
              "registered entry exists in manifest with known format");
        if (fmt_it == expected_gbi_fmt.end()) continue;
        FakeAsset& a = ctx.Asset(r.asset);
        auto probe_it = expected_probes.find({r.asset, r.offset});
        if (probe_it != expected_probes.end()) {
            std::memcpy(a.storage.data() + r.offset, probe_it->second.data(),
                        probe_it->second.size());
        }
        const uint32_t w0 = fmt_it->second << 21;
        const char* result = manager.resolve(a.storage.data() + r.offset, w0);
        if (result != nullptr && std::strncmp(result, "__OTR__hdtex/", 13) == 0) {
            ++resolved;
            if (probe_it != expected_probes.end()) {
                ++probe_resolved;
                a.storage[r.offset] ^= 0xFFu;
                Check(manager.resolve(a.storage.data() + r.offset, w0) == nullptr,
                      "probed shared-buffer collision falls back to stock");
                a.storage[r.offset] ^= 0xFFu;
            }
        }
        Check(manager.resolve(a.storage.data() + r.offset, (fmt_it->second ^ 1u) << 21) == nullptr,
              "same address with a different G_SETIMG format falls back");
    }
    Check(resolved == static_cast<int>(on.loaded_entries),
          "every registered entry resolves by exact source address+format");
    Check(probe_resolved == static_cast<int>(expected_probes.size()) &&
              expected_probes.size() >= 4,
          "every probed runtime-buffer entry resolves and rejects mismatched content");
    Check(expected_probes.count({"gfxspecific", 0x4210u}) == 1 &&
              expected_probes.count({"gfxspecific", 0x4A10u}) == 1,
          "segment-5 signpost entries use gfxspecific offsets with source probes");

    {
        const StatusSnapshot st = manager.status();
        uint64_t total_hits = 0;
        for (int i = 0; i < 5; ++i) total_hits += st.categories[i].hits;
        Check(total_hits >= static_cast<uint64_t>(resolved) &&
                  st.categories[0].hits >= 12 && st.categories[4].hits >= 70,
              "status counts actual draw hits per category after resolution");
    }
    ConfigResult off2 = manager.configure(0, root, cb);
    Check(off2.ok && ctx.registered.empty() && ctx.decode_calls ==
              static_cast<int>(on.loaded_entries),
          "turning HD off unregisters resources without re-reading pack");
    {
        const StatusSnapshot st = manager.status();
        uint64_t total_hits = 0;
        for (int i = 0; i < 5; ++i) total_hits += st.categories[i].hits;
        Check(st.requested_categories == 0 && st.active_categories == 0 &&
                  st.loaded_entries == 0 && total_hits == 0,
              "Off clears real-pack status and hit counters");
    }
    ConfigResult on2 = manager.configure(all, root, cb);
    Check(on2.ok && on2.loaded_entries == on.loaded_entries &&
              ctx.registered.size() == on.loaded_entries &&
              on2.revision > on.revision,
          "re-enabling restores pack with a new revision");
    ConfigResult warm = manager.configure(all, root, cb);
    Check(warm.revision == on2.revision &&
              ctx.decode_calls == static_cast<int>(on.loaded_entries) * 2,
          "unchanged configuration reuses loaded pack without re-decode");

    std::printf("RESULT: %s checks=%d failures=%d entries=%u decoded_bytes=%llu\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures,
                on.loaded_entries, (unsigned long long)decoded_bytes);
    return g_failures == 0 ? 0 : 1;
}
