// SSSVRecomp-NX 2026-12-11 (T06b/T06c) - local-only runtime glue.
//
// 1. Mods are architecturally disabled on Horizon (D3: no dlopen, no JIT, no
//    LiveRecomp). The pinned `recomp.cpp` still owns the mod API surface, so
//    this file provides the ModContext methods it references with explicit
//    fail-closed behaviour: no mods are scanned, loaded or reported. Nothing
//    here fabricates a successful mod load.
// 2. `N64Recomp::live_recompiler_init` is a no-op for the same reason.
// 3. The destructors below exist only because ModContext owns unique_ptrs whose
//    out-of-line destructors live in the excluded live recompiler/mod sources.
//    They free the pinned header's own storage and never recompile anything.

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "librecomp/mods.hpp"
#include "recompiler/context.h"
#include "recompiler/live_recompiler.h"

extern "C" {
    uint32_t builtin_base_event_index = 0;
}

// Mods are never loaded, so no DynamicLibrary is ever constructed. The pinned
// ModHandle owns a vector<unique_ptr<DynamicLibrary>> whose element destructor
// needs the complete type; the real platform class lives in the excluded
// mods.cpp. This no-mods definition supplies only the destructibility that the
// vector requires.
namespace recomp {
    namespace mods {
        class DynamicLibrary {
            public:
                DynamicLibrary() = delete;
                ~DynamicLibrary() = default;
                DynamicLibrary(const DynamicLibrary &) = delete;
                DynamicLibrary &operator=(const DynamicLibrary &) = delete;
                DynamicLibrary(DynamicLibrary &&) = delete;
                DynamicLibrary &operator=(DynamicLibrary &&) = delete;
        };
    }
}

namespace recomp {
    namespace mods {
        ModContext::ModContext() = default;
        ModContext::~ModContext() = default;

        void ModContext::register_game(const std::string &mod_game_id) {
            (void)mod_game_id;
        }

        void ModContext::register_embedded_mod(const std::string &mod_id, std::span<const uint8_t> mod_bytes) {
            (void)mod_id;
            (void)mod_bytes;
        }

        void ModContext::register_deprecated_mod(const std::string &mod_id, DeprecationStatus deprecation_status,
                                                 const Version &maximum_version) {
            (void)mod_id;
            (void)deprecation_status;
            (void)maximum_version;
        }

        std::vector<ModOpenErrorDetails> ModContext::scan_mod_folder(const std::filesystem::path &mod_folder) {
            (void)mod_folder;
            return {};
        }

        void ModContext::close_mods() {
        }

        void ModContext::load_mods_config() {
        }

        void ModContext::enable_mod(const std::string &mod_id, bool enabled, bool trigger_save) {
            (void)mod_id;
            (void)enabled;
            (void)trigger_save;
        }

        bool ModContext::is_mod_enabled(const std::string &mod_id) const {
            (void)mod_id;
            return false;
        }

        bool ModContext::is_mod_auto_enabled(const std::string &mod_id) const {
            (void)mod_id;
            return false;
        }

        bool ModContext::is_mod_deprecated(const std::string &mod_id, const Version &mod_version) const {
            (void)mod_id;
            (void)mod_version;
            return false;
        }

        DeprecationStatus ModContext::get_mod_deprecation_status(const std::string &mod_id) const {
            (void)mod_id;
            return DeprecationStatus::Unknown;
        }

        Version ModContext::get_mod_deprecation_version(const std::string &mod_id) const {
            (void)mod_id;
            return {};
        }

        std::string ModContext::get_mod_id_from_filename(const std::filesystem::path &mod_filename) const {
            (void)mod_filename;
            return {};
        }

        std::filesystem::path ModContext::get_mod_filename(const std::string &mod_id) const {
            (void)mod_id;
            return {};
        }

        size_t ModContext::get_mod_order_index(const std::string &mod_id) const {
            (void)mod_id;
            return static_cast<size_t>(-1);
        }

        size_t ModContext::get_mod_order_index(size_t mod_index) const {
            (void)mod_index;
            return static_cast<size_t>(-1);
        }

        std::optional<ModDetails> ModContext::get_details_for_mod(const std::string &mod_id) const {
            (void)mod_id;
            return std::nullopt;
        }

        std::vector<ModDetails> ModContext::get_all_mod_details(const std::string &mod_game_id) {
            (void)mod_game_id;
            return {};
        }

        size_t ModContext::game_mode_count(const std::string &mod_game_id, bool include_disabled) const {
            (void)mod_game_id;
            (void)include_disabled;
            return 0;
        }

        recomp::Version ModContext::get_mod_version(size_t mod_index) {
            (void)mod_index;
            return {};
        }

        std::string ModContext::get_mod_id(size_t mod_index) {
            (void)mod_index;
            return {};
        }

        void ModContext::set_mod_index(const std::string &mod_game_id, const std::string &mod_id, size_t index) {
            (void)mod_game_id;
            (void)mod_id;
            (void)index;
        }

