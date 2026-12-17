/*
 * Diagnostic-only lock-free progress snapshots (M04A N08).
 *
 * One seqlock-protected slot per owning thread.  Every field in a slot is an
 * atomic so concurrent reads are defined; the odd/even sequence brackets a
 * coherent multi-field publication.  No mutexes, heap allocation or I/O occur
 * on any publish path.  Only the dedicated observer thread writes its own
 * file through an injected SssvSnapSink (the Switch backend binds a private
 * SssvDiagStore); it never touches startup_diag or stdout.
 */

#include "native_snapshot.h"

#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <thread>

extern "C" {
uint64_t sssv_snapshot_tick_ns(void);
void sssv_snapshot_sleep_ms(uint32_t ms);
}

namespace {

constexpr int kOwnerCount = SSSV_SNAP_OWNER_COUNT;
constexpr int kValueCount = 16;
constexpr size_t kLineMax = 8192;

struct Slot {
    std::atomic<uint64_t> seq{0};
    std::atomic<uint32_t> seen{0};
    std::atomic<uint32_t> stage{0};
    std::atomic<uint32_t> phase{0};
    std::atomic<uint64_t> tick_ns{0};
    std::atomic<uint64_t> enter_ns{0};
    std::atomic<uint64_t> return_ns{0};
    std::atomic<uint32_t> last_return_stage{0};
    std::atomic<uint64_t> last_return_ns{0};
    std::atomic<uint64_t> slot_generation{0};
    std::atomic<uint64_t> loop_count{0};
    std::atomic<uint64_t> job_sequence{0};
    std::atomic<int64_t> value[kValueCount];
};

Slot g_slots[kOwnerCount];
std::atomic<uint64_t> g_generation{0};
std::atomic<uint64_t> g_presented{0};
std::atomic<uint64_t> g_sched_done{0};
std::atomic<uint64_t> g_sched_fail{0};
std::atomic<uint64_t> g_guest_frame_current{0};
std::atomic<uint64_t> g_metrics[SSSV_SNAP_METRIC_COUNT]{};
std::atomic<int> g_observer_stop{0};

struct OwnerView {
    bool seen;
    bool readable;
    uint32_t stage;
    uint32_t phase;
    uint64_t tick_ns;
    uint64_t enter_ns;
    uint64_t return_ns;
    uint32_t last_return_stage;
    uint64_t last_return_ns;
    uint64_t slot_generation;
    uint64_t loop_count;
    uint64_t job_sequence;
    int64_t value[kValueCount];
};

struct Capture {
    uint64_t generation;
    uint64_t presented;
    uint64_t sched_done;
    uint64_t sched_fail;
    uint64_t metric[SSSV_SNAP_METRIC_COUNT];
    OwnerView owner[kOwnerCount];
};

struct LineBuilder {
    char* data;
    size_t capacity;
    size_t len;
    bool truncated;

