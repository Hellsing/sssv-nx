/*
 * Durable, nxlink-independent startup diagnostics for the native route (M04A N08).
 *
 * Portable C17 implementation: no libnx, no stdio, no heap. Every byte goes
 * through the injected sink; the Switch backend writes and flushes each line
 * directly to SD so a subsequent hang leaves the last completed checkpoint.
 */

#include "startup_diag.h"

#define SSSV_DIAG_MAX_RECORDS 256u
#define SSSV_DIAG_MAX_BYTES 65536u
#define SSSV_DIAG_LINE_MAX 256u
#define SSSV_DIAG_HEADER_MAX 512u
#define SSSV_DIAG_ID_MAX 64u
#define SSSV_DIAG_PATH_MAX 128u
#define SSSV_DIAG_NOTE_KEY_MAX 24u
#define SSSV_DIAG_NOTE_VALUE_MAX 96u

static const char* const kCheckpointNames[SSSV_DIAG_COUNT] = {
    "PREMAIN",
    "MAIN_ENTER",
    "RUN_STATE_RESET_ENTER",
    "RUN_STATE_RESET_RETURN",
    "ROM_PATH_SET",
    "GFX_JOB_INIT_ENTER",
    "GFX_JOB_INIT_RETURN",
    "PLATFORM_INIT_ENTER",
    "AUTO_SLEEP_ENTER",
    "AUTO_SLEEP_RETURN",
    "SOCKET_INIT_ENTER",
    "SOCKET_INIT_RETURN",
    "NXLINK_CONNECT_ENTER",
    "NXLINK_CONNECT_SKIPPED",
    "NXLINK_CONNECT_RETURN",
    "PLATFORM_INIT_RETURN",
    "LUS_INIT_ENTER",
    "LUS_CONTEXT_RETURN",
    "LUS_LOG_ENTER",
    "LUS_LOG_RETURN",
    "LUS_CONFIG_ENTER",
    "LUS_CONFIG_RETURN",
    "LUS_CVARS_ENTER",
    "LUS_CVARS_RETURN",
    "LUS_CONTROLDECK_ENTER",
    "LUS_CONTROLDECK_RETURN",
    "LUS_RESOURCE_ENTER",
    "LUS_RESOURCE_RETURN",
    "LUS_CONSOLE_ENTER",
    "LUS_CONSOLE_RETURN",
    "LUS_WINDOW_ENTER",
    "LUS_WINDOW_RETURN",
    "LUS_AUDIO_ENTER",
    "LUS_AUDIO_RETURN",
    "LUS_EVENTS_ENTER",
    "LUS_EVENTS_RETURN",
    "LUS_INIT_RETURN",
    "GAME_BOOT_ENTER",
    "GAME_ROM_ENTER",
    "GAME_ROM_RETURN",
    "GAME_ENTRY_ENTER",
    "GAME_ENTRY_RETURN",
    "GAME_BOOT_RETURN",
    "FIRST_GAME_FRAME_ENTER",
    "FIRST_GFX_PUMP_ENTER",
    "FIRST_GFX_PUMP_RETURN",
    "FIRST_GAME_FRAME_RETURN",
    "FIRST_GFX_JOB_DEQUEUED",
    "FIRST_GRAPHICS_DRAW_ENTER",
    "FIRST_GRAPHICS_STAGE",
    "FIRST_GRAPHICS_REJECT",
    "FIRST_GRAPHICS_DRAW_FAILED",
    "FIRST_GRAPHICS_PRESENT",
    "PRECHECK",
    "SHUTDOWN_ENTER",
    "LUS_SHUTDOWN_ENTER",
    "LUS_SHUTDOWN_RETURN",
    "VERDICT",
    "SHUTDOWN_RETURN",
};

static const SssvDiagSink* g_sink;
static int g_attempted;
static int g_open_ok;
static int g_initialized;
static int g_failed;
static int g_init_error = SSSV_DIAG_OK;
static const char* g_failure_reason = "none";
static uint32_t g_seq;
static uint32_t g_records;
static size_t g_bytes;
static void (*g_failure_hook)(const char* reason);

typedef struct Buf {
    char data[SSSV_DIAG_LINE_MAX];
    size_t len;
} Buf;

static void buf_char(Buf* b, char c) {
    if (b->len < sizeof(b->data)) {
        b->data[b->len++] = c;
    }
}

static void buf_text(Buf* b, const char* s) {
    if (s == NULL) {
        return;
    }
    while (*s != '\0') {
        buf_char(b, *s++);
    }
}