        const config::ConfigSchema &ModContext::get_mod_config_schema(const std::string &mod_id) const {
            (void)mod_id;
            return empty_schema;
        }

        config::Config *ModContext::get_mod_config(const std::string &mod_id) {
            (void)mod_id;
            return nullptr;
        }

        const std::vector<char> &ModContext::get_mod_thumbnail(const std::string &mod_id) const {
            (void)mod_id;
            return empty_bytes;
        }

        void ModContext::set_mod_config_value(size_t mod_index, const std::string &option_id,
                                              const config::ConfigValueVariant &value) {
            (void)mod_index;
            (void)option_id;
            (void)value;
        }

        void ModContext::set_mod_config_value(const std::string &mod_id, const std::string &option_id,
                                              const config::ConfigValueVariant &value) {
            (void)mod_id;
            (void)option_id;
            (void)value;
        }

        config::ConfigValueVariant ModContext::get_mod_config_value(size_t mod_index,
                                                                    const std::string &option_id) const {
            (void)mod_index;
            (void)option_id;
            return {};
        }

        config::ConfigValueVariant ModContext::get_mod_config_value(const std::string &mod_id,
                                                                    const std::string &option_id) const {
            (void)mod_id;
            (void)option_id;
            return {};
        }

        std::string ModContext::get_latest_game_mode_id() const {
            return {};
        }

        void ModContext::set_latest_game_mode_id(const std::string &game_mode_id) {
            (void)game_mode_id;
        }

        ModContentTypeId ModContext::register_content_type(const ModContentType &type) {
            (void)type;
            return ModContentTypeId{0};
        }

        bool ModContext::register_container_type(const std::string &extension,
                                                 const std::vector<ModContentTypeId> &content_types,
                                                 bool requires_manifest) {
            (void)extension;
            (void)content_types;
            (void)requires_manifest;
            return false;
        }

        std::string ModContext::get_mod_display_name(size_t mod_index) const {
            (void)mod_index;
            return {};
        }

        std::filesystem::path ModContext::get_mod_path(size_t mod_index) const {
            (void)mod_index;
            return {};
        }

        std::pair<std::string, std::string> ModContext::get_mod_import_info(size_t mod_index,
                                                                            size_t import_index) const {
            (void)mod_index;
            (void)import_index;
            return {};
        }

        DependencyStatus ModContext::is_dependency_met(size_t mod_index, const std::string &dependency_id) const {
            (void)mod_index;
            (void)dependency_id;
            return DependencyStatus::InvalidDependency;
        }

        std::vector<ModLoadErrorDetails> ModContext::load_mods(const GameEntry &game_entry,
                                                               const std::string &game_mode_id, uint8_t *rdram,
                                                               int32_t load_address, uint32_t &ram_used) {
            (void)game_entry;
            (void)game_mode_id;
            (void)rdram;
            (void)load_address;
            ram_used = 0;
            return {};
        }

        void ModContext::set_mods_config_path(const std::filesystem::path &path) {
            mods_config_path = path;
        }

        void ModContext::set_mod_config_directory(const std::filesystem::path &path) {
            mod_config_directory = path;
        }

        void register_config_exports() {
            // No mod config exports exist when mods are disabled.
        }

        void register_hook_exports() {
            // No hook exports exist when mods are disabled.
        }

        std::string error_to_string(ModLoadError error) {
            (void)error;
            return "mods are disabled in this native build";
        }

        std::string error_to_string(ModOpenError error) {
            (void)error;
            return "mods are disabled in this native build";
        }

        // Required by ModContext's vector<ModHandle> destructor. The pinned
        // header declares the destructor out of line in mods.cpp, which is not
        // compiled for Horizon.
        ModHandle::~ModHandle() = default;

        // The pinned header declares these out of line; the vtable for the
        // abstract code handle is emitted with the first non-inline virtual.
        // No live-recompiled code handle is ever constructed on Horizon, so
        // each entry fails closed.
        void LiveRecompilerCodeHandle::set_imported_function(size_t import_index, GenericFunction func) {
            (void)import_index;
            (void)func;
        }

        CodeModLoadError LiveRecompilerCodeHandle::populate_reference_symbols(
            const N64Recomp::Context &context, std::string &error_param) {
            (void)context;
            error_param = "live recompiler disabled on Horizon";
            return CodeModLoadError::FailedToRecompile;
        }

        GenericFunction LiveRecompilerCodeHandle::get_function_handle(size_t func_index) {
            (void)func_index;
            return {};
        }
    }
}

namespace N64Recomp {
    void live_recompiler_init() {
        // Live recompilation and code mods are disabled on Horizon (D3).
    }

    LiveGeneratorOutput::~LiveGeneratorOutput() = default;

    // ModContext owns a vector of unique_ptr<ShimFunction>; the destructor is
    // declared out of line in the excluded live recompiler source. No shim is
    // ever constructed here (no live recompiler), so the default body is the
    // correct cleanup.
    ShimFunction::~ShimFunction() = default;
}
