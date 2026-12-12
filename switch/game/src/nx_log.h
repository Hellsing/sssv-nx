#pragma once

// SSSVRecomp-NX 2026-12-11 (T06) - native run log.
//
// Primary evidence is the live `nxlink -s` stream; this durable file is the
// secondary channel. Every record is written to stdout (nxlink) and, when open,
// to an SD-card file. The log is explicitly flushing so a hang still leaves the
// last reached milestone on the card.

#if defined(__GNUC__)
extern "C" void sssvnx_log(const char *format, ...)
    __attribute__((format(printf, 1, 2)));
#else
extern "C" void sssvnx_log(const char *format, ...);
#endif

namespace sssvnx {
    bool log_open(const char *path);
    void log_close();
}