static void buf_u64(Buf* b, uint64_t v) {
    char tmp[20];
    size_t n = 0;
    do {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v != 0u && n < sizeof(tmp));
    while (n > 0u) {
        buf_char(b, tmp[--n]);
    }
}

static void buf_i64(Buf* b, int64_t v) {
    if (v < 0) {
        buf_char(b, '-');
        /* Two's-complement magnitude without overflowing INT64_MIN. */
        buf_u64(b, (uint64_t)(-(v + 1)) + 1u);
    } else {
        buf_u64(b, (uint64_t)v);
    }
}

static int is_id_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
}

/* Local strlen to keep the pre-main path free of libc dependencies. */
static size_t strlen_local(const char* s) {
    size_t n = 0;
    if (s != NULL) {
        while (s[n] != '\0') {
            ++n;
        }
    }
    return n;
}

static int valid_run_id(const char* s) {
    if (s == NULL || s[0] == '\0') {
        return 0;
    }
    const size_t len = strlen_local(s);
    if (len == 0u || len > SSSV_DIAG_ID_MAX) {
        return 0;
    }
    if (s[0] == '.' || s[0] == '=') {
        return 0;
    }
    for (size_t i = 0; i < len; ++i) {
        if (!is_id_char(s[i])) {
            return 0;
        }
    }
    return 1;
}

static void append_bounded(char* dst, size_t capacity, size_t* pos, const char* src) {
    if (src == NULL) {
        return;
    }
    for (size_t i = 0; src[i] != '\0' && *pos + 1u < capacity; ++i) {
        dst[(*pos)++] = src[i];
    }
    dst[*pos] = '\0';
}

/* Keep only printable non-space ASCII, replacing anything else (including
   '=' and newlines) with '_'. */
static void sanitize_into(char* out, size_t capacity, const char* in, size_t max_len) {
    if (out == NULL || capacity == 0u) {
        return;
    }
    if (max_len >= capacity) {
        max_len = capacity - 1u;
    }
    size_t n = 0;
    if (in != NULL) {
        for (size_t i = 0; in[i] != '\0' && n < max_len; ++i) {
            const unsigned char c = (unsigned char)in[i];
            out[n++] = (c >= 0x21u && c <= 0x7Eu && c != '=') ? (char)c : '_';
        }
    }
    out[n] = '\0';
}

static void set_failure(int code, const char* reason) {
    if (code != SSSV_DIAG_OK && g_init_error == SSSV_DIAG_OK && !g_initialized) {
        g_init_error = code;
    }
    if (!g_failed) {
        g_failed = 1;
        g_failure_reason = reason;
        if (g_failure_hook != NULL) {
            g_failure_hook(reason);
        }
    }
}

static int write_bytes(const char* data, size_t len) {
    if (g_sink == NULL || !g_open_ok || g_failed) {
        return -1;
    }
    if (g_bytes + len > SSSV_DIAG_MAX_BYTES) {
        set_failure(SSSV_DIAG_ERR_LIMIT, "diag-limit-exceeded");
        return -1;
    }
    if (g_sink->write(g_sink->user, data, len) != 0) {
        set_failure(SSSV_DIAG_ERR_WRITE, "diag-write-failed");
        return -1;
    }
    g_bytes += len;
    return 0;
}

static uint64_t next_tick(void) {
    if (g_sink != NULL && g_sink->tick != NULL) {
        return g_sink->tick(g_sink->user);
    }
    return 0;
}

