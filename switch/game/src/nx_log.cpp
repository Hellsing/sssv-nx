// SSSVRecomp-NX 2026-12-11 (T06) - native run log.

#include "nx_log.h"

#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace {
    std::mutex g_log_mutex;
    std::FILE *g_log = nullptr;

    void write_record(const char *format, va_list args, std::FILE *file) {
        va_list copy;
        va_copy(copy, args);
        std::vfprintf(file, format, copy);
        std::fputc('\n', file);
        va_end(copy);
        std::fflush(file);
    }
}

extern "C" void sssvnx_log(const char *format, ...) {
    std::lock_guard lock(g_log_mutex);

    va_list args;
    va_start(args, format);
    write_record(format, args, stdout);
    va_end(args);

    if (g_log != nullptr) {
        va_start(args, format);
        write_record(format, args, g_log);
        va_end(args);
    }
}

namespace sssvnx {
    bool log_open(const char *path) {
        std::lock_guard lock(g_log_mutex);
        if (g_log != nullptr) {
            return true;
        }
        g_log = std::fopen(path, "w");
        if (g_log != nullptr) {
            std::setvbuf(g_log, nullptr, _IONBF, 0);
        }
        return g_log != nullptr;
    }

    void log_close() {
        std::lock_guard lock(g_log_mutex);
        if (g_log != nullptr) {
            std::fflush(g_log);
            std::fclose(g_log);
            g_log = nullptr;
        }
    }
}
