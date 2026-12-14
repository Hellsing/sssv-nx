/*
 * Early boot-stage diagnostic trace (M04A N08). Portable C17, no stdio/heap.
 */

#include "boot_diag.h"

#define BOOT_LOCAL_ERR_PENDING_LIMIT 0xE0000003u

static const char* const kEventNames[SSSV_BOOT_EVENT_COUNT] = {
    "APPINIT_ENTER",
    "SM_INIT_ENTER",
    "SM_INIT_RETURN",
    "HOSVERSION_DISCOVERY_ENTER",
    "HOSVERSION_DISCOVERY_RETURN",
    "HOSVERSION_DISCOVERY_SKIPPED",
    "EARLY_FS_INIT_ENTER",
    "EARLY_FS_INIT_RETURN",
    "EARLY_FS_REF_RELEASE_ENTER",
    "EARLY_FS_REF_RELEASE_RETURN",
    "BOOT_SINK_OPEN_RETURN",
    "EARLY_TRACE_READY",
    "APPLET_INIT_ENTER",
    "APPLET_INIT_RETURN",
    "HID_INIT_ENTER",
    "HID_INIT_RETURN",
    "HID_INIT_SKIPPED",
    "TIME_INIT_ENTER",
    "TIME_INIT_RETURN",
    "LIBNX_TIME_INIT_ENTER",
    "LIBNX_TIME_INIT_RETURN",
    "NORMAL_FS_INIT_ENTER",
    "NORMAL_FS_INIT_RETURN",
    "NORMAL_FS_INIT_ALREADY_OWNED",
    "SD_MOUNT_ENTER",
    "SD_MOUNT_RETURN",
    "CWD_INIT_ENTER",
    "CWD_INIT_RETURN",
    "DEFAULT_WINDOW_ENTER",
    "DEFAULT_WINDOW_RETURN",
    "DEFAULT_WINDOW_SKIPPED",
    "USER_APP_INIT_ENTER",
    "USER_APP_INIT_RETURN",
    "USER_APP_INIT_SKIPPED",
    "APPINIT_RETURN",
    "APPINIT_ABORT",
    "MAIN_ENTER",
    "USER_APP_EXIT_ENTER",
    "DIAG_FS_OPEN_ENTER",
    "DIAG_FS_OPEN_RETURN",
    "DIAG_FILE_DELETE_ENTER",
    "DIAG_FILE_DELETE_RETURN",
    "DIAG_FILE_CREATE_ENTER",
    "DIAG_FILE_CREATE_RETURN",
    "DIAG_FILE_OPEN_ENTER",
    "DIAG_FILE_OPEN_RETURN",
    "DIAG_HEADER_WRITE_ENTER",
    "DIAG_HEADER_WRITE_RETURN",
    "DIAG_RECORD_WRITE_ENTER",
    "DIAG_RECORD_WRITE_RETURN",
    "DIAG_FLUSH_ENTER",
    "DIAG_FLUSH_RETURN",
    "DIAG_BACKEND_READY",
    "DIAG_BACKEND_FAILED",
    "DIAG_STICKY_FAILURE",
};

typedef struct PendingEvent {
    SssvBootEvent event;
    int64_t value;
    int64_t extra;
    uint64_t tick;
    uint32_t seq;
} PendingEvent;

static int g_initialized;
static int g_closed;
static int g_ready;
static int g_attached;
static int g_pending_limit_hit;
static int g_attempts;
static char g_path[128];
static char g_build[SSSV_BOOT_DIAG_ID_MAX + 1u];
static char g_run[SSSV_BOOT_DIAG_ID_MAX + 1u];
static uint64_t (*g_tick)(void*);
static void* g_tick_user;
static SssvBootSink g_sink;
static PendingEvent g_pending[SSSV_BOOT_DIAG_MAX_PENDING];
static uint32_t g_pending_count;
static uint32_t g_next_seq;
static uint32_t g_records_accepted;
static uint32_t g_records_written;
static size_t g_bytes_written;
static int64_t g_sticky_error;
static int64_t g_last_error;
static int64_t g_fatal_error;
static const char* g_failure_reason = "none";