int sssv_diag_init(const SssvDiagSink* sink, const SssvDiagInfo* info) {
    if (g_attempted) {
        if (g_failed) {
            return g_init_error != SSSV_DIAG_OK ? g_init_error : SSSV_DIAG_ERR_STATE;
        }
        return SSSV_DIAG_OK;
    }
    if (sink == NULL || sink->open == NULL || sink->write == NULL ||
        info == NULL || info->path == NULL || info->path[0] == '\0') {
        g_attempted = 1;
        set_failure(SSSV_DIAG_ERR_INVALID, "diag-invalid-config");
        return SSSV_DIAG_ERR_INVALID;
    }

    g_sink = sink;
    g_attempted = 1;
    g_open_ok = 0;
    g_initialized = 0;
    g_failed = 0;
    g_init_error = SSSV_DIAG_OK;
    g_failure_reason = "none";
    g_seq = 0;
    g_records = 0;
    g_bytes = 0;

    if (sink->open(sink->user, info->path, 1) != 0) {
        g_init_error = SSSV_DIAG_ERR_OPEN;
        set_failure(SSSV_DIAG_ERR_OPEN, "diag-open-failed");
        return SSSV_DIAG_ERR_OPEN;
    }
    g_open_ok = 1;

    char build[SSSV_DIAG_ID_MAX + 1u];
    char run[SSSV_DIAG_ID_MAX + 1u];
    char path[SSSV_DIAG_PATH_MAX + 1u];
    sanitize_into(build, sizeof(build), info->build_id != NULL ? info->build_id : "unknown",
                  SSSV_DIAG_ID_MAX);
    if (build[0] == '\0') {
        sanitize_into(build, sizeof(build), "unknown", SSSV_DIAG_ID_MAX);
    }
    if (info->run_id != NULL && valid_run_id(info->run_id)) {
        sanitize_into(run, sizeof(run), info->run_id, SSSV_DIAG_ID_MAX);
    } else {
        sanitize_into(run, sizeof(run), "unset", SSSV_DIAG_ID_MAX);
    }
    sanitize_into(path, sizeof(path), info->path, SSSV_DIAG_PATH_MAX);

    char header[SSSV_DIAG_HEADER_MAX];
    size_t pos = 0;
    header[0] = '\0';
    append_bounded(header, sizeof(header), &pos, "SSSV-DIAG v1\nBUILD=");
    append_bounded(header, sizeof(header), &pos, build);
    append_bounded(header, sizeof(header), &pos, "\nRUN=");
    append_bounded(header, sizeof(header), &pos, run);
    append_bounded(header, sizeof(header), &pos, "\nPATH=");
    append_bounded(header, sizeof(header), &pos, path);
    append_bounded(header, sizeof(header), &pos, "\n");
    const size_t n = pos;

    if (write_bytes(header, n) != 0) {
        return g_init_error != SSSV_DIAG_OK ? g_init_error : SSSV_DIAG_ERR_WRITE;
    }
    g_initialized = 1;
    return SSSV_DIAG_OK;
}

void sssv_diag_shutdown(void) {
    if (g_open_ok && g_sink != NULL && g_sink->close != NULL) {
        g_sink->close(g_sink->user);
    }
    g_sink = NULL;
    g_attempted = 0;
    g_open_ok = 0;
    g_initialized = 0;
    g_failed = 0;
    g_init_error = SSSV_DIAG_OK;
    g_failure_reason = "none";
    g_seq = 0;
    g_records = 0;
    g_bytes = 0;
}

int sssv_diag_initialized(void) {
    return g_initialized;
}

int sssv_diag_failed(void) {
    return g_failed;
}

int sssv_diag_unavailable(void) {
    return (!g_initialized || g_failed) ? 1 : 0;
}

const char* sssv_diag_failure_reason(void) {
    return g_failure_reason != NULL ? g_failure_reason : "none";
}

const char* sssv_diag_status_reason(void) {
    if (g_failed) {
        return sssv_diag_failure_reason();
    }
    return g_initialized ? "ok" : "diag-uninitialized";
}

void sssv_diag_set_failure_hook(void (*hook)(const char* reason)) {
    g_failure_hook = hook;
}

void sssv_diag_record(SssvDiagCheckpoint point, int64_t value, int64_t extra) {
    if (!g_initialized || g_failed) {
        return;
    }
    if (!sssv_diag_checkpoint_is_valid(point)) {
        return;
    }
    if (g_records >= SSSV_DIAG_MAX_RECORDS) {
        set_failure(SSSV_DIAG_ERR_LIMIT, "diag-limit-exceeded");
        return;
    }
    Buf b;
    b.len = 0;
    buf_char(&b, '#');
    buf_u64(&b, g_seq);
    buf_char(&b, ' ');
    buf_text(&b, kCheckpointNames[point]);
    buf_text(&b, " value=");
    buf_i64(&b, value);
    buf_text(&b, " extra=");
    buf_i64(&b, extra);
    buf_text(&b, " tick=");
    buf_u64(&b, next_tick());
    buf_char(&b, '\n');
    if (b.len < sizeof(b.data)) {
        if (g_bytes + b.len > SSSV_DIAG_MAX_BYTES) {
            set_failure(SSSV_DIAG_ERR_LIMIT, "diag-limit-exceeded");
            return;
        }
        if (write_bytes(b.data, b.len) != 0) {
            return;
        }
        ++g_seq;
        ++g_records;
    } else {
        set_failure(SSSV_DIAG_ERR_LIMIT, "diag-limit-exceeded");
    }
}