    void appendf(const char* fmt, ...) {
        if (len >= capacity) {
            truncated = true;
            return;
        }
        va_list args;
        va_start(args, fmt);
        const int n = std::vsnprintf(data + len, capacity - len, fmt, args);
        va_end(args);
        if (n <= 0) {
            truncated = true;
            return;
        }
        const size_t add = static_cast<size_t>(n);
        if (add >= capacity - len) {
            len = capacity - 1;
            data[len] = '\0';
            truncated = true;
        } else {
            len += add;
        }
    }
};

void sanitize_into(char* out, size_t capacity, const char* in, size_t max_len) {
    if (out == nullptr || capacity == 0) {
        return;
    }
    if (max_len >= capacity) {
        max_len = capacity - 1;
    }
    size_t n = 0;
    if (in != nullptr) {
        for (size_t i = 0; in[i] != '\0' && n < max_len; ++i) {
            const unsigned char c = static_cast<unsigned char>(in[i]);
            out[n++] = (c >= 0x20 && c <= 0x7E && c != '=') ? static_cast<char>(c) : '_';
        }
    }
    out[n] = '\0';
}

const char* phase_name(uint32_t phase) {
    switch (phase) {
        case SSSV_SNAP_PHASE_ENTER:
            return "enter";
        case SSSV_SNAP_PHASE_RETURN:
            return "return";
        case SSSV_SNAP_PHASE_POINT:
            return "point";
        default:
            return "unknown";
    }
}

bool read_slot(const Slot& slot, OwnerView* out) {
    std::memset(out, 0, sizeof(*out));
    out->seen = false;
    out->readable = false;
    for (int attempt = 0; attempt < 4096; ++attempt) {
        if ((attempt & 63) == 63) {
            std::this_thread::yield();
        }
        const uint64_t seq1 = slot.seq.load(std::memory_order_acquire);
        if ((seq1 & 1u) != 0) {
            continue;
        }
        const uint32_t seen = slot.seen.load(std::memory_order_relaxed);
        const uint32_t stage = slot.stage.load(std::memory_order_relaxed);
        const uint32_t phase = slot.phase.load(std::memory_order_relaxed);
        const uint64_t tick = slot.tick_ns.load(std::memory_order_relaxed);
        const uint64_t enter = slot.enter_ns.load(std::memory_order_relaxed);
        const uint64_t ret = slot.return_ns.load(std::memory_order_relaxed);
        const uint32_t last_return_stage =
            slot.last_return_stage.load(std::memory_order_relaxed);
        const uint64_t last_return_ns =
            slot.last_return_ns.load(std::memory_order_relaxed);
        const uint64_t sgen = slot.slot_generation.load(std::memory_order_relaxed);
        const uint64_t loop = slot.loop_count.load(std::memory_order_relaxed);
        const uint64_t job = slot.job_sequence.load(std::memory_order_relaxed);
        int64_t vals[kValueCount];
        for (int i = 0; i < kValueCount; ++i) {
            vals[i] = slot.value[i].load(std::memory_order_relaxed);
        }
        std::atomic_thread_fence(std::memory_order_acquire);
        const uint64_t seq2 = slot.seq.load(std::memory_order_acquire);
        if (seq1 != seq2) {
            continue;
        }
        out->seen = seen != 0;
        out->readable = true;
        out->stage = stage;
        out->phase = phase;
        out->tick_ns = tick;
        out->enter_ns = enter;
        out->return_ns = ret;
        out->last_return_stage = last_return_stage;
        out->last_return_ns = last_return_ns;
        out->slot_generation = sgen;
        out->loop_count = loop;
        out->job_sequence = job;
        for (int i = 0; i < kValueCount; ++i) {
            out->value[i] = vals[i];
        }
        return true;
    }
    /* Extremely unlikely writer race; publish a coherent snapshot only when
       possible.  A torn read is never dereferenced and never blocks. */
    return false;
}

Capture capture_all(uint64_t now) {
    (void)now;
    Capture cap;
    std::memset(&cap, 0, sizeof(cap));
    for (int i = 0; i < kOwnerCount; ++i) {
        read_slot(g_slots[i], &cap.owner[i]);
    }
    cap.generation = g_generation.load(std::memory_order_acquire);
    cap.presented = g_presented.load(std::memory_order_acquire);
    cap.sched_done = g_sched_done.load(std::memory_order_acquire);
    cap.sched_fail = g_sched_fail.load(std::memory_order_acquire);
    for (int i = 0; i < SSSV_SNAP_METRIC_COUNT; ++i) {
        cap.metric[i] = g_metrics[i].load(std::memory_order_relaxed);
    }
    return cap;
}

uint64_t age_ms(uint64_t now_ns, uint64_t then_ns) {
    if (then_ns == 0 || now_ns < then_ns) {
        return 0;
    }
    return (now_ns - then_ns) / 1000000ULL;
}

void format_snapshot_line(LineBuilder* out, const Capture* cap, uint64_t now_ns,
                          uint64_t hold_ns, bool stalled, bool stopped) {
    out->appendf("SNAP tick=%llu gen=%llu pres=%llu sched_ok=%llu sched_fail=%llu "
                 "hold_ms=%llu stalled=%d stopped=%d",
                 static_cast<unsigned long long>(now_ns),
                 static_cast<unsigned long long>(cap->generation),
                 static_cast<unsigned long long>(cap->presented),
                 static_cast<unsigned long long>(cap->sched_done),
                 static_cast<unsigned long long>(cap->sched_fail),
                 static_cast<unsigned long long>(hold_ns / 1000000ULL),
                 stalled ? 1 : 0, stopped ? 1 : 0);
    for (int i = 0; i < kOwnerCount; ++i) {
        const OwnerView& o = cap->owner[i];
        out->appendf(" | %s=", sssv_snap_owner_name(static_cast<uint32_t>(i)));
        if (!o.readable) {
            /* Writer tore through all read attempts; never pretend unseen. */
            out->appendf("torn");
            continue;
        }
        if (!o.seen) {
            out->appendf("never");
            continue;
        }
        out->appendf("%s/%s@%llu enter=%llu ret=%llu age_ms=%llu pgen=%llu loop=%llu job=%llu",
                     sssv_snap_stage_name(o.stage), phase_name(o.phase),
                     static_cast<unsigned long long>(o.tick_ns),
                     static_cast<unsigned long long>(o.enter_ns),
                     static_cast<unsigned long long>(o.return_ns),
                     static_cast<unsigned long long>(age_ms(now_ns, o.tick_ns)),
                     static_cast<unsigned long long>(o.slot_generation),
                     static_cast<unsigned long long>(o.loop_count),
                     static_cast<unsigned long long>(o.job_sequence));
        if (o.last_return_stage != 0u) {
            out->appendf(" lr=%s@%llu",
                         sssv_snap_stage_name(o.last_return_stage),
                         static_cast<unsigned long long>(o.last_return_ns));
        }
        int last = -1;
        for (int v = 0; v < kValueCount; ++v) {
            if (o.value[v] != 0) {
                last = v;
            }
        }
        if (i == SSSV_SNAP_OWNER_GUEST_FRAME || i == SSSV_SNAP_OWNER_GUEST_CTRL) {
            last = 12;
        }
        if (last >= 0) {
            out->appendf(" v=");
            for (int v = 0; v <= last; ++v) {
                out->appendf("%s%lld", v == 0 ? "" : ",",
                             static_cast<long long>(o.value[v]));
            }
        }
    }
    out->appendf(" | m=acc:%llu,tr:%llu,ex:%llu,rj:%llu,dr:%llu,"
                 "xp:%llu,xw:%llu,xdl:%llu,xv:%llu,xt:%llu,xc:%llu,xtx:%llu,"
                 "ic:%llu,it:%llu,icu:%llu,icl:%llu,ifl:%llu,imp:%llu,"
                 "spg:%llu,sw:%llu,sc:%llu,scf:%llu,"
                 "dd:%llu,ds:%llu,dt:%llu,dtx:%llu,dfw:%llu,ddf:%llu,derr:%llu,"
                 "tds:%llu,tdi:%llu,tdb:%llu,"
                 "wo:%llu,oc:%llu,wx:%llu,wc:%llu,wq:%llu,we:%llu,wxe:%llu,wm:%llu,wcam:%llu,"
                 "wex:%lld,wez:%lld,wey:%lld",
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_GFX_ACCEPTED]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_GFX_TRANSLATED]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_GFX_EXECUTED]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_GFX_REJECTED]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_GFX_DROPPED]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_XFER_PACKETS]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_XFER_WORDS]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_XFER_DLS]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_XFER_VTX]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_XFER_TRI]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_XFER_CULL]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_XFER_TEXLOADS]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_INTERP_COMMANDS]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_INTERP_TRIS]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_INTERP_CULLED]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_INTERP_CLIP]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_INTERP_FLUSHES]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_INTERP_IMPORTS]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_INTERP_SHADER_PROGRAMS]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_SHADER_WAITS]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_SHADER_COMPILES]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_SHADER_COMPILE_FAIL]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_DEKO_DRAWS]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_DEKO_DRAW_SKIPPED]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_DEKO_TRIS]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_DEKO_TEXTURE_UPLOADS]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_DEKO_FLUSH_WAITS]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_DEKO_DEFERRED_FREES]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_DEKO_QUEUE_ERRORS]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_TRACE_DROP_SHADER]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_TRACE_DROP_INTERP]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_TRACE_DROP_BACKEND]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_WORLD_OPAQUE_WORDS]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_WORLD_OPAQUE_CAP]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_WORLD_XLU_WORDS]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_WORLD_XLU_CAP]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_WORLD_QUEUE]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_WORLD_OPAQUE_EMITTED]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_WORLD_XLU_EMITTED]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_WORLD_MASKS]),
                 static_cast<unsigned long long>(cap->metric[SSSV_SNAP_METRIC_WORLD_CAMERA]),
                 static_cast<long long>(cap->metric[SSSV_SNAP_METRIC_WORLD_EYE_X]),
                 static_cast<long long>(cap->metric[SSSV_SNAP_METRIC_WORLD_EYE_Z]),
                 static_cast<long long>(cap->metric[SSSV_SNAP_METRIC_WORLD_EYE_Y]));
    out->appendf("\n");
}

void reset_slot(Slot& slot) {
    slot.seq.store(0, std::memory_order_relaxed);
    slot.seen.store(0, std::memory_order_relaxed);
    slot.stage.store(0, std::memory_order_relaxed);
    slot.phase.store(0, std::memory_order_relaxed);
    slot.tick_ns.store(0, std::memory_order_relaxed);
    slot.enter_ns.store(0, std::memory_order_relaxed);
    slot.return_ns.store(0, std::memory_order_relaxed);
    slot.last_return_stage.store(0, std::memory_order_relaxed);
    slot.last_return_ns.store(0, std::memory_order_relaxed);
    slot.slot_generation.store(0, std::memory_order_relaxed);
    slot.loop_count.store(0, std::memory_order_relaxed);
    slot.job_sequence.store(0, std::memory_order_relaxed);
    for (int i = 0; i < kValueCount; ++i) {
        slot.value[i].store(0, std::memory_order_relaxed);
    }
}

/* Lock-free coherent status storage.  All fields are 32-bit atomics guarded by
   a single-writer seqlock; the observer thread (or its sink callbacks) is the
   only writer while the observer is live. */
static_assert(std::atomic<uint32_t>::is_always_lock_free,
              "snapshot status requires lock-free 32-bit atomics");

