#ifndef SSSVNX_DLFCN_SHIM_H
#define SSSVNX_DLFCN_SHIM_H

// Horizon has no dynamic loader for homebrew. The runtime's mod code compiles
// against this shim; every load fails cleanly, so mods are unavailable rather
// than a build blocker. Project-owned compatibility header, not an upstream edit.

#ifdef __cplusplus
extern "C" {
#endif

#define RTLD_LAZY 0
#define RTLD_NOW 0
#define RTLD_LOCAL 0
#define RTLD_GLOBAL 0

static inline void* dlopen(const char* filename, int flags) {
    (void)filename;
    (void)flags;
    return 0;
}

static inline void* dlsym(void* handle, const char* symbol) {
    (void)handle;
    (void)symbol;
    return 0;
}

static inline int dlclose(void* handle) {
    (void)handle;
    return 0;
}

static inline const char* dlerror(void) {
    return "dynamic loading is unavailable on Horizon";
}

/* dladdr is used by libultraship's Fast::IsValidResolvedAddress to decide
   whether a guest pointer resolves inside a loaded module. Horizon homebrew
   has no dynamic symbol table, so no address resolves; returning 0 is the
   correct fail-closed answer and keeps the caller on its slow path. */
typedef struct {
    const char* dli_fname;
    void* dli_fbase;
    const char* dli_sname;
    void* dli_saddr;
} Dl_info;

static inline int dladdr(const void* addr, Dl_info* info) {
    (void)addr;
    if (info != 0) {
        info->dli_fname = 0;
        info->dli_fbase = 0;
        info->dli_sname = 0;
        info->dli_saddr = 0;
    }
    return 0;
}

#ifdef __cplusplus
}
#endif

#endif