static int str_equal(const char* a, const char* b) {
    if (a == NULL || b == NULL) {
        return 0;
    }
    while (*a != '\0' && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

static size_t strlen_local(const char* s) {
    size_t n = 0;
    if (s != NULL) {
        while (s[n] != '\0') {
            ++n;
        }
    }
    return n;
}

static int is_id_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
}

static int valid_build_id(const char* s) {
    if (s == NULL) {
        return 0;
    }
    const size_t len = strlen_local(s);
    if (len == 0u || len > SSSV_BOOT_DIAG_ID_MAX) {
        return 0;
    }
    for (size_t i = 0; i < len; ++i) {
        if (!is_id_char(s[i])) {
            return 0;
        }
    }
    return 1;
}

static int valid_run_id(const char* s) {
    if (s == NULL) {
        return 0;
    }
    const size_t len = strlen_local(s);
    if (len == 0u || len > SSSV_BOOT_DIAG_ID_MAX) {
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

typedef struct Buf {
    char data[SSSV_BOOT_DIAG_LINE_MAX];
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
        buf_u64(b, (uint64_t)(-(v + 1)) + 1u);
    } else {
        buf_u64(b, (uint64_t)v);
    }
}

static int append_bounded(char* dst, size_t capacity, size_t* pos, const char* src) {
    if (src == NULL) {
        return 1;
    }
    int complete = 1;
    for (size_t i = 0; src[i] != '\0'; ++i) {
        if (*pos + 1u >= capacity) {
            complete = 0;
            break;
        }
        dst[(*pos)++] = src[i];
    }
    dst[*pos] = '\0';
    return complete;
}

static size_t format_line(char* out, size_t capacity, uint32_t seq,
                          SssvBootEvent event, int64_t value, int64_t extra,
                          uint64_t tick, int buffered) {
    Buf b;
    b.len = 0;
    buf_char(&b, '#');
    buf_u64(&b, seq);
    buf_char(&b, ' ');
    buf_text(&b, sssv_boot_diag_event_name(event));
    buf_text(&b, " value=");
    buf_i64(&b, value);
    buf_text(&b, " extra=");
    buf_i64(&b, extra);
    buf_text(&b, " tick=");
    buf_u64(&b, tick);
    if (buffered) {
        buf_text(&b, " buffered=1");
    }
    buf_char(&b, '\n');
    if (b.len == 0u || b.len >= sizeof(b.data) || b.len >= capacity) {
        return 0u;
    }
    for (size_t i = 0; i < b.len; ++i) {
        out[i] = b.data[i];
    }
    out[b.len] = '\0';
    return b.len;
}

static void mark_sticky(int64_t rc, const char* reason) {
    if (g_sticky_error == 0 && rc != 0) {
        g_sticky_error = rc;
    }
    if (g_last_error == 0 || rc != 0) {
        g_last_error = rc;
    }
    if (reason != NULL) {
        g_failure_reason = reason;
    }
}

static void mark_fatal(int64_t rc, const char* reason) {
    if (g_fatal_error == 0) {
        g_fatal_error = rc != 0 ? rc : BOOT_LOCAL_ERR_PENDING_LIMIT;
    }
    mark_sticky(g_fatal_error, reason);
}

static uint64_t current_tick(void) {
    if (g_tick != NULL) {
        return g_tick(g_tick_user);
    }
    return 0u;
}

static int64_t write_raw(const char* bytes, size_t length) {
    if (!g_attached || g_sink.write == NULL) {
        return SSSV_BOOT_LOCAL_STATE;
    }
    int64_t rc = g_sink.write(g_sink.user, bytes, length);
    if (rc != 0) {
        mark_fatal(rc, "write-failed");
    }
    return rc;
}

static int64_t queue_or_write(SssvBootEvent event, int64_t value, int64_t extra,
                              int force_buffered) {
    if (!g_initialized || !sssv_boot_diag_event_valid(event) || g_closed ||
        g_fatal_error != 0) {
        return -1;
    }
    if (g_records_accepted >= SSSV_BOOT_DIAG_MAX_RECORDS) {
        mark_fatal(BOOT_LOCAL_ERR_PENDING_LIMIT, "limit-exceeded");
        return -1;
    }
    const uint64_t tick = current_tick();
    if (!g_ready || force_buffered) {
        if (g_pending_count >= SSSV_BOOT_DIAG_MAX_PENDING) {
            g_pending_limit_hit = 1;
            mark_sticky(BOOT_LOCAL_ERR_PENDING_LIMIT, "pending-limit-exceeded");
            return -1;
        }
        PendingEvent* e = &g_pending[g_pending_count++];
        e->event = event;
        e->value = value;
        e->extra = extra;
        e->tick = tick;
        e->seq = g_next_seq++;
        ++g_records_accepted;
        return 0;
    }
    char line[SSSV_BOOT_DIAG_LINE_MAX];
    const size_t len = format_line(line, sizeof(line), g_next_seq, event,
                                   value, extra, tick, 0);
    if (len == 0u) {
        mark_fatal(BOOT_LOCAL_ERR_PENDING_LIMIT, "line-limit-exceeded");
        return -1;
    }
    if (g_bytes_written + len > SSSV_BOOT_DIAG_MAX_BYTES) {
        mark_fatal(BOOT_LOCAL_ERR_PENDING_LIMIT, "byte-limit-exceeded");
        return -1;
    }
    if (write_raw(line, len) != 0) {
        return -1;
    }
    g_bytes_written += len;
    ++g_next_seq;
    ++g_records_accepted;
    ++g_records_written;
    return 0;
}

int sssv_boot_diag_init(const SssvBootInfo* info) {
    sssv_boot_diag_shutdown();
    g_initialized = 1;
    g_failure_reason = "none";
    if (info == NULL || info->path == NULL ||
        !str_equal(info->path, SSSV_BOOT_DIAG_PATH) ||
        !valid_build_id(info->build_id)) {
        mark_fatal(SSSV_BOOT_LOCAL_INVALID, "invalid-config");
        g_closed = 1;
        return -1;
    }
    const size_t path_len = strlen_local(info->path);
    if (path_len >= sizeof(g_path)) {
        mark_fatal(SSSV_BOOT_LOCAL_INVALID, "invalid-config");
        g_closed = 1;
        return -1;
    }
    for (size_t i = 0; i <= path_len; ++i) {
        g_path[i] = info->path[i];
    }
    const size_t build_len = strlen_local(info->build_id);
    for (size_t i = 0; i <= build_len; ++i) {
        g_build[i] = info->build_id[i];
    }
    const char* run = (info->run_id != NULL && valid_run_id(info->run_id))
                          ? info->run_id
                          : "unset";
    const size_t run_len = strlen_local(run);
    for (size_t i = 0; i <= run_len; ++i) {
        g_run[i] = run[i];
    }
    g_tick = info->tick;
    g_tick_user = info->tick_user;
    return 0;
}

int64_t sssv_boot_diag_attach(const SssvBootSink* sink, int late) {
    if (!g_initialized || g_closed || sink == NULL || sink->open == NULL ||
        sink->write == NULL) {
        return SSSV_BOOT_LOCAL_INVALID;
    }
    if (g_ready) {
        return 0;
    }
    if (g_fatal_error != 0) {
        return g_fatal_error;
    }
    if (g_attempts >= SSSV_BOOT_DIAG_MAX_ATTEMPTS) {
        return g_last_error != 0 ? g_last_error : SSSV_BOOT_LOCAL_STATE;
    }
    ++g_attempts;
    int64_t rc = sink->open(sink->user, g_path, 1);
    if (rc != 0) {
        mark_sticky(rc, "sink-open-failed");
        (void)queue_or_write(SSSV_BOOT_SINK_OPEN_RETURN, rc, late ? 1 : 0, 1);
        return rc;
    }

    g_sink = *sink;
    g_attached = 1;

    char header[SSSV_BOOT_DIAG_HEADER_MAX];
    size_t pos = 0;
    header[0] = '\0';
    int header_ok = 1;
    header_ok &= append_bounded(header, sizeof(header), &pos, "SSSV-BOOT-DIAG v1\nBUILD=");
    header_ok &= append_bounded(header, sizeof(header), &pos, g_build);
    header_ok &= append_bounded(header, sizeof(header), &pos, "\nRUN=");
    header_ok &= append_bounded(header, sizeof(header), &pos, g_run);
    header_ok &= append_bounded(header, sizeof(header), &pos, "\nPATH=");
    header_ok &= append_bounded(header, sizeof(header), &pos, g_path);
    header_ok &= append_bounded(header, sizeof(header), &pos, "\n");
    if (!header_ok || pos == 0u || pos >= sizeof(header)) {
        mark_fatal(SSSV_BOOT_LOCAL_INVALID, "header-limit-exceeded");
        if (g_sink.close != NULL) g_sink.close(sink->user);
        g_attached = 0;
        g_ready = 0;
        return g_fatal_error;
    }
    rc = g_sink.write(g_sink.user, header, pos);
    if (rc != 0) {
        mark_fatal(rc, "header-write-failed");
        if (g_sink.close != NULL) g_sink.close(sink->user);
        g_attached = 0;
        g_ready = 0;
        return rc;
    }
    g_bytes_written = pos;
    g_ready = 1;

    /* Flush pre-sink events in order, explicitly marked as retrospective. */
    uint32_t flushed = 0;
    for (uint32_t i = 0; i < g_pending_count; ++i) {
        PendingEvent* e = &g_pending[i];
        char line[SSSV_BOOT_DIAG_LINE_MAX];
        const size_t len = format_line(line, sizeof(line), e->seq, e->event,
                                       e->value, e->extra, e->tick, 1);
        if (len == 0u) {
            mark_fatal(BOOT_LOCAL_ERR_PENDING_LIMIT, "line-limit-exceeded");
            break;
        }
        if (g_bytes_written + len > SSSV_BOOT_DIAG_MAX_BYTES) {
            mark_fatal(BOOT_LOCAL_ERR_PENDING_LIMIT, "byte-limit-exceeded");
            break;
        }
        int64_t wrc = g_sink.write(g_sink.user, line, len);
        if (wrc != 0) {
            mark_fatal(wrc, "write-failed");
            break;
        }
        g_bytes_written += len;
        ++g_records_written;
        ++flushed;
    }
    if (flushed == g_pending_count) {
        g_pending_count = 0;
    } else if (flushed > 0) {
        for (uint32_t i = flushed; i < g_pending_count; ++i) {
            g_pending[i - flushed] = g_pending[i];
        }
        g_pending_count -= flushed;
    }

    if (g_fatal_error != 0) {
        if (g_sink.close != NULL) g_sink.close(g_sink.user);
        g_attached = 0;
        g_ready = 0;
        return g_fatal_error;
    }
    if (g_pending_limit_hit) {
        (void)queue_or_write(SSSV_BOOT_DIAG_STICKY_FAILURE,
                             g_sticky_error, 0, 0);
    }
    (void)queue_or_write(SSSV_BOOT_SINK_OPEN_RETURN, 0, late ? 1 : 0, 0);
    (void)queue_or_write(SSSV_BOOT_EARLY_TRACE_READY, 0, late ? 1 : 0, 0);
    return 0;
}

void sssv_boot_diag_record(SssvBootEvent event, int64_t value, int64_t extra) {
    (void)queue_or_write(event, value, extra, 0);
}

int sssv_boot_diag_ready(void) {
    return g_ready ? 1 : 0;
}

int sssv_boot_diag_attached(void) {
    return g_attached ? 1 : 0;
}

int sssv_boot_diag_failed(void) {
    if (g_fatal_error != 0 || g_pending_limit_hit) {
        return 1;
    }
    return (!g_ready && g_sticky_error != 0) ? 1 : 0;
}

int sssv_boot_diag_attempts(void) {
    return g_attempts;
}

int sssv_boot_diag_pending_count(void) {
    return (int)g_pending_count;
}

uint32_t sssv_boot_diag_records_written(void) {
    return g_records_written;
}

size_t sssv_boot_diag_bytes_written(void) {
    return g_bytes_written;
}

int64_t sssv_boot_diag_last_error(void) {
    return g_last_error;
}

const char* sssv_boot_diag_status_reason(void) {
    if (g_fatal_error != 0) {
        return g_failure_reason != NULL ? g_failure_reason : "failed";
    }
    if (g_pending_limit_hit) {
        return "pending-limit-exceeded";
    }
    if (g_closed) {
        return "closed";
    }
    if (!g_ready) {
        if (g_sticky_error != 0) {
            return g_failure_reason != NULL ? g_failure_reason : "sink-open-failed";
        }
        return "uninitialized";
    }
    if (g_sticky_error != 0) {
        return "ok-after-retry";
    }
    return "ok";
}

void sssv_boot_diag_close(void) {
    if (g_attached) {
        if (g_sink.close != NULL) {
            g_sink.close(g_sink.user);
        }
        g_attached = 0;
    }
    g_ready = 0;
    g_closed = 1;
}

void sssv_boot_diag_shutdown(void) {
    if (g_attached) {
        if (g_sink.close != NULL) {
            g_sink.close(g_sink.user);
        }
    }
    g_initialized = 0;
    g_closed = 0;
    g_ready = 0;
    g_attached = 0;
    g_pending_limit_hit = 0;
    g_attempts = 0;
    g_path[0] = '\0';
    g_build[0] = '\0';
    g_run[0] = '\0';
    g_tick = NULL;
    g_tick_user = NULL;
    for (size_t i = 0; i < sizeof(g_sink); ++i) {
        ((unsigned char*)&g_sink)[i] = 0;
    }
    g_pending_count = 0;
    g_next_seq = 0;
    g_records_accepted = 0;
    g_records_written = 0;
    g_bytes_written = 0;
    g_sticky_error = 0;
    g_last_error = 0;
    g_fatal_error = 0;
    g_failure_reason = "none";
}

const char* sssv_boot_diag_event_name(SssvBootEvent event) {
    if (!sssv_boot_diag_event_valid(event)) {
        return "UNKNOWN";
    }
    return kEventNames[(int)event];
}

int sssv_boot_diag_event_valid(SssvBootEvent event) {
    const int v = (int)event;
    return v >= 0 && v < (int)SSSV_BOOT_EVENT_COUNT;
}