enum StatusField {
    SF_VERSION = 0,
    SF_STARTUP_STATE,
    SF_STARTUP_RC,
    SF_OBSERVER_ENTERED,
    SF_OBSERVER_DONE,
    SF_CORE_RC,
    SF_OPERATION,
    SF_FAILED_OPERATION,
    SF_OPEN_STATE,
    SF_HEADER_WRITTEN,
    SF_FIRST_RECORD_STATE,
    SF_RECORDS,
    SF_LIMIT_HIT,
    SF_FIRST_FAILURE_RC,
    SF_FIRST_FAILURE_OP,
    SF_LAST_FAILURE_RC,
    SF_LAST_FAILURE_OP,
    SF_FINAL_FLUSH_RC,
    SF_STORE_CLOSED,
    SF_SINK_CLOSE_CALLS,
    SF_COUNT
};

struct StatusStorage {
    std::atomic<uint32_t> seq;
    std::atomic<uint32_t> field[SF_COUNT];
    StatusStorage() : seq(0) {
        for (int i = 0; i < SF_COUNT; ++i) {
            field[i].store(0, std::memory_order_relaxed);
        }
    }
};

StatusStorage g_status;
uint32_t g_status_shadow[SF_COUNT];
std::atomic<uint32_t> g_status_join{SSSV_SNAP_JOIN_NONE};

void publish_status() {
    const uint32_t seq = g_status.seq.load(std::memory_order_relaxed);
    g_status.seq.store(seq + 1u, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    for (int i = 0; i < SF_COUNT; ++i) {
        g_status.field[i].store(g_status_shadow[i], std::memory_order_relaxed);
    }
    g_status.seq.store(seq + 2u, std::memory_order_release);
}

void reset_status_fields() {
    for (int i = 0; i < SF_COUNT; ++i) {
        g_status_shadow[i] = 0;
    }
    g_status_shadow[SF_VERSION] = 1u;
    g_status_join.store(SSSV_SNAP_JOIN_NONE, std::memory_order_release);
    publish_status();
}

SssvSnapStatus* status_struct_from_fields(const uint32_t* f, SssvSnapStatus* out) {
    out->version = f[SF_VERSION];
    out->startup_state = f[SF_STARTUP_STATE];
    out->startup_rc = static_cast<int32_t>(f[SF_STARTUP_RC]);
    out->observer_entered = f[SF_OBSERVER_ENTERED];
    out->observer_done = f[SF_OBSERVER_DONE];
    out->core_rc = static_cast<int32_t>(f[SF_CORE_RC]);
    out->operation = f[SF_OPERATION];
    out->failed_operation = f[SF_FAILED_OPERATION];
    out->open_state = f[SF_OPEN_STATE];
    out->header_written = f[SF_HEADER_WRITTEN];
    out->first_record_state = f[SF_FIRST_RECORD_STATE];
    out->records = f[SF_RECORDS];
    out->limit_hit = f[SF_LIMIT_HIT];
    out->first_failure_rc = f[SF_FIRST_FAILURE_RC];
    out->first_failure_op = f[SF_FIRST_FAILURE_OP];
    out->last_failure_rc = f[SF_LAST_FAILURE_RC];
    out->last_failure_op = f[SF_LAST_FAILURE_OP];
    out->final_flush_rc = f[SF_FINAL_FLUSH_RC];
    out->store_closed = f[SF_STORE_CLOSED];
    out->sink_close_calls = f[SF_SINK_CLOSE_CALLS];
    return out;
}

const char* startup_state_name(uint32_t state) {
    switch (state) {
        case SSSV_SNAP_STARTUP_IDLE: return "idle";
        case SSSV_SNAP_STARTUP_STARTING: return "starting";
        case SSSV_SNAP_STARTUP_STARTED: return "started";
        case SSSV_SNAP_STARTUP_FAILED: return "failed";
        default: return "unknown";
    }
}

const char* operation_name(uint32_t op) {
    switch (op) {
        case SSSV_SNAP_OPERATION_NONE: return "none";
        case SSSV_SNAP_OPERATION_CONFIG: return "config";
        case SSSV_SNAP_OPERATION_OPEN: return "open";
        case SSSV_SNAP_OPERATION_HEADER: return "header";
        case SSSV_SNAP_OPERATION_FIRST_RECORD: return "first_record";
        case SSSV_SNAP_OPERATION_LATER_RECORD: return "later_record";
        case SSSV_SNAP_OPERATION_FINAL_RECORD: return "final_record";
        case SSSV_SNAP_OPERATION_CLOSE: return "close";
        case SSSV_SNAP_OPERATION_DONE: return "done";
        default: return "unknown";
    }
}

const char* open_state_name(uint32_t state) {
    switch (state) {
        case SSSV_SNAP_OPEN_PENDING: return "pending";
        case SSSV_SNAP_OPEN_STORE: return "store";
        case SSSV_SNAP_OPEN_HEADER: return "header";
        case SSSV_SNAP_OPEN_FAILED_STORE: return "failed_store";
        case SSSV_SNAP_OPEN_FAILED_HEADER: return "failed_header";
        default: return "unknown";
    }
}

const char* first_record_name(uint32_t state) {
    switch (state) {
        case SSSV_SNAP_FIRST_RECORD_PENDING: return "pending";
        case SSSV_SNAP_FIRST_RECORD_OK: return "ok";
        case SSSV_SNAP_FIRST_RECORD_FAILED: return "failed";
        default: return "unknown";
    }
}

const char* join_name(uint32_t state) {
    switch (state) {
        case SSSV_SNAP_JOIN_NONE: return "none";
        case SSSV_SNAP_JOIN_COMPLETED: return "completed";
        case SSSV_SNAP_JOIN_TIMEOUT: return "timeout";
        case SSSV_SNAP_JOIN_ERROR: return "error";
        default: return "unknown";
    }
}

}  // namespace