void sssv_diag_note(const char* key, const char* value) {
    if (!g_initialized || g_failed) {
        return;
    }
    if (g_records >= SSSV_DIAG_MAX_RECORDS) {
        set_failure(SSSV_DIAG_ERR_LIMIT, "diag-limit-exceeded");
        return;
    }
    char k[SSSV_DIAG_NOTE_KEY_MAX + 1u];
    char v[SSSV_DIAG_NOTE_VALUE_MAX + 1u];
    sanitize_into(k, sizeof(k), key != NULL ? key : "KEY", SSSV_DIAG_NOTE_KEY_MAX);
    sanitize_into(v, sizeof(v), value != NULL ? value : "", SSSV_DIAG_NOTE_VALUE_MAX);
    if (k[0] == '\0') {
        sanitize_into(k, sizeof(k), "KEY", SSSV_DIAG_NOTE_KEY_MAX);
    }
    Buf b;
    b.len = 0;
    buf_char(&b, '#');
    buf_u64(&b, g_seq);
    buf_text(&b, " NOTE ");
    buf_text(&b, k);
    buf_char(&b, '=');
    buf_text(&b, v);
    buf_text(&b, " tick=");
    buf_u64(&b, next_tick());
    buf_char(&b, '\n');
    if (b.len < sizeof(b.data)) {
        if (g_bytes + b.len > SSSV_DIAG_MAX_BYTES) {
            set_failure(SSSV_DIAG_ERR_LIMIT, "diag-limit-exceeded");
            return;
        }
        if (write_bytes(b.data, b.len) != 0) {
            return;
        }
        ++g_seq;
        ++g_records;
    } else {
        set_failure(SSSV_DIAG_ERR_LIMIT, "diag-limit-exceeded");
    }
}

void sssv_diag_note_int(const char* key, int64_t value) {
    if (!g_initialized || g_failed) {
        return;
    }
    if (g_records >= SSSV_DIAG_MAX_RECORDS) {
        set_failure(SSSV_DIAG_ERR_LIMIT, "diag-limit-exceeded");
        return;
    }
    char k[SSSV_DIAG_NOTE_KEY_MAX + 1u];
    sanitize_into(k, sizeof(k), key != NULL ? key : "KEY", SSSV_DIAG_NOTE_KEY_MAX);
    if (k[0] == '\0') {
        sanitize_into(k, sizeof(k), "KEY", SSSV_DIAG_NOTE_KEY_MAX);
    }
    Buf b;
    b.len = 0;
    buf_char(&b, '#');
    buf_u64(&b, g_seq);
    buf_text(&b, " NOTE ");
    buf_text(&b, k);
    buf_char(&b, '=');
    buf_i64(&b, value);
    buf_text(&b, " tick=");
    buf_u64(&b, next_tick());
    buf_char(&b, '\n');
    if (b.len < sizeof(b.data)) {
        if (g_bytes + b.len > SSSV_DIAG_MAX_BYTES) {
            set_failure(SSSV_DIAG_ERR_LIMIT, "diag-limit-exceeded");
            return;
        }
        if (write_bytes(b.data, b.len) != 0) {
            return;
        }
        ++g_seq;
        ++g_records;
    } else {
        set_failure(SSSV_DIAG_ERR_LIMIT, "diag-limit-exceeded");
    }
}

int sssv_diag_run_id_valid(const char* run_id) {
    return valid_run_id(run_id);
}

int sssv_diag_parse_run_id(int argc, char** argv, char* out, size_t capacity) {
    if (argc <= 0 || argv == NULL || out == NULL || capacity == 0u) {
        return 0;
    }
    int found = 0;
    for (int i = 0; i < argc; ++i) {
        const char* arg = argv[i];
        if (arg == NULL) {
            continue;
        }
        const char* prefix = "--run-id=";
        size_t j = 0;
        while (prefix[j] != '\0' && arg[j] == prefix[j]) {
            ++j;
        }
        if (prefix[j] != '\0') {
            continue;
        }
        const char* value = arg + j;
        if (found || !sssv_diag_run_id_valid(value)) {
            out[0] = '\0';
            return 0;
        }
        const size_t len = strlen_local(value);
        if (len + 1u > capacity) {
            out[0] = '\0';
            return 0;
        }
        for (size_t k = 0; k < len; ++k) {
            out[k] = value[k];
        }
        out[len] = '\0';
        found = 1;
    }
    return found;
}

const char* sssv_diag_checkpoint_name(SssvDiagCheckpoint point) {
    if (!sssv_diag_checkpoint_is_valid(point)) {
        return "UNKNOWN";
    }
    return kCheckpointNames[(int)point];
}

int sssv_diag_checkpoint_is_valid(SssvDiagCheckpoint point) {
    const int v = (int)point;
    return v >= 0 && v < (int)SSSV_DIAG_COUNT;
}