extern "C" {

void sssv_snap_publish(SssvSnapOwner owner, uint32_t stage, uint32_t phase,
                       const SssvSnapValues* values) {
    if (static_cast<int>(owner) < 0 || static_cast<int>(owner) >= kOwnerCount) {
        return;
    }
    Slot& slot = g_slots[static_cast<int>(owner)];
    const uint64_t seq = slot.seq.load(std::memory_order_relaxed);
    slot.seq.store((seq & ~1ULL) + 1ULL, std::memory_order_relaxed);
    /* Release fence orders the odd sequence store before every field store on
       weakly ordered AArch64; the reader pairs it with an acquire load/fence. */
    std::atomic_thread_fence(std::memory_order_release);
    const uint64_t now = sssv_snapshot_tick_ns();
    const uint32_t previous_stage = slot.stage.load(std::memory_order_relaxed);
    const uint64_t previous_enter = slot.enter_ns.load(std::memory_order_relaxed);
    if (phase == SSSV_SNAP_PHASE_ENTER) {
        slot.enter_ns.store(now, std::memory_order_relaxed);
        slot.return_ns.store(0, std::memory_order_relaxed);
    } else if (phase == SSSV_SNAP_PHASE_RETURN) {
        if (previous_stage != stage || previous_enter == 0) {
            slot.enter_ns.store(now, std::memory_order_relaxed);
        }
        slot.return_ns.store(now, std::memory_order_relaxed);
        slot.last_return_stage.store(stage, std::memory_order_relaxed);
        slot.last_return_ns.store(now, std::memory_order_relaxed);
    } else {
        slot.enter_ns.store(now, std::memory_order_relaxed);
        slot.return_ns.store(0, std::memory_order_relaxed);
    }
    slot.tick_ns.store(now, std::memory_order_relaxed);
    slot.stage.store(stage, std::memory_order_relaxed);
    slot.phase.store(phase, std::memory_order_relaxed);
    if (values != nullptr) {
        slot.loop_count.store(values->loop_count, std::memory_order_relaxed);
        slot.job_sequence.store(values->job_sequence, std::memory_order_relaxed);
        for (int i = 0; i < kValueCount; ++i) {
            slot.value[i].store(values->v[i], std::memory_order_relaxed);
        }
    } else {
        /* A stage without values keeps loop/job but never shows scalars left
           over from an unrelated earlier stage. */
        for (int i = 0; i < kValueCount; ++i) {
            slot.value[i].store(0, std::memory_order_relaxed);
        }
    }
    const uint64_t generation =
        g_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
    slot.slot_generation.store(generation, std::memory_order_relaxed);
    slot.seen.store(1, std::memory_order_relaxed);
    slot.seq.store((seq & ~1ULL) + 2ULL, std::memory_order_release);
}

void sssv_snap_publish_job(SssvSnapOwner owner, uint32_t stage, uint32_t phase,
                           uint64_t job_sequence, int64_t v0, int64_t v1) {
    if (static_cast<int>(owner) < 0 || static_cast<int>(owner) >= kOwnerCount) {
        return;
    }
    SssvSnapValues values;
    std::memset(&values, 0, sizeof(values));
    values.loop_count =
        g_slots[static_cast<int>(owner)].loop_count.load(std::memory_order_relaxed);
    values.job_sequence = job_sequence;
    values.v[0] = v0;
    values.v[1] = v1;
    sssv_snap_publish(owner, stage, phase, &values);
}

void sssv_snap_note_presented(void) {
    g_presented.fetch_add(1, std::memory_order_acq_rel);
    g_generation.fetch_add(1, std::memory_order_acq_rel);
}

void sssv_snap_note_sched_done(int success) {
    if (success) {
        g_sched_done.fetch_add(1, std::memory_order_acq_rel);
    } else {
        g_sched_fail.fetch_add(1, std::memory_order_acq_rel);
    }
    g_generation.fetch_add(1, std::memory_order_acq_rel);
}

uint64_t sssv_snap_generation(void) {
    return g_generation.load(std::memory_order_acquire);
}

uint64_t sssv_snap_presented_count(void) {
    return g_presented.load(std::memory_order_acquire);
}

uint64_t sssv_snap_sched_done_count(void) {
    return g_sched_done.load(std::memory_order_acquire);
}

const char* sssv_snap_owner_name(uint32_t owner) {
    switch (owner) {
        case SSSV_SNAP_OWNER_MAIN: return "main";
        case SSSV_SNAP_OWNER_GFX_WORKER: return "gfxw";
        case SSSV_SNAP_OWNER_SCHED_RETRACE: return "retrace";
        case SSSV_SNAP_OWNER_SCHED_WORKER: return "schedw";
        case SSSV_SNAP_OWNER_GUEST_FRAME: return "guestf";
        case SSSV_SNAP_OWNER_GUEST_CTRL: return "guestc";
        case SSSV_SNAP_OWNER_LUS_SHADER: return "shaderw";
        default: return "unknown";
    }
}

const char* sssv_snap_stage_name(uint32_t stage) {
    switch (stage) {
        case SSSV_SNAP_STAGE_NONE: return "none";
        case SSSV_SNAP_STAGE_MAIN_LOOP_TOP: return "main.loop_top";
        case SSSV_SNAP_STAGE_GAME_RUN_FRAME: return "main.game_run_frame";
        case SSSV_SNAP_STAGE_GAME_RUN_FRAME_BODY: return "main.game_run_frame_body";
        case SSSV_SNAP_STAGE_PROGRESS_PRINT: return "main.progress_print";
        case SSSV_SNAP_STAGE_PROGRESS_FLUSH: return "main.progress_flush";
        case SSSV_SNAP_STAGE_MAIN_SLEEP: return "main.sleep";
        case SSSV_SNAP_STAGE_MAIN_STALL_CHECK: return "main.stall_check";
        case SSSV_SNAP_STAGE_GFX_PUMP_WAIT: return "gfx.pump_wait";
        case SSSV_SNAP_STAGE_GFX_PUMP_IDLE_EVENTS: return "gfx.pump_idle_events";
        case SSSV_SNAP_STAGE_GFX_PUMP_IDLE_INPUT: return "gfx.pump_idle_input";
        case SSSV_SNAP_STAGE_GFX_DEQUEUED: return "gfx.dequeued";
        case SSSV_SNAP_STAGE_GFX_RENDER: return "gfx.render";
        case SSSV_SNAP_STAGE_GFX_RENDER_EVENTS: return "gfx.render_events";
        case SSSV_SNAP_STAGE_GFX_RENDER_INPUT: return "gfx.render_input";
        case SSSV_SNAP_STAGE_GFX_JOB_FINISH: return "gfx.job_finish";
        case SSSV_SNAP_STAGE_GFX_PRESENT: return "gfx.present";
        case SSSV_SNAP_STAGE_GFX_TASK: return "gfx.task";
        case SSSV_SNAP_STAGE_GFX_IDLE_WAIT: return "gfx.idle_wait";
        case SSSV_SNAP_STAGE_GFX_TRANSLATE: return "gfx.translate";
        case SSSV_SNAP_STAGE_GFX_JOB_RUN: return "gfx.job_run";
        case SSSV_SNAP_STAGE_GFX_WORKER_RETURN: return "gfx.worker_return";
        case SSSV_SNAP_STAGE_DRAW_MOUSE_START: return "draw.mouse_start";
        case SSSV_SNAP_STAGE_DRAW_GUI_START: return "draw.gui_start";
        case SSSV_SNAP_STAGE_DRAW_INTERP_START: return "draw.interp_start";
        case SSSV_SNAP_STAGE_DRAW_INTERP_RUN: return "draw.interp_run";
        case SSSV_SNAP_STAGE_DRAW_GUI_END: return "draw.gui_end";
        case SSSV_SNAP_STAGE_DRAW_INTERP_END: return "draw.interp_end";
        case SSSV_SNAP_STAGE_JOB_WAIT_IDLE: return "bridge.job_wait_idle";
        case SSSV_SNAP_STAGE_JOB_WAIT_RESULT: return "bridge.job_wait_result";
        case SSSV_SNAP_STAGE_JOB_WAIT_OWNER: return "bridge.job_wait_owner";
        case SSSV_SNAP_STAGE_SCHED_RETRACE_SLEEP: return "sched.retrace_sleep";
        case SSSV_SNAP_STAGE_SCHED_RETRACE_LOOP: return "sched.retrace_loop";
        case SSSV_SNAP_STAGE_SCHED_WORKER_WAIT: return "sched.worker_wait";
        case SSSV_SNAP_STAGE_SCHED_WORKER_SUBMIT: return "sched.worker_submit";
        case SSSV_SNAP_STAGE_SCHED_WORKER_POST: return "sched.worker_post";
        case SSSV_SNAP_STAGE_GUEST_OVERLAY_FRAME: return "guest.overlay_frame";
        case SSSV_SNAP_STAGE_GUEST_INTRO_EXIT: return "guest.intro_exit";
        case SSSV_SNAP_STAGE_GUEST_CTRL_LOOP: return "guest.ctrl_loop";
        case SSSV_SNAP_STAGE_GUEST_OVERLAY_LOAD: return "guest.overlay_load";
        case SSSV_SNAP_STAGE_GFX_FB_SYNC: return "gfx.fb_sync";
        case SSSV_SNAP_STAGE_GUEST_FRAME_STAGE: return "guest.frame_stage";
        case SSSV_SNAP_STAGE_GUEST_SCRIPT: return "guest.script";
        case SSSV_SNAP_STAGE_GUEST_ENTITY: return "guest.entity";
        case SSSV_SNAP_STAGE_GUEST_COLLISION: return "guest.collision";
        case SSSV_SNAP_STAGE_GUEST_PARTICLE: return "guest.particle";
        case SSSV_SNAP_STAGE_GUEST_PROGRESS: return "guest.progress";
        case SSSV_SNAP_STAGE_GUEST_SYNC: return "guest.sync";
        case SSSV_SNAP_STAGE_GUEST_THREAD7_SYNC: return "guest.thread7_sync";
        case SSSV_SNAP_STAGE_GUEST_WORLD: return "guest.world";
        case SSSV_SNAP_STAGE_GUEST_GAMEPLAY: return "guest.gameplay";
        case SSSV_SNAP_STAGE_LUS_INTERP_STARTFRAME: return "lus.interp_startframe";
        case SSSV_SNAP_STAGE_LUS_INTERP_RUN: return "lus.interp_run";
        case SSSV_SNAP_STAGE_LUS_INTERP_ENDFRAME: return "lus.interp_endframe";
        case SSSV_SNAP_STAGE_LUS_INTERP_COMMAND: return "lus.interp_command";
        case SSSV_SNAP_STAGE_LUS_INTERP_TEXTURE_IMPORT: return "lus.interp_texture_import";
        case SSSV_SNAP_STAGE_LUS_DEKO_STARTFRAME: return "lus.deko_startframe";
        case SSSV_SNAP_STAGE_LUS_DEKO_FENCE_WAIT: return "lus.deko_fence_wait";
        case SSSV_SNAP_STAGE_LUS_DEKO_ACQUIRE: return "lus.deko_acquire";
        case SSSV_SNAP_STAGE_LUS_DEKO_ENDFRAME: return "lus.deko_endframe";
        case SSSV_SNAP_STAGE_LUS_DEKO_SUBMIT: return "lus.deko_submit";
        case SSSV_SNAP_STAGE_LUS_DEKO_PRESENT: return "lus.deko_present";
        case SSSV_SNAP_STAGE_LUS_DEKO_SIGNAL: return "lus.deko_signal";
        case SSSV_SNAP_STAGE_LUS_DEKO_FLUSH: return "lus.deko_flush";
        case SSSV_SNAP_STAGE_LUS_DEKO_FLUSH_WAIT: return "lus.deko_flush_wait";
        case SSSV_SNAP_STAGE_LUS_DEKO_DRAW: return "lus.deko_draw";
        case SSSV_SNAP_STAGE_LUS_DEKO_CHECK_QUEUE: return "lus.deko_check_queue";
        case SSSV_SNAP_STAGE_LUS_DEKO_READBACK_WAIT: return "lus.deko_readback_wait";
        case SSSV_SNAP_STAGE_LUS_DEKO_TEX_WRITE_WAIT: return "lus.deko_tex_write_wait";
        case SSSV_SNAP_STAGE_LUS_DEKO_SCREENSHOT_WAIT: return "lus.deko_screenshot_wait";
        case SSSV_SNAP_STAGE_LUS_DEKO_TEXTURE_UPLOAD: return "lus.deko_texture_upload";
        case SSSV_SNAP_STAGE_LUS_DEKO_DEFERRED: return "lus.deko_deferred";
        case SSSV_SNAP_STAGE_LUS_DEKO_SWAPCHAIN: return "lus.deko_swapchain";
        case SSSV_SNAP_STAGE_LUS_DEKO_WAIT_IDLE: return "lus.deko_wait_idle";
        case SSSV_SNAP_STAGE_LUS_SHADER_WAIT: return "lus.shader_wait";
        case SSSV_SNAP_STAGE_LUS_SHADER_IDLE_WAIT: return "lus.shader_idle_wait";
        case SSSV_SNAP_STAGE_LUS_SHADER_COMPILE: return "lus.shader_compile";
        case SSSV_SNAP_STAGE_LUS_SHADER_PUBLISH: return "lus.shader_publish";
        case SSSV_SNAP_STAGE_LUS_SHADER_PROGRAM_CREATE: return "lus.shader_program_create";
        case SSSV_SNAP_STAGE_LUS_SHADER_GET: return "lus.shader_get";
        case SSSV_SNAP_STAGE_LUS_SHADER_BUILD: return "lus.shader_build";
        case SSSV_SNAP_STAGE_LUS_SDL_HANDLE_EVENTS: return "lus.sdl_handle_events";
        case SSSV_SNAP_STAGE_LUS_SDL_SWAP_BEGIN: return "lus.sdl_swap_begin";
        case SSSV_SNAP_STAGE_LUS_SDL_PACING: return "lus.sdl_pacing";
        case SSSV_SNAP_STAGE_LUS_SDL_PACING_SLEEP: return "lus.sdl_pacing_sleep";
        default: return "unknown";
    }
}

uint32_t sssv_snap_stage_count(void) {
    return SSSV_SNAP_STAGE_COUNT;
}

void sssv_snap_metric_add(unsigned int metric, uint64_t delta) {
    if (metric >= (unsigned int)SSSV_SNAP_METRIC_COUNT) {
        return;
    }
    g_metrics[metric].fetch_add(delta, std::memory_order_relaxed);
}

void sssv_snap_metric_set(unsigned int metric, uint64_t value) {
    if (metric >= (unsigned int)SSSV_SNAP_METRIC_COUNT) {
        return;
    }
    g_metrics[metric].store(value, std::memory_order_relaxed);
}

uint64_t sssv_snap_metric_get(unsigned int metric) {
    if (metric >= (unsigned int)SSSV_SNAP_METRIC_COUNT) {
        return 0;
    }
    return g_metrics[metric].load(std::memory_order_relaxed);
}

void sssv_snap_status_reset(void) {
    reset_status_fields();
}

void sssv_snap_status_note_startup(uint32_t state, int rc) {
    g_status_shadow[SF_STARTUP_STATE] = state;
    g_status_shadow[SF_STARTUP_RC] = static_cast<uint32_t>(rc);
    publish_status();
}

void sssv_snap_status_note_entered(void) {
    g_status_shadow[SF_OBSERVER_ENTERED] = 1u;
    publish_status();
}

void sssv_snap_status_note_operation(uint32_t operation) {
    g_status_shadow[SF_OPERATION] = operation;
    publish_status();
}

void sssv_snap_status_note_open(uint32_t open_state, uint32_t header_written) {
    g_status_shadow[SF_OPEN_STATE] = open_state;
    g_status_shadow[SF_HEADER_WRITTEN] = header_written;
    publish_status();
}

void sssv_snap_status_note_store_failure(uint32_t first_rc, uint32_t first_op,
                                         uint32_t last_rc, uint32_t last_op) {
    if (first_rc != 0u && g_status_shadow[SF_FIRST_FAILURE_RC] == 0u) {
        g_status_shadow[SF_FIRST_FAILURE_RC] = first_rc;
        g_status_shadow[SF_FIRST_FAILURE_OP] = first_op;
    }
    if (last_rc != 0u || last_op != 0u) {
        g_status_shadow[SF_LAST_FAILURE_RC] = last_rc;
        g_status_shadow[SF_LAST_FAILURE_OP] = last_op;
    }
    publish_status();
}

void sssv_snap_status_note_store_close(uint32_t final_flush_rc,
                                       uint32_t first_rc, uint32_t first_op,
                                       uint32_t store_closed,
                                       uint32_t sink_close_calls) {
    if (first_rc != 0u && g_status_shadow[SF_FIRST_FAILURE_RC] == 0u) {
        g_status_shadow[SF_FIRST_FAILURE_RC] = first_rc;
        g_status_shadow[SF_FIRST_FAILURE_OP] = first_op;
    }
    g_status_shadow[SF_FINAL_FLUSH_RC] = final_flush_rc;
    g_status_shadow[SF_STORE_CLOSED] = store_closed;
    g_status_shadow[SF_SINK_CLOSE_CALLS] = sink_close_calls;
    publish_status();
}

void sssv_snap_status_note_record_success(uint32_t records) {
    g_status_shadow[SF_RECORDS] = records;
    if (records > 0u &&
        g_status_shadow[SF_FIRST_RECORD_STATE] ==
            SSSV_SNAP_FIRST_RECORD_PENDING) {
        g_status_shadow[SF_FIRST_RECORD_STATE] = SSSV_SNAP_FIRST_RECORD_OK;
    }
    publish_status();
}

void sssv_snap_status_note_record_failure(uint32_t records,
                                          uint32_t final_record) {
    g_status_shadow[SF_RECORDS] = records;
    if (records == 0u) {
        g_status_shadow[SF_FIRST_RECORD_STATE] =
            SSSV_SNAP_FIRST_RECORD_FAILED;
    }
    if (g_status_shadow[SF_FAILED_OPERATION] == 0u) {
        g_status_shadow[SF_FAILED_OPERATION] =
            final_record != 0u
                ? static_cast<uint32_t>(SSSV_SNAP_OPERATION_FINAL_RECORD)
                : g_status_shadow[SF_OPERATION];
    }
    publish_status();
}

void sssv_snap_status_note_limit(void) {
    g_status_shadow[SF_LIMIT_HIT] = 1u;
    publish_status();
}

void sssv_snap_status_note_done(int core_rc) {
    g_status_shadow[SF_OBSERVER_DONE] = 1u;
    g_status_shadow[SF_CORE_RC] = static_cast<uint32_t>(core_rc);
    if (g_status_shadow[SF_FAILED_OPERATION] == 0u) {
        if (core_rc != 0) {
            g_status_shadow[SF_FAILED_OPERATION] =
                g_status_shadow[SF_OPERATION];
        } else if (g_status_shadow[SF_FINAL_FLUSH_RC] != 0u) {
            g_status_shadow[SF_FAILED_OPERATION] =
                static_cast<uint32_t>(SSSV_SNAP_OPERATION_CLOSE);
        }
    }
    publish_status();
}

void sssv_snap_status_note_join(uint32_t join_state) {
    g_status_join.store(join_state, std::memory_order_release);
}

int sssv_snap_status_read(SssvSnapStatus* out) {
    if (out == nullptr) {
        return 0;
    }
    uint32_t fields[SF_COUNT];
    for (int attempt = 0; attempt < 4096; ++attempt) {
        if ((attempt & 63) == 63) {
            std::this_thread::yield();
        }
        const uint32_t seq1 = g_status.seq.load(std::memory_order_acquire);
        if ((seq1 & 1u) != 0u) {
            continue;
        }
        for (int i = 0; i < SF_COUNT; ++i) {
            fields[i] = g_status.field[i].load(std::memory_order_relaxed);
        }
        std::atomic_thread_fence(std::memory_order_acquire);
        const uint32_t seq2 = g_status.seq.load(std::memory_order_acquire);
        if (seq1 != seq2) {
            continue;
        }
        status_struct_from_fields(fields, out);
        out->join_state = g_status_join.load(std::memory_order_acquire);
        return 1;
    }
    return 0;
}

int sssv_snap_status_format(const SssvSnapStatus* status, char* out,
                            size_t capacity) {
    if (status == nullptr || out == nullptr || capacity == 0u) {
        return 0;
    }
    const int n = std::snprintf(
        out, capacity,
        "v=%u startup=%s startup_rc=%d entered=%u done=%u core_rc=%d "
        "op=%s failed_op=%s open=%s header=%u first=%s records=%u limit=%u "
        "first_failure_rc=0x%08X first_failure_op=%u "
        "last_failure_rc=0x%08X last_failure_op=%u "
        "final_flush_rc=0x%08X closed=%u closes=%u join=%s",
        (unsigned)status->version,
        startup_state_name(status->startup_state),
        (int)status->startup_rc,
        (unsigned)status->observer_entered,
        (unsigned)status->observer_done,
        (int)status->core_rc,
        operation_name(status->operation),
        operation_name(status->failed_operation),
        open_state_name(status->open_state),
        (unsigned)status->header_written,
        first_record_name(status->first_record_state),
        (unsigned)status->records,
        (unsigned)status->limit_hit,
        (unsigned)status->first_failure_rc,
        (unsigned)status->first_failure_op,
        (unsigned)status->last_failure_rc,
        (unsigned)status->last_failure_op,
        (unsigned)status->final_flush_rc,
        (unsigned)status->store_closed,
        (unsigned)status->sink_close_calls,
        join_name(status->join_state));
    return n > 0 && static_cast<size_t>(n) < capacity ? 1 : 0;
}

void sssv_snap_reset(void) {
    for (int i = 0; i < kOwnerCount; ++i) {
        reset_slot(g_slots[i]);
    }
    g_generation.store(0, std::memory_order_release);
    g_presented.store(0, std::memory_order_release);
    g_sched_done.store(0, std::memory_order_release);
    g_sched_fail.store(0, std::memory_order_release);
    g_guest_frame_current.store(0, std::memory_order_release);
    for (int i = 0; i < SSSV_SNAP_METRIC_COUNT; ++i) {
        g_metrics[i].store(0, std::memory_order_release);
    }
    g_observer_stop.store(0, std::memory_order_release);
}

void sssv_snap_observer_request_stop(void) {
    g_observer_stop.store(1, std::memory_order_release);
}

void sssv_snap_default_config(SssvSnapConfig* out) {
    if (out == nullptr) {
        return;
    }
    out->sample_interval_ms = 200;
    out->min_write_interval_ms = 250;
    out->heartbeat_ms = 2000;
    out->stall_threshold_ms = 1000;
    out->stall_repeat_ms = 5000;
    out->max_records = 4096;
    out->max_bytes = 3145728;
}

int sssv_snap_observer_run(const SssvSnapSink* sink, const SssvSnapConfig* config,
                           const char* build_id, const char* run_id,
                           const char* path) {
    sssv_snap_status_note_operation(SSSV_SNAP_OPERATION_CONFIG);
    if (sink == nullptr || sink->open == nullptr || sink->write_line == nullptr ||
        sink->close == nullptr || path == nullptr || path[0] == '\0') {
        sssv_snap_status_note_done(-1);
        return -1;
    }
    SssvSnapConfig cfg;
    if (config != nullptr) {
        cfg = *config;
    } else {
        sssv_snap_default_config(&cfg);
    }
    if (cfg.sample_interval_ms == 0) cfg.sample_interval_ms = 1;
    if (cfg.min_write_interval_ms == 0) cfg.min_write_interval_ms = 1;
    if (cfg.heartbeat_ms == 0) cfg.heartbeat_ms = cfg.min_write_interval_ms;
    if (cfg.stall_threshold_ms == 0) cfg.stall_threshold_ms = 1;
    if (cfg.stall_repeat_ms == 0) cfg.stall_repeat_ms = cfg.stall_threshold_ms;
    if (cfg.max_records == 0) cfg.max_records = 1;
    if (cfg.max_bytes == 0) cfg.max_bytes = 512;

    char build[65];
    char run[65];
    char safe_path[129];
    sanitize_into(build, sizeof(build), build_id != nullptr ? build_id : "unknown", 64);
    sanitize_into(run, sizeof(run), run_id != nullptr ? run_id : "unset", 64);
    sanitize_into(safe_path, sizeof(safe_path), path, 128);
    if (build[0] == '\0') {
        std::snprintf(build, sizeof(build), "unknown");
    }
    if (run[0] == '\0') {
        std::snprintf(run, sizeof(run), "unset");
    }
    char header[512];
    const int header_n = std::snprintf(header, sizeof(header),
                                       "SSSV-SNAP v1\nBUILD=%s\nRUN=%s\nPATH=%s\n",
                                       build, run, safe_path);
    if (header_n <= 0 || static_cast<size_t>(header_n) >= sizeof(header)) {
        sssv_snap_status_note_done(-1);
        return -1;
    }
    const size_t header_len = static_cast<size_t>(header_n);
    if (header_len > static_cast<size_t>(cfg.max_bytes)) {
        sssv_snap_status_note_done(-1);
        return -1;
    }
    sssv_snap_status_note_operation(SSSV_SNAP_OPERATION_OPEN);
    if (sink->open(sink->user, path, header, header_len) != 0) {
        sssv_snap_status_note_done(-2);
        return -2;
    }
    size_t bytes = header_len;
    uint32_t records = 0;
    bool have_written = false;
    bool limit_hit = false;
    bool stall_logged = false;
    uint64_t last_write_ns = 0;
    uint64_t last_written_generation = 0;
    uint64_t last_stall_write_ns = 0;
    uint64_t last_generation = 0;
    uint64_t generation_since_ns = sssv_snapshot_tick_ns();

    const auto emit = [&](uint64_t now_ns, bool stopped, bool stalled) -> int {
        if (limit_hit) {
            return 0;
        }
        const Capture cap = capture_all(now_ns);
        const uint64_t hold_ns =
            now_ns >= generation_since_ns ? now_ns - generation_since_ns : 0;
        char line[kLineMax];
        LineBuilder out{line, sizeof(line), 0, false};
        format_snapshot_line(&out, &cap, now_ns, hold_ns, stalled, stopped);
        const uint32_t record_operation =
            stopped ? SSSV_SNAP_OPERATION_FINAL_RECORD
                    : (records == 0 ? SSSV_SNAP_OPERATION_FIRST_RECORD
                                    : SSSV_SNAP_OPERATION_LATER_RECORD);
        if (out.len == 0 || out.len >= sizeof(line) || out.truncated ||
            line[out.len - 1] != '\n') {
            sssv_snap_status_note_operation(record_operation);
            sssv_snap_status_note_record_failure(records, stopped ? 1u : 0u);
            return -1;
        }
        if (records >= cfg.max_records ||
            bytes > static_cast<size_t>(cfg.max_bytes) ||
            out.len > static_cast<size_t>(cfg.max_bytes) - bytes) {
            limit_hit = true;
            sssv_snap_status_note_limit();
            return 0;
        }
        sssv_snap_status_note_operation(record_operation);
        if (sink->write_line(sink->user, line, out.len) != 0) {
            sssv_snap_status_note_record_failure(records, stopped ? 1u : 0u);
            return -1;
        }
        bytes += out.len;
        ++records;
        have_written = true;
        last_write_ns = now_ns;
        last_written_generation = cap.generation;
        sssv_snap_status_note_record_success(records);
        return 0;
    };

    for (;;) {
        if (g_observer_stop.load(std::memory_order_acquire) != 0) {
            const uint64_t now_ns = sssv_snapshot_tick_ns();
            const Capture cap = capture_all(now_ns);
            const OwnerView& stop_main = cap.owner[SSSV_SNAP_OWNER_MAIN];
            const uint64_t stop_main_age_ns =
                stop_main.seen && stop_main.tick_ns != 0 &&
                        now_ns >= stop_main.tick_ns
                    ? now_ns - stop_main.tick_ns
                    : 0;
            (void)generation_since_ns;
            const bool stop_stalled = stop_main.seen &&
                stop_main_age_ns >=
                    static_cast<uint64_t>(cfg.stall_threshold_ms) * 1000000ULL;
            const int stop_rc = emit(now_ns, true, stop_stalled);
            sssv_snap_status_note_operation(SSSV_SNAP_OPERATION_CLOSE);
            sink->close(sink->user);
            const int final_rc = stop_rc == 0 ? 0 : -3;
            sssv_snap_status_note_done(final_rc);
            return final_rc;
        }
        const uint64_t now_ns = sssv_snapshot_tick_ns();
        const Capture cap = capture_all(now_ns);
        if (cap.generation != last_generation) {
            last_generation = cap.generation;
            generation_since_ns = now_ns;
        }
        const OwnerView& main_view = cap.owner[SSSV_SNAP_OWNER_MAIN];
        const uint64_t main_age_ns =
            main_view.seen && main_view.tick_ns != 0 && now_ns >= main_view.tick_ns
                ? now_ns - main_view.tick_ns
                : 0;
        const bool stalled = main_view.seen &&
            main_age_ns >= static_cast<uint64_t>(cfg.stall_threshold_ms) * 1000000ULL;
        if (!stalled) {
            stall_logged = false;
        }
        const bool changed = !have_written || cap.generation != last_written_generation;
        const bool due_heartbeat =
            have_written && now_ns - last_write_ns >=
                static_cast<uint64_t>(cfg.heartbeat_ms) * 1000000ULL;
        const bool due_change =
            changed && now_ns - last_write_ns >=
                static_cast<uint64_t>(cfg.min_write_interval_ms) * 1000000ULL;
        const bool due_stall =
            stalled && (!stall_logged ||
                        now_ns - last_stall_write_ns >=
                            static_cast<uint64_t>(cfg.stall_repeat_ms) * 1000000ULL);
        if (!have_written || due_heartbeat || due_change || due_stall) {
            if (emit(now_ns, false, stalled) != 0) {
                sssv_snap_status_note_operation(SSSV_SNAP_OPERATION_CLOSE);
                sink->close(sink->user);
                sssv_snap_status_note_done(-3);
                return -3;
            }
            if (stalled) {
                stall_logged = true;
                last_stall_write_ns = now_ns;
            }
        }
        sssv_snapshot_sleep_ms(cfg.sample_interval_ms);
    }
}

void sssv_native_diag_lus_stage(unsigned int owner, unsigned int stage,
                                unsigned int phase, long long v0, long long v1) {
    SssvSnapValues values;
    std::memset(&values, 0, sizeof(values));
    if (owner == SSSV_SNAP_OWNER_LUS_SHADER) {
        values.v[0] = v0;
        values.v[1] = v1;
    } else if (owner == SSSV_SNAP_OWNER_MAIN ||
               owner == SSSV_SNAP_OWNER_GFX_WORKER) {
        /* Preserve the existing loop/job counters and all scalar slots set by
           the owning project stage; LUS hooks only override v[0]/v[1]. */
        const Slot& slot = g_slots[owner == SSSV_SNAP_OWNER_MAIN
                                       ? SSSV_SNAP_OWNER_MAIN
                                       : SSSV_SNAP_OWNER_GFX_WORKER];
        values.loop_count = slot.loop_count.load(std::memory_order_relaxed);
        values.job_sequence = slot.job_sequence.load(std::memory_order_relaxed);
        for (int i = 0; i < kValueCount; ++i) {
            values.v[i] = slot.value[i].load(std::memory_order_relaxed);
        }
        values.v[0] = v0;
        values.v[1] = v1;
    }
    sssv_snap_publish(static_cast<SssvSnapOwner>(owner), stage,
                      phase == 2 ? SSSV_SNAP_PHASE_RETURN :
                      phase == 1 ? SSSV_SNAP_PHASE_ENTER : SSSV_SNAP_PHASE_POINT,
                      &values);
}

void sssv_native_diag_guest_checkpoint(unsigned int stage, unsigned int phase,
                                       unsigned long long loop,
                                       long long v0, long long v1, long long v2,
                                       long long v3, long long v4, long long v5,
                                       long long v6, long long v7) {
    SssvSnapValues values;
    std::memset(&values, 0, sizeof(values));
    values.loop_count = loop;
    /* Interior checkpoints carry the latest guest overlay-2 frame ordinal in
       the job field so the loop field stays free for iteration/step counts. */
    values.job_sequence =
        g_guest_frame_current.load(std::memory_order_acquire);
    values.v[0] = v0;
    values.v[1] = v1;
    values.v[2] = v2;
    values.v[3] = v3;
    values.v[4] = v4;
    values.v[5] = v5;
    values.v[6] = v6;
    values.v[7] = v7;
    if (stage == SSSV_SNAP_STAGE_GUEST_WORLD) {
        if (v0 == 1) {
            sssv_snap_metric_set(SSSV_SNAP_METRIC_WORLD_OPAQUE_WORDS, (uint64_t)v1);
            sssv_snap_metric_set(SSSV_SNAP_METRIC_WORLD_OPAQUE_CAP, (uint64_t)v2);
            sssv_snap_metric_set(SSSV_SNAP_METRIC_WORLD_XLU_WORDS, (uint64_t)v3);
            sssv_snap_metric_set(SSSV_SNAP_METRIC_WORLD_XLU_CAP, (uint64_t)v4);
        } else if (v0 == 3) {
            sssv_snap_metric_set(SSSV_SNAP_METRIC_WORLD_QUEUE, (uint64_t)v1);
            sssv_snap_metric_set(SSSV_SNAP_METRIC_WORLD_MASKS, (uint64_t)v2);
            sssv_snap_metric_set(SSSV_SNAP_METRIC_WORLD_EYE_X, (uint64_t)(int64_t)v3);
            sssv_snap_metric_set(SSSV_SNAP_METRIC_WORLD_EYE_Z, (uint64_t)(int64_t)v4);
            sssv_snap_metric_set(SSSV_SNAP_METRIC_WORLD_EYE_Y, (uint64_t)(int64_t)v5);
            sssv_snap_metric_set(SSSV_SNAP_METRIC_WORLD_CAMERA, (uint64_t)v6);
        } else if (v0 == 4) {
            sssv_snap_metric_set(SSSV_SNAP_METRIC_WORLD_OPAQUE_EMITTED, (uint64_t)v2);
        } else if (v0 == 5) {
            sssv_snap_metric_set(SSSV_SNAP_METRIC_WORLD_XLU_EMITTED, (uint64_t)v2);
        }
    }
    const SssvSnapOwner owner =
        stage == SSSV_SNAP_STAGE_GUEST_SYNC ? SSSV_SNAP_OWNER_GUEST_CTRL
                                            : SSSV_SNAP_OWNER_GUEST_FRAME;
    const uint32_t pub_phase = phase == 1u ? SSSV_SNAP_PHASE_ENTER
                                           : phase == 2u ? SSSV_SNAP_PHASE_RETURN
                                                         : SSSV_SNAP_PHASE_POINT;
    sssv_snap_publish(owner, stage, pub_phase, &values);
}

void sssv_native_diag_guest_state(unsigned int source, unsigned int event,
                                  unsigned int frame, int level,
                                  int overlay_state, int overlay_id, int e98,
                                  int c0426, int c042a, int init_state,
                                  int input_mode, int attract,
                                  int level_progress) {
    SssvSnapValues values;
    std::memset(&values, 0, sizeof(values));
    values.loop_count = frame;
    values.v[0] = source;
    values.v[1] = event;
    values.v[2] = frame;
    values.v[3] = level;
    values.v[4] = overlay_state;
    values.v[5] = overlay_id;
    values.v[6] = e98;
    values.v[7] = c0426;
    values.v[8] = c042a;
    values.v[9] = init_state;
    values.v[10] = input_mode;
    values.v[11] = attract;
    values.v[12] = level_progress;
    const SssvSnapOwner owner =
        source == 2 ? SSSV_SNAP_OWNER_GUEST_CTRL : SSSV_SNAP_OWNER_GUEST_FRAME;
    if (source == 1u && frame != 0u) {
        g_guest_frame_current.store(frame, std::memory_order_release);
    }
    if (frame == 0) {
        /* Thread6 overlay transitions pass no loop ordinal; preserve the last
           observed loop count instead of resetting it to zero. */
        values.loop_count =
            g_slots[static_cast<int>(owner)].loop_count.load(std::memory_order_relaxed);
    }
    const uint32_t stage =
        (source == 2 && (event == 1 || event == 2))
            ? SSSV_SNAP_STAGE_GUEST_OVERLAY_LOAD
            : (source == 2 ? SSSV_SNAP_STAGE_GUEST_CTRL_LOOP :
               (event == 1 ? SSSV_SNAP_STAGE_GUEST_INTRO_EXIT :
                SSSV_SNAP_STAGE_GUEST_OVERLAY_FRAME));
    const uint32_t phase =
        (source == 2 && event == 1) ? SSSV_SNAP_PHASE_ENTER :
        (source == 2 && event == 2) ? SSSV_SNAP_PHASE_RETURN :
        SSSV_SNAP_PHASE_POINT;
    sssv_snap_publish(owner, stage, phase, &values);
}

}  // extern "C"
