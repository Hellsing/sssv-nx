/*
 * Host proof for the diagnostic-only lock-free snapshot observer.
 *
 * Uses the real switch/native/src/native_snapshot.cpp core with a fake sink
 * and real threads.  Proves:
 *   - the observer publishes through its own sink and closes once on clean stop;
 *   - a blocked main thread with another owner still publishing is recorded as
 *     stalled while observer ticks and other-owner stages advance;
 *   - a stalled guest is observable with frozen tick and growing age while main
 *     continues to advance;
 *   - open/write/stop-line sink failures stop cleanly without hanging;
 *   - output is bounded by records and bytes (including header budget);
 *   - a concurrent writer's stage/values never tear in a captured line;
 *   - LUS/guest hook mappings, job publishing, names and header sanitization.
 */

#include "../src/native_snapshot.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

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

uint64_t NowNs() {
    using Clock = std::chrono::steady_clock;
    static const Clock::time_point start = Clock::now();
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count()) +
           1000000ULL;
}

void SleepMs(uint32_t ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

struct FakeSink {
    std::mutex mu;
    std::condition_variable cv;
    int open_rc = 0;
    int write_fail_after = -1; /* -1 = never; otherwise fail once writes >= this */
    int opens = 0;
    int closes = 0;
    int writes = 0;
    int write_attempts = 0;
    std::string header;
    std::string path;
    std::vector<std::string> lines;
    size_t total_bytes = 0;

    int Open(void* user, const char* path_text, const char* header_text, size_t header_len) {
        (void)user;
        std::lock_guard<std::mutex> lock(mu);
        ++opens;
        path = path_text != nullptr ? path_text : "";
        if (open_rc != 0) {
            cv.notify_all();
            return open_rc;
        }
        header.assign(header_text, header_len);
        total_bytes += header_len;
        cv.notify_all();
        return 0;
    }

    int Write(void* user, const char* line, size_t len) {
        (void)user;
        std::lock_guard<std::mutex> lock(mu);
        ++write_attempts;
        if (write_fail_after >= 0 && writes >= write_fail_after) {
            cv.notify_all();
            return -1;
        }
        ++writes;
        lines.emplace_back(line, len);
        total_bytes += len;
        cv.notify_all();
        return 0;
    }

    void Close(void* user) {
        (void)user;
        std::lock_guard<std::mutex> lock(mu);
        ++closes;
        cv.notify_all();
    }
};

int FakeOpen(void* user, const char* path, const char* header_text, size_t header_len) {
    FakeSink* s = static_cast<FakeSink*>(user);
    return s->Open(user, path, header_text, header_len);
}

int FakeWrite(void* user, const char* line, size_t len) {
    FakeSink* s = static_cast<FakeSink*>(user);
    return s->Write(user, line, len);
}

void FakeClose(void* user) {
    FakeSink* s = static_cast<FakeSink*>(user);
    s->Close(user);
}

SssvSnapSink MakeSink(FakeSink* fake) {
    SssvSnapSink sink{};
    sink.user = fake;
    sink.open = &FakeOpen;
    sink.write_line = &FakeWrite;
    sink.close = &FakeClose;
    return sink;
}

SssvSnapConfig FastConfig() {
    SssvSnapConfig cfg{};
    cfg.sample_interval_ms = 2;
    cfg.min_write_interval_ms = 2;
    cfg.heartbeat_ms = 10;
    cfg.stall_threshold_ms = 25;
    cfg.stall_repeat_ms = 25;
    cfg.max_records = 256;
    cfg.max_bytes = 131072;
    return cfg;
}

SssvSnapValues Values(uint64_t loop, uint64_t job, int64_t v0 = 0, int64_t v1 = 0) {
    SssvSnapValues values;
    std::memset(&values, 0, sizeof(values));
    values.loop_count = loop;
    values.job_sequence = job;
    values.v[0] = v0;
    values.v[1] = v1;
    return values;
}

bool WaitFor(FakeSink& fake, const std::function<bool(const FakeSink&)>& pred,
             int timeout_ms = 3000) {
    std::unique_lock<std::mutex> lock(fake.mu);
    return fake.cv.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                            [&] { return pred(fake); });
}

bool WaitOpen(FakeSink& fake) {
    return WaitFor(fake, [](const FakeSink& f) { return f.opens >= 1; });
}

bool WaitWrites(FakeSink& fake, int count) {
    return WaitFor(fake, [count](const FakeSink& f) { return f.writes >= count; }, 5000);
}

bool Contains(const std::string& haystack, const char* needle) {
    return haystack.find(needle) != std::string::npos;
}

int CountContaining(const std::vector<std::string>& lines, const char* needle) {
    int n = 0;
    for (const std::string& line : lines) {
        if (Contains(line, needle)) {
            ++n;
        }
    }
    return n;
}

std::string Join(const std::vector<std::string>& lines) {
    std::string all;
    for (const std::string& line : lines) {
        all += line;
    }
    return all;
}

std::string OwnerSegment(const std::string& line, const char* owner) {
    const std::string key = std::string("| ") + owner + "=";
    const size_t pos = line.find(key);
    if (pos == std::string::npos) {
        return std::string();
    }
    const size_t start = pos + key.size();
    const size_t end = line.find('|', start);
    return line.substr(start, end == std::string::npos ? std::string::npos : end - start);
}

uint64_t SegmentTick(const std::string& segment) {
    const size_t at = segment.find('@');
    if (at == std::string::npos) return 0;
    return std::strtoull(segment.c_str() + at + 1, nullptr, 10);
}

bool SegmentField(const std::string& segment, const char* key, uint64_t* out) {
    const std::string needle = std::string(key) + "=";
    const size_t pos = segment.find(needle);
    if (pos == std::string::npos) return false;
    *out = std::strtoull(segment.c_str() + pos + needle.size(), nullptr, 10);
    return true;
}

void StopAndJoin(std::thread& thread) {
    sssv_snap_observer_request_stop();
    if (thread.joinable()) {
        thread.join();
    }
}

/* Runs the observer to its immediate stop path after preloading state. */
void RunStopped(const SssvSnapConfig* cfg, const char* build, const char* run,
                const char* path, FakeSink* fake, int* rc) {
    SssvSnapSink sink = MakeSink(fake);
    sssv_snap_observer_request_stop();
    *rc = sssv_snap_observer_run(&sink, cfg, build, run, path);
}

void TestPositiveAndCleanShutdown() {
    sssv_snap_reset();
    FakeSink fake;
    SssvSnapSink sink = MakeSink(&fake);
    SssvSnapConfig cfg = FastConfig();
    int rc = 0;
    std::thread observer([&] {
        rc = sssv_snap_observer_run(&sink, &cfg, "build-test", "run-snap-1",
                                    "/switch/sssv-game/native-snapshot.log");
    });
    Check(WaitOpen(fake), "positive observer opens sink");
    SssvSnapValues main_values = Values(3, 7, 42, -9);
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GAME_RUN_FRAME,
                      SSSV_SNAP_PHASE_ENTER, &main_values);
    sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_GFX_TRANSLATE,
                      SSSV_SNAP_PHASE_ENTER, nullptr);
    sssv_snap_note_presented();
    sssv_snap_note_presented();
    sssv_snap_note_presented();
    sssv_snap_note_sched_done(1);
    sssv_snap_note_sched_done(1);
    sssv_snap_note_sched_done(0);
    WaitFor(fake, [](const FakeSink& f) {
        return !f.lines.empty() && Contains(f.lines.back(), "pres=3") &&
               Contains(f.lines.back(), "sched_ok=2");
    });
    StopAndJoin(observer);

    Check(rc == 0, "positive observer returns 0");
    Check(fake.opens == 1, "sink opened once");
    Check(fake.closes == 1, "sink closed exactly once");
    Check(Contains(fake.path, "/switch/sssv-game/native-snapshot.log"),
          "sink receives approved path");
    Check(Contains(fake.header, "SSSV-SNAP v1"), "header schema");
    Check(Contains(fake.header, "BUILD=build-test"), "header build id");
    Check(Contains(fake.header, "RUN=run-snap-1"), "header run id");
    Check(Contains(fake.header, "PATH=/switch/sssv-game/native-snapshot.log"),
          "header path");
    Check(!fake.lines.empty(), "at least one snapshot line written");
    if (!fake.lines.empty()) {
        const std::string combined = Join(fake.lines);
        Check(Contains(combined, "pres=3"), "presentation count included");
        Check(Contains(combined, "sched_ok=2"), "successful scheduler completions included");
        Check(Contains(combined, "sched_fail=1"), "failed scheduler completion counted separately");
        Check(Contains(combined, "main=main.game_run_frame/enter"),
              "main stage/phase included");
        Check(Contains(combined, "loop=3"), "main loop count included");
        Check(Contains(combined, "job=7"), "main job sequence included");
        Check(Contains(combined, "pgen="), "generation included");
        Check(Contains(combined, "enter=") && Contains(combined, "ret="),
              "stage entry/return ticks included");
        Check(Contains(combined, "gfxw=gfx.translate/enter"),
              "second owner stage included");
        Check(Contains(fake.lines.back(), "stopped=1"), "clean stop marker written");
        Check(Contains(fake.lines.back(), "stopped=1") &&
                  fake.lines.back().find('\n') == fake.lines.back().size() - 1,
              "final line complete with newline");
    }
}

void TestBlockedMainThreadWithOtherOwner() {
    sssv_snap_reset();
    FakeSink fake;
    SssvSnapSink sink = MakeSink(&fake);
    SssvSnapConfig cfg = FastConfig();
    int rc = 0;
    std::thread observer([&] {
        rc = sssv_snap_observer_run(&sink, &cfg, "build-blocked", "run-blocked",
                                    "/switch/sssv-game/native-snapshot.log");
    });
    Check(WaitOpen(fake), "blocked-main observer opens sink");
    std::mutex mu;
    std::condition_variable cv;
    bool release = false;
    std::atomic<bool> stop_other{false};
    SssvSnapValues main_values = Values(11, 5, 0, 0);
    std::thread main_thread([&] {
        sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GAME_RUN_FRAME,
                          SSSV_SNAP_PHASE_ENTER, &main_values);
        std::unique_lock<std::mutex> lock(mu);
        cv.wait(lock, [&] { return release; });
    });
    std::thread other_thread([&] {
        uint64_t loop = 0;
        while (!stop_other.load()) {
            SssvSnapValues retrace = Values(loop, 0, 0, 0);
            sssv_snap_publish(SSSV_SNAP_OWNER_SCHED_RETRACE,
                              SSSV_SNAP_STAGE_SCHED_RETRACE_SLEEP,
                              SSSV_SNAP_PHASE_ENTER, &retrace);
            SleepMs(4);
            sssv_snap_publish(SSSV_SNAP_OWNER_SCHED_RETRACE,
                              SSSV_SNAP_STAGE_SCHED_RETRACE_SLEEP,
                              SSSV_SNAP_PHASE_RETURN, nullptr);
            ++loop;
            SleepMs(4);
        }
    });
    WaitFor(fake, [](const FakeSink& f) {
        return f.lines.size() >= 2 && Contains(Join(f.lines), "stalled=1") &&
               Contains(Join(f.lines), "retrace=sched.retrace_sleep/return");
    });
    StopAndJoin(observer);
    stop_other.store(true);
    {
        std::lock_guard<std::mutex> lock(mu);
        release = true;
    }
    cv.notify_all();
    main_thread.join();
    other_thread.join();

    Check(rc == 0, "blocked-main observer returns 0");
    Check(fake.opens == 1 && fake.closes == 1, "blocked-main sink opened/closed once");
    Check(CountContaining(fake.lines, "stalled=1") >= 1,
          "sustained main stall recorded while observer keeps sampling");
    Check(!fake.lines.empty(), "blocked-main lines captured");
    bool main_never_later_stage = !fake.lines.empty();
    static const char kBlockedStage[] = "main.game_run_frame/enter";
    for (const std::string& line : fake.lines) {
        const std::string main = OwnerSegment(line, "main");
        if (!main.empty() && !Contains(main, "never") &&
            main.compare(0, sizeof(kBlockedStage) - 1, kBlockedStage) != 0) {
            main_never_later_stage = false;
        }
    }
    Check(main_never_later_stage, "blocked main never published a later stage");
    Check(CountContaining(fake.lines, "retrace=sched.retrace_sleep/") >= 2,
          "other owner kept publishing while main blocked");
    uint64_t first_tick = 0;
    uint64_t last_tick = 0;
    for (const std::string& line : fake.lines) {
        const size_t pos = line.find("SNAP tick=");
        if (pos == std::string::npos) continue;
        const uint64_t tick = std::strtoull(line.c_str() + pos + 10, nullptr, 10);
        if (first_tick == 0) first_tick = tick;
        last_tick = tick;
    }
    Check(last_tick > first_tick, "observer monotonic ticks advance during stall");
    Check(!fake.lines.empty() && Contains(fake.lines.back(), "stopped=1"),
          "blocked-main clean stop marker");
}

void TestStalledGuest() {
    sssv_snap_reset();
    FakeSink fake;
    SssvSnapSink sink = MakeSink(&fake);
    SssvSnapConfig cfg = FastConfig();
    int rc = 0;
    std::thread observer([&] {
        rc = sssv_snap_observer_run(&sink, &cfg, "build-guest", "run-guest",
                                    "/switch/sssv-game/native-snapshot.log");
    });
    Check(WaitOpen(fake), "stalled-guest observer opens sink");
    SssvSnapValues guest_values = Values(1, 0, 1, 0);
    guest_values.v[2] = 77;
    guest_values.v[3] = 36;
    guest_values.v[4] = 2;
    sssv_snap_publish(SSSV_SNAP_OWNER_GUEST_FRAME, SSSV_SNAP_STAGE_GUEST_OVERLAY_FRAME,
                      SSSV_SNAP_PHASE_POINT, &guest_values);
    std::atomic<bool> stop_main{false};
    std::thread main_thread([&] {
        uint64_t loop = 100;
        while (!stop_main.load()) {
            SssvSnapValues values = Values(loop, loop + 1, 0, 0);
            sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_MAIN_LOOP_TOP,
                              SSSV_SNAP_PHASE_POINT, &values);
            ++loop;
            SleepMs(5);
        }
    });
    WaitFor(fake, [](const FakeSink& f) {
        for (const std::string& line : f.lines) {
            const std::string guest = OwnerSegment(line, "guestf");
            uint64_t age = 0;
            if (SegmentField(guest, "age_ms", &age) && age >= 25 &&
                Contains(line, "stalled=0") &&
                Contains(line, "main=main.loop_top/point")) {
                return true;
            }
        }
        return false;
    });
    WaitFor(fake, [](const FakeSink& f) {
        return CountContaining(f.lines, "stalled=0") >= 2 &&
               CountContaining(f.lines, "main=main.loop_top/point") >= 2;
    });
    StopAndJoin(observer);
    stop_main.store(true);
    main_thread.join();

    Check(rc == 0, "stalled-guest observer returns 0");
    Check(CountContaining(fake.lines, "stalled=0") >= 2,
          "main stays active while guest is stalled");
    Check(CountContaining(fake.lines, "main=main.loop_top/point") >= 2,
          "main loop stage advances");
    Check(CountContaining(fake.lines, "guestf=guest.overlay_frame/point") >= 1,
          "guest stage preserved");
    Check(CountContaining(fake.lines, "v=1,0,77,36,2,") >= 1,
          "guest state values included in captured snapshot");
    Check(!fake.lines.empty() && Contains(fake.lines.back(), "stopped=1"),
          "stalled-guest clean stop marker");

    uint64_t guest_tick = 0;
    uint64_t prev_guest_age = 0;
    uint64_t max_guest_age = 0;
    uint64_t prev_main_tick = 0;
    bool guest_tick_constant = true;
    bool guest_age_monotonic = true;
    bool main_tick_advanced = false;
    bool saw_guest = false;
    for (const std::string& line : fake.lines) {
        const std::string guest = OwnerSegment(line, "guestf");
        const std::string main = OwnerSegment(line, "main");
        if (guest.empty()) continue;
        saw_guest = true;
        const uint64_t gtick = SegmentTick(guest);
        if (guest_tick == 0) guest_tick = gtick;
        if (gtick != guest_tick) guest_tick_constant = false;
        uint64_t age = 0;
        if (SegmentField(guest, "age_ms", &age)) {
            if (age < prev_guest_age) guest_age_monotonic = false;
            prev_guest_age = age;
            if (age > max_guest_age) max_guest_age = age;
        }
        const uint64_t mtick = SegmentTick(main);
        if (prev_main_tick != 0 && mtick != prev_main_tick) main_tick_advanced = true;
        prev_main_tick = mtick;
    }
    Check(saw_guest && guest_tick_constant, "guest tick stays frozen while sampled");
    /* The observer only flags main-owner stall; guest staleness is proven by
       the frozen tick and growing age_ms above, not by stalled=1. */
    Check(guest_age_monotonic && max_guest_age >= 25,
          "guest age_ms grows past the stall threshold");
    Check(main_tick_advanced, "main tick advances while guest is frozen");
}

void TestFailedSink() {
    SssvSnapValues values = Values(1, 0, 0, 0);
    sssv_snap_reset();
    FakeSink fake;
    fake.open_rc = 7;
    SssvSnapSink sink = MakeSink(&fake);
    SssvSnapConfig cfg = FastConfig();
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_MAIN_LOOP_TOP,
                      SSSV_SNAP_PHASE_POINT, &values);
    const int open_rc = sssv_snap_observer_run(&sink, &cfg, "b", "r", "/p");
    Check(open_rc == -2, "open failure returns -2");
    Check(fake.opens == 1 && fake.closes == 0 && fake.writes == 0 &&
              fake.write_attempts == 0,
          "open failure does not write, attempt or close");

    sssv_snap_reset();
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_MAIN_LOOP_TOP,
                      SSSV_SNAP_PHASE_POINT, &values);
    FakeSink write_fake;
    write_fake.write_fail_after = 0;
    SssvSnapSink write_sink = MakeSink(&write_fake);
    const int write_rc = sssv_snap_observer_run(&write_sink, &cfg, "b", "r", "/p");
    Check(write_rc == -3, "write failure returns -3");
    Check(write_fake.opens == 1 && write_fake.closes == 1 &&
              write_fake.writes == 0 && write_fake.write_attempts == 1,
          "write failure closes once after exactly one attempt");

    /* Stop-line failure after one successful line must return -3. */
    sssv_snap_reset();
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_MAIN_LOOP_TOP,
                      SSSV_SNAP_PHASE_POINT, &values);
    FakeSink stop_fake;
    SssvSnapSink stop_sink = MakeSink(&stop_fake);
    SssvSnapConfig slow = FastConfig();
    slow.heartbeat_ms = 100000;
    slow.stall_threshold_ms = 100000;
    slow.stall_repeat_ms = 100000;
    int stop_rc = 0;
    std::thread stop_observer([&] {
        stop_rc = sssv_snap_observer_run(&stop_sink, &slow, "b", "r", "/p");
    });
    Check(WaitWrites(stop_fake, 1), "stop-line scenario writes first line");
    {
        std::lock_guard<std::mutex> lock(stop_fake.mu);
        stop_fake.write_fail_after = 1;
    }
    StopAndJoin(stop_observer);
    Check(stop_rc == -3, "stopped-line write failure returns -3");
    Check(stop_fake.writes == 1 && stop_fake.write_attempts == 2 &&
              stop_fake.closes == 1 && !Contains(Join(stop_fake.lines), "stopped=1"),
          "stopped-line failure does not report success");
}

void TestBoundedOutput() {
    sssv_snap_reset();
    FakeSink fake;
    SssvSnapSink sink = MakeSink(&fake);
    SssvSnapConfig cfg = FastConfig();
    cfg.sample_interval_ms = 1;
    cfg.min_write_interval_ms = 1;
    cfg.heartbeat_ms = 1;
    cfg.max_records = 4;
    cfg.max_bytes = 65536;
    int rc = 0;
    std::thread observer([&] {
        rc = sssv_snap_observer_run(&sink, &cfg, "b", "r", "/p");
    });
    Check(WaitOpen(fake), "record-bound observer opens sink");
    for (uint64_t i = 1; i <= 80; ++i) {
        SssvSnapValues values = Values(i, i, static_cast<int64_t>(i), 0);
        sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_MAIN_LOOP_TOP,
                          SSSV_SNAP_PHASE_POINT, &values);
        SleepMs(1);
    }
    WaitWrites(fake, 4);
    StopAndJoin(observer);
    Check(rc == 0, "record-bound observer returns 0");
    Check(fake.writes == 4, "record bound reached exactly");
    Check(fake.total_bytes <= 65536, "record-bound byte limit enforced");
    Check(fake.closes == 1, "record-bound observer closes once");
    Check(!Contains(Join(fake.lines), "stopped=1"),
          "stop marker suppressed once record limit is reached");

    /* max_bytes smaller than the header is rejected before open. */
    sssv_snap_reset();
    FakeSink tiny_fake;
    SssvSnapSink tiny_sink = MakeSink(&tiny_fake);
    SssvSnapConfig tiny_cfg = FastConfig();
    tiny_cfg.max_bytes = 10;
    Check(sssv_snap_observer_run(&tiny_sink, &tiny_cfg, "b", "r", "/p") == -1,
          "header larger than byte budget returns -1");
    Check(tiny_fake.opens == 0 && tiny_fake.closes == 0 && tiny_fake.writes == 0,
          "oversized-header rejection never opens sink");

    /* Compute the exact single-line header/length boundary deterministically. */
    const char* kBuild = "b";
    const char* kRun = "r";
    const char* kPath = "/p";
    const std::string header =
        std::string("SSSV-SNAP v1\nBUILD=") + kBuild + "\nRUN=" + kRun +
        "\nPATH=" + kPath + "\n";
    sssv_snap_reset();
    SssvSnapValues measure_values = Values(1, 0, 7, 0);
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_MAIN_LOOP_TOP,
                      SSSV_SNAP_PHASE_POINT, &measure_values);
    FakeSink measure;
    int mrc = 0;
    RunStopped(&cfg, kBuild, kRun, kPath, &measure, &mrc);
    Check(mrc == 0 && measure.writes == 1 && !measure.lines.empty(),
          "single stopped line measured");
    if (!measure.lines.empty()) {
        const uint32_t line_len = static_cast<uint32_t>(measure.lines[0].size());
        sssv_snap_reset();
        SssvSnapValues short_values = Values(1, 0, 7, 0);
        sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_MAIN_LOOP_TOP,
                          SSSV_SNAP_PHASE_POINT, &short_values);
        FakeSink short_fake;
        SssvSnapConfig short_cfg = FastConfig();
        short_cfg.max_bytes = static_cast<uint32_t>(header.size()) + line_len - 1;
        int short_rc = 0;
        RunStopped(&short_cfg, kBuild, kRun, kPath, &short_fake, &short_rc);
        Check(short_rc == 0 && short_fake.writes == 0 &&
                  short_fake.total_bytes == header.size() && short_fake.closes == 1,
              "line rejected when one byte over budget");

        sssv_snap_reset();
        SssvSnapValues exact_values = Values(1, 0, 7, 0);
        sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_MAIN_LOOP_TOP,
                          SSSV_SNAP_PHASE_POINT, &exact_values);
        FakeSink exact_fake;
        SssvSnapConfig exact_cfg = FastConfig();
        exact_cfg.max_bytes = static_cast<uint32_t>(header.size()) + line_len;
        int exact_rc = 0;
        RunStopped(&exact_cfg, kBuild, kRun, kPath, &exact_fake, &exact_rc);
        Check(exact_rc == 0 && exact_fake.writes == 1 &&
                  exact_fake.total_bytes == exact_cfg.max_bytes &&
                  exact_fake.closes == 1,
              "line accepted exactly at byte budget");
    }

    /* Streaming byte bound keeps total bytes and records within budget. */
    sssv_snap_reset();
    FakeSink byte_fake;
    SssvSnapSink byte_sink = MakeSink(&byte_fake);
    SssvSnapConfig byte_cfg = FastConfig();
    byte_cfg.sample_interval_ms = 1;
    byte_cfg.min_write_interval_ms = 1;
    byte_cfg.heartbeat_ms = 1;
    byte_cfg.max_records = 100;
    byte_cfg.max_bytes = static_cast<uint32_t>(header.size()) + 1500;
    int byte_rc = 0;
    std::thread byte_observer([&] {
        byte_rc = sssv_snap_observer_run(&byte_sink, &byte_cfg, kBuild, kRun, kPath);
    });
    Check(WaitOpen(byte_fake), "byte-bound observer opens sink");
    for (uint64_t i = 1; i <= 30; ++i) {
        SssvSnapValues loop_values = Values(i, i, static_cast<int64_t>(i), 0);
        sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_MAIN_LOOP_TOP,
                          SSSV_SNAP_PHASE_POINT, &loop_values);
        SleepMs(2);
    }
    StopAndJoin(byte_observer);
    Check(byte_rc == 0, "byte-bounded observer returns 0");
    Check(byte_fake.writes >= 1, "byte-bounded observer wrote at least one line");
    Check(byte_fake.total_bytes <= byte_cfg.max_bytes, "byte budget respected");
    Check(byte_fake.total_bytes > header.size(),
          "byte-bounded output exceeds header only within budget");
    Check(byte_fake.closes == 1, "byte-bounded observer closes once");
}

void TestCoherentConcurrentPublication() {
    sssv_snap_reset();
    FakeSink fake;
    SssvSnapSink sink = MakeSink(&fake);
    SssvSnapConfig cfg = FastConfig();
    cfg.sample_interval_ms = 1;
    cfg.min_write_interval_ms = 1;
    cfg.heartbeat_ms = 1;
    cfg.max_records = 512;
    int rc = 0;
    std::thread observer([&] {
        rc = sssv_snap_observer_run(&sink, &cfg, "b", "r", "/p");
    });
    Check(WaitOpen(fake), "coherence observer opens sink");
    std::atomic<bool> stop_writer{false};
    std::thread writer([&] {
        uint64_t i = 0;
        while (!stop_writer.load()) {
            const bool a = (i & 1u) == 0;
            SssvSnapValues values = Values(i, i, a ? 111 : 222, a ? 333 : 444);
            sssv_snap_publish(SSSV_SNAP_OWNER_MAIN,
                              a ? SSSV_SNAP_STAGE_GFX_RENDER : SSSV_SNAP_STAGE_GFX_PRESENT,
                              a ? SSSV_SNAP_PHASE_ENTER : SSSV_SNAP_PHASE_RETURN,
                              &values);
            ++i;
            std::this_thread::yield();
        }
    });
    WaitFor(fake, [](const FakeSink& f) {
        const std::string all = Join(f.lines);
        return Contains(all, "=gfx.render/enter") &&
               Contains(all, "=gfx.present/return");
    });
    StopAndJoin(observer);
    stop_writer.store(true);
    writer.join();
    bool coherent = true;
    bool parity_ok = true;
    int checked = 0;
    int render_count = 0;
    int present_count = 0;
    for (const std::string& line : fake.lines) {
        const std::string seg = OwnerSegment(line, "main");
        const bool render = Contains(seg, "gfx.render/enter");
        const bool present = Contains(seg, "gfx.present/return");
        if (!render && !present) continue;
        const bool v111 = Contains(seg, "v=111,333");
        const bool v222 = Contains(seg, "v=222,444");
        if (render) {
            ++render_count;
            if (!v111) coherent = false;
        }
        if (present) {
            ++present_count;
            if (!v222) coherent = false;
        }
        uint64_t loop = 0;
        if (SegmentField(seg, "loop", &loop)) {
            if ((render && (loop & 1u) != 0) || (present && (loop & 1u) == 0)) {
                parity_ok = false;
            }
        }
        ++checked;
    }
    Check(rc == 0, "coherence observer returns 0");
    Check(checked > 0 && render_count > 0 && present_count > 0,
          "both coherence variants captured");
    Check(coherent, "no torn stage/value pair observed");
    Check(parity_ok, "loop parity matches published stage variant");
}

void TestContractBasicsAndHooks() {
    SssvSnapConfig defaults{};
    defaults.sample_interval_ms = 999;
    sssv_snap_default_config(nullptr);
    sssv_snap_default_config(&defaults);
    Check(defaults.sample_interval_ms == 200 &&
              defaults.min_write_interval_ms == 250 &&
              defaults.heartbeat_ms == 2000 && defaults.stall_threshold_ms == 1000 &&
              defaults.stall_repeat_ms == 5000 && defaults.max_records == 4096 &&
              defaults.max_bytes == 3145728,
          "default config values pinned");

    FakeSink invalid;
    SssvSnapSink sink = MakeSink(&invalid);
    SssvSnapConfig cfg = FastConfig();
    Check(sssv_snap_observer_run(nullptr, &cfg, "b", "r", "/p") == -1,
          "null sink returns -1");
    SssvSnapSink no_open{};
    no_open.user = &invalid;
    no_open.write_line = &FakeWrite;
    no_open.close = &FakeClose;
    Check(sssv_snap_observer_run(&no_open, &cfg, "b", "r", "/p") == -1,
          "missing open returns -1");
    SssvSnapSink no_write = MakeSink(&invalid);
    no_write.write_line = nullptr;
    Check(sssv_snap_observer_run(&no_write, &cfg, "b", "r", "/p") == -1,
          "missing write_line returns -1");
    SssvSnapSink no_close = MakeSink(&invalid);
    no_close.close = nullptr;
    Check(sssv_snap_observer_run(&no_close, &cfg, "b", "r", "/p") == -1,
          "missing close returns -1");
    Check(sssv_snap_observer_run(&sink, &cfg, "b", "r", nullptr) == -1,
          "null path returns -1");
    Check(sssv_snap_observer_run(&sink, &cfg, "b", "r", "") == -1,
          "empty path returns -1");
    Check(invalid.opens == 0 && invalid.closes == 0, "invalid args never open sink");

    Check(sssv_snap_stage_count() == 140, "stage count pinned");
    Check(std::strcmp(sssv_snap_stage_name(0), "none") == 0,
          "stage NONE name");
    bool all_stage_names = true;
    auto check_stages = [&](uint32_t first, uint32_t last) {
        for (uint32_t stage = first; stage <= last; ++stage) {
            if (std::strcmp(sssv_snap_stage_name(stage), "unknown") == 0) {
                all_stage_names = false;
            }
        }
    };
    check_stages(1, 40);
    check_stages(80, 84);
    check_stages(90, 107);
    check_stages(110, 116);
    check_stages(120, 123);
    check_stages(130, 139);
    Check(all_stage_names, "every defined stage code has a name");
    bool all_owner_names = true;
    for (uint32_t owner = 0; owner < SSSV_SNAP_OWNER_COUNT; ++owner) {
        if (std::strcmp(sssv_snap_owner_name(owner), "unknown") == 0) {
            all_owner_names = false;
        }
    }
    Check(all_owner_names && std::strcmp(sssv_snap_owner_name(99), "unknown") == 0,
          "owner names cover known owners and reject unknown");

    /* publish_job preserves loop; LUS main hook preserves loop/job. */
    /* Staged guest checkpoint: guestf for frame/script/entity/etc and guestc
       for GUEST_SYNC; v0..v7 and loop are emitted in order. */
    sssv_snap_reset();
    sssv_native_diag_guest_checkpoint(SSSV_SNAP_STAGE_GUEST_SCRIPT, 0u, 123ull,
                                      10, 20, 30, 40, 50, 60, 70, 80);
    FakeSink checkpoint_frame_fake;
    int checkpoint_frame_rc = 0;
    RunStopped(&cfg, "b", "r", "/p", &checkpoint_frame_fake,
               &checkpoint_frame_rc);
    Check(checkpoint_frame_rc == 0 && checkpoint_frame_fake.lines.size() == 1,
          "guest checkpoint frame capture produced one stopped line");
    if (!checkpoint_frame_fake.lines.empty()) {
        const std::string guest =
            OwnerSegment(checkpoint_frame_fake.lines[0], "guestf");
        Check(Contains(guest, "guest.script/point") &&
                  Contains(guest, "loop=123") &&
                  Contains(guest, "v=10,20,30,40,50,60,70,80"),
              "guest frame checkpoint maps stage/loop/v0..v7");
    }
    sssv_snap_reset();
    sssv_native_diag_guest_checkpoint(SSSV_SNAP_STAGE_GUEST_SYNC, 1u, 9ull,
                                      1, 2, 3, 4, 5, 6, 7, 8);
    FakeSink checkpoint_ctrl_fake;
    int checkpoint_ctrl_rc = 0;
    RunStopped(&cfg, "b", "r", "/p", &checkpoint_ctrl_fake, &checkpoint_ctrl_rc);
    Check(checkpoint_ctrl_rc == 0 && checkpoint_ctrl_fake.lines.size() == 1,
          "guest checkpoint ctrl capture produced one stopped line");
    if (!checkpoint_ctrl_fake.lines.empty()) {
        const std::string ctrl =
            OwnerSegment(checkpoint_ctrl_fake.lines[0], "guestc");
        Check(Contains(ctrl, "guest.sync/enter") && Contains(ctrl, "loop=9") &&
                  Contains(ctrl, "v=1,2,3,4,5,6,7,8"),
              "guest ctrl checkpoint maps to guestc with enter phase");
    }

    sssv_snap_reset();
    SssvSnapValues job_values = Values(9, 1, 0, 0);
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_MAIN_LOOP_TOP,
                      SSSV_SNAP_PHASE_POINT, &job_values);
    sssv_snap_publish_job(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_TASK,
                          SSSV_SNAP_PHASE_POINT, 12, 3, 4);
    sssv_native_diag_lus_stage(SSSV_SNAP_OWNER_LUS_SHADER, 112, 1, 55, 768);
    sssv_native_diag_guest_state(1u, 0u, 77u, 36, 2, 5, 6, 7, 8, 9, 10, 11, 12);
    FakeSink hook_fake;
    int hook_rc = 0;
    RunStopped(&cfg, "b", "r", "/p", &hook_fake, &hook_rc);
    Check(hook_rc == 0 && hook_fake.lines.size() == 1,
          "hook mapping capture produced one stopped line");
    if (!hook_fake.lines.empty()) {
        const std::string& line = hook_fake.lines[0];
        const std::string main = OwnerSegment(line, "main");
        Check(Contains(main, "gfx.task/point") && Contains(main, "loop=9") &&
                  Contains(main, "job=12") && Contains(main, "v=3,4"),
              "publish_job preserves loop and writes job/scalars");
        const std::string shader = OwnerSegment(line, "shaderw");
        Check(Contains(shader, "lus.shader_compile/enter") &&
                  Contains(shader, "v=55,768"),
              "LUS shader hook maps owner/stage/phase/values");
        const std::string guest = OwnerSegment(line, "guestf");
        Check(Contains(guest, "guest.overlay_frame/point") &&
                  Contains(guest, "loop=77") &&
                  Contains(guest, "v=1,0,77,36,2,5,6,7,8,9,10,11,12"),
              "guest frame hook maps source/event/frame and v[0..12]");
    }
    /* New LUS stage codes map to named snapshot stages. */
    sssv_snap_reset();
    SssvSnapValues late_values = Values(9, 12, 0, 0);
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_MAIN_LOOP_TOP,
                      SSSV_SNAP_PHASE_POINT, &late_values);
    sssv_native_diag_lus_stage(SSSV_SNAP_OWNER_MAIN, 83, 1, 0x1234LL, 0x5678LL);
    FakeSink cmd_fake;
    int cmd_rc = 0;
    RunStopped(&cfg, "b", "r", "/p", &cmd_fake, &cmd_rc);
    Check(cmd_rc == 0 && cmd_fake.lines.size() == 1 &&
              Contains(OwnerSegment(cmd_fake.lines[0], "main"),
                       "lus.interp_command/enter") &&
              Contains(OwnerSegment(cmd_fake.lines[0], "main"),
                       "v=4660,22136"),
          "InterpCommand stage maps to snapshot with w0/w1 payload");
    sssv_snap_reset();
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_MAIN_LOOP_TOP,
                      SSSV_SNAP_PHASE_POINT, &late_values);
    sssv_native_diag_lus_stage(SSSV_SNAP_OWNER_MAIN, 107, 1, 1, 0);
    FakeSink wake_fake;
    int wake_rc = 0;
    RunStopped(&cfg, "b", "r", "/p", &wake_fake, &wake_rc);
    Check(wake_rc == 0 && wake_fake.lines.size() == 1 &&
              Contains(OwnerSegment(wake_fake.lines[0], "main"),
                       "lus.deko_wait_idle/enter"),
          "DekoWaitIdle stage maps to named snapshot stage");

    sssv_snap_reset();
    SssvSnapValues lus_values = Values(9, 12, 0, 0);
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_MAIN_LOOP_TOP,
                      SSSV_SNAP_PHASE_POINT, &lus_values);
    sssv_native_diag_lus_stage(SSSV_SNAP_OWNER_MAIN, 80, 1, 3, 4);
    FakeSink lus_fake;
    RunStopped(&cfg, "b", "r", "/p", &lus_fake, &hook_rc);
    Check(hook_rc == 0 && !lus_fake.lines.empty() &&
              Contains(OwnerSegment(lus_fake.lines[0], "main"),
                       "lus.interp_startframe/enter") &&
              Contains(OwnerSegment(lus_fake.lines[0], "main"), "loop=9") &&
              Contains(OwnerSegment(lus_fake.lines[0], "main"), "job=12") &&
              Contains(OwnerSegment(lus_fake.lines[0], "main"), "v=3,4"),
          "LUS main hook preserves loop/job and maps enter phase");

    struct GuestCase {
        unsigned source;
        unsigned event;
        const char* owner;
        const char* stage_phase;
    };
    const GuestCase cases[] = {
        {1, 1, "guestf", "guest.intro_exit/point"},
        {2, 0, "guestc", "guest.ctrl_loop/point"},
        {2, 1, "guestc", "guest.overlay_load/enter"},
        {2, 2, "guestc", "guest.overlay_load/return"},
    };
    for (const GuestCase& c : cases) {
        sssv_snap_reset();
        sssv_native_diag_guest_state(c.source, c.event, 3u, 0, 0, 0, 0, 0, 0,
                                     0, 0, 0, 0);
        FakeSink gfake;
        int grc = 0;
        RunStopped(&cfg, "b", "r", "/p", &gfake, &grc);
        Check(grc == 0 && !gfake.lines.empty() &&
                  Contains(OwnerSegment(gfake.lines[0], c.owner), c.stage_phase),
              "guest hook mapping for source/event case");
    }

    /* Out-of-range owner publish is ignored and does not touch generation. */
    sssv_snap_reset();
    const uint64_t gen_before = sssv_snap_generation();
    const SssvSnapOwner bogus = static_cast<SssvSnapOwner>(99);
    sssv_snap_publish(bogus, 1, 0, nullptr);
    sssv_snap_publish_job(bogus, 1, 0, 1, 0, 0);
    Check(sssv_snap_generation() == gen_before, "out-of-range owner ignored");
    sssv_snap_note_presented();
    sssv_snap_note_sched_done(1);
    Check(sssv_snap_generation() == gen_before + 2 &&
              sssv_snap_presented_count() == 1 &&
              sssv_snap_sched_done_count() == 1,
          "counters and generation accessors updated by note hooks");

    /* Header sanitization replaces '=', newline and control bytes. */
    sssv_snap_reset();
    FakeSink san;
    RunStopped(&cfg, "b=x\ny\tz", "run=1\n2", "/p", &san, &hook_rc);
    Check(hook_rc == 0 && Contains(san.header, "BUILD=b_x_y_z") &&
              Contains(san.header, "RUN=run_1_2") &&
              !Contains(san.header, "BUILD=b=x"),
          "header sanitizes build/run injection characters");
}

void TestLateStageLastReturnMetricsAndDetail() {
    /* ENTER/RETURN/POINT distinction and last-returned-stage preservation. */
    sssv_snap_reset();
    SssvSnapValues first = Values(4, 9, 11, 12);
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GAME_RUN_FRAME,
                      SSSV_SNAP_PHASE_ENTER, &first);
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GAME_RUN_FRAME,
                      SSSV_SNAP_PHASE_RETURN, &first);
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_FENCE_WAIT,
                      SSSV_SNAP_PHASE_ENTER, &first);
    Check(sssv_snap_metric_get(SSSV_SNAP_METRIC_GFX_ACCEPTED) == 0,
          "metric getter starts zero");
    sssv_snap_metric_add(SSSV_SNAP_METRIC_GFX_ACCEPTED, 3);
    sssv_snap_metric_set(SSSV_SNAP_METRIC_XFER_PACKETS, 77);
    sssv_snap_metric_add(SSSV_SNAP_METRIC_GFX_ACCEPTED, 2);
    Check(sssv_snap_metric_get(SSSV_SNAP_METRIC_GFX_ACCEPTED) == 5 &&
              sssv_snap_metric_get(SSSV_SNAP_METRIC_XFER_PACKETS) == 77,
          "metric add/set/get behave independently");
    sssv_snap_metric_set(SSSV_SNAP_METRIC_COUNT, 9);
    sssv_snap_metric_add(SSSV_SNAP_METRIC_COUNT, 9);
    Check(sssv_snap_metric_get(SSSV_SNAP_METRIC_COUNT) == 0 &&
              sssv_snap_metric_get(static_cast<SssvSnapMetric>(999)) == 0,
          "out-of-range metric ignored");

    sssv_native_diag_guest_state(1u, 0u, 99u, 1, 2, 0, 0, 0, 0, 0, 0, 0, 28);
    sssv_native_diag_guest_checkpoint(SSSV_SNAP_STAGE_GUEST_GAMEPLAY, 0u, 99ull,
                                      4500, 7, 28, 2, 61, 0, 0, 0);
    sssv_native_diag_guest_checkpoint(SSSV_SNAP_STAGE_GUEST_WORLD, 0u, 0ull,
                                      1, 123, 6000, 45, 2000, 24, 0, 0);

    SssvSnapConfig cfg = FastConfig();
    FakeSink fake;
    int rc = 0;
    RunStopped(&cfg, "build-late", "run-late", "/p", &fake, &rc);
    Check(rc == 0 && fake.lines.size() == 1,
          "late-stage capture produced one stopped line");
    if (!fake.lines.empty()) {
        const std::string& line = fake.lines[0];
        const std::string main = OwnerSegment(line, "main");
        Check(Contains(main, "lus.deko_fence_wait/enter"),
              "current entered stage preserved");
        Check(Contains(main, "lr=main.game_run_frame@"),
              "last returned stage preserved after a later enter");
        Check(Contains(main, "loop=4") && Contains(main, "job=9"),
              "entered stage carries loop/job correlation");
        const std::string guestf = OwnerSegment(line, "guestf");
        Check(Contains(guestf, "guest.world/point") &&
                  Contains(guestf, "job=99"),
              "guest world checkpoint maps to guestf with current guest frame");
        Check(Contains(line, "m=acc:5,tr:0,ex:0,rj:0,dr:0,xp:77"),
              "compact metrics block includes correlated renderer counters");
    }

    /* Late activation after earlier rendered jobs + simulated blocking op. */
    sssv_snap_reset();
    SssvSnapConfig live_cfg = FastConfig();
    live_cfg.heartbeat_ms = 100000;
    live_cfg.stall_threshold_ms = 20;
    live_cfg.stall_repeat_ms = 20;
    FakeSink live;
    SssvSnapSink live_sink = MakeSink(&live);
    int live_rc = 0;
    std::thread observer([&] {
        live_rc = sssv_snap_observer_run(&live_sink, &live_cfg, "b", "r", "/p");
    });
    Check(WaitOpen(live), "late-stage observer opens");
    SssvSnapValues early = Values(1, 1, 1, 1);
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_RENDER,
                      SSSV_SNAP_PHASE_ENTER, &early);
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_RENDER,
                      SSSV_SNAP_PHASE_RETURN, &early);
    WaitFor(live, [](const FakeSink& f) {
        return CountContaining(f.lines, "main=gfx.render/") >= 1;
    });
    /* Simulated blocking operation after many frames: late stage stays entered. */
    SssvSnapValues late = Values(200, 199, 0x1234, 0x5678);
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_INTERP_COMMAND,
                      SSSV_SNAP_PHASE_ENTER, &late);
    bool saw_late_stall = WaitFor(live, [](const FakeSink& f) {
        for (const std::string& line : f.lines) {
            const std::string main = OwnerSegment(line, "main");
            if (Contains(line, "stalled=1") &&
                Contains(main, "lus.interp_command/enter") &&
                Contains(main, "lr=gfx.render@") &&
                Contains(main, "job=199") &&
                Contains(main, "v=4660,22136")) {
                return true;
            }
        }
        return false;
    }, 5000);
    Check(saw_late_stall,
          "late-stage entered op preserved while blocked with last-return evidence");
    /* Guest/graphics frame and job correlation in the same late record. */
    WaitFor(live, [](const FakeSink& f) {
        return CountContaining(f.lines, "main=lus.interp_command/enter") >= 1;
    });
    StopAndJoin(observer);
    Check(live_rc == 0 && live.closes == 1,
          "late-stage observer closes once on stop");
    Check(!live.lines.empty() && Contains(live.lines.back(), "stopped=1") &&
              Contains(live.lines.back(), "lus.interp_command/enter"),
          "stopped line preserves the late entered stage");

    /* Reset clears metrics and per-slot last-return state. */
    sssv_snap_reset();
    Check(sssv_snap_metric_get(SSSV_SNAP_METRIC_GFX_ACCEPTED) == 0,
          "snapshot reset clears metrics");
    FakeSink after_reset;
    int after_rc = 0;
    RunStopped(&cfg, "b", "r", "/p", &after_reset, &after_rc);
    Check(after_rc == 0 && after_reset.lines.size() == 1 &&
              !Contains(after_reset.lines[0], "lr=") &&
              Contains(after_reset.lines[0], "main=never"),
          "snapshot reset clears slot history");
}

void WaitStatus(const std::function<bool(const SssvSnapStatus&)>& pred,
                int timeout_ms = 3000) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    SssvSnapStatus status{};
    while (std::chrono::steady_clock::now() < deadline) {
        if (sssv_snap_status_read(&status) && pred(status)) {
            return;
        }
        SleepMs(1);
    }
}

void TestStatusReporting() {
    /* Invalid configuration: core -1, no open/close, config operation. */
    sssv_snap_reset();
    sssv_snap_status_reset();
    Check(sssv_snap_observer_run(nullptr, nullptr, "b", "r", "/p") == -1,
          "status invalid config returns -1");
    SssvSnapStatus status{};
    Check(sssv_snap_status_read(&status) == 1, "status readable after reset");
    Check(status.version == 1 && status.observer_done == 1 &&
              status.core_rc == -1 &&
              status.failed_operation == SSSV_SNAP_OPERATION_CONFIG &&
              status.records == 0 && status.open_state == SSSV_SNAP_OPEN_PENDING,
          "status records invalid configuration result");
    Check(sssv_snap_status_format(&status, nullptr, 0) == 0,
          "status format rejects null output");

    /* Open failure: core -2, operation open, no records/close. */
    FakeSink open_fake;
    open_fake.open_rc = 9;
    SssvSnapSink open_sink = MakeSink(&open_fake);
    SssvSnapConfig cfg = FastConfig();
    sssv_snap_reset();
    sssv_snap_status_reset();
    Check(sssv_snap_observer_run(&open_sink, &cfg, "b", "r", "/p") == -2,
          "status open failure returns -2");
    Check(sssv_snap_status_read(&status) == 1 && status.observer_done == 1 &&
              status.core_rc == -2 &&
              status.failed_operation == SSSV_SNAP_OPERATION_OPEN &&
              status.first_record_state == SSSV_SNAP_FIRST_RECORD_PENDING &&
              status.records == 0u,
          "status separates observer open completion");

    /* First and later line failures. */
    sssv_snap_reset();
    sssv_snap_status_reset();
    FakeSink first_fake;
    first_fake.write_fail_after = 0;
    SssvSnapSink first_sink = MakeSink(&first_fake);
    Check(sssv_snap_observer_run(&first_sink, &cfg, "b", "r", "/p") == -3,
          "status first line failure returns -3");
    Check(sssv_snap_status_read(&status) == 1 &&
              status.first_record_state == SSSV_SNAP_FIRST_RECORD_FAILED &&
              status.records == 0u &&
              status.failed_operation == SSSV_SNAP_OPERATION_FIRST_RECORD &&
              status.core_rc == -3,
          "status distinguishes first line failure");

    sssv_snap_reset();
    sssv_snap_status_reset();
    FakeSink later_fake;
    later_fake.write_fail_after = 1;
    SssvSnapSink later_sink = MakeSink(&later_fake);
    int later_rc = 0;
    std::thread later_thread([&] {
        later_rc = sssv_snap_observer_run(&later_sink, &cfg, "b", "r", "/p");
    });
    WaitStatus([](const SssvSnapStatus& s) {
        return s.observer_done != 0u && s.core_rc == -3;
    });
    later_thread.join();
    Check(later_rc == -3, "status later line failure returns -3");
    Check(sssv_snap_status_read(&status) == 1 &&
              status.first_record_state == SSSV_SNAP_FIRST_RECORD_OK &&
              status.records == 1u &&
              status.failed_operation == SSSV_SNAP_OPERATION_LATER_RECORD &&
              status.core_rc == -3,
          "status preserves first successful record on later failure");

    /* A successful first record is visible while the observer is running. */
    sssv_snap_reset();
    sssv_snap_status_reset();
    FakeSink live_fake;
    SssvSnapSink live_sink = MakeSink(&live_fake);
    SssvSnapConfig live_cfg = FastConfig();
    live_cfg.heartbeat_ms = 100000;
    live_cfg.stall_threshold_ms = 100000;
    live_cfg.stall_repeat_ms = 100000;
    int live_rc = 0;
    std::thread live_thread([&] {
        live_rc = sssv_snap_observer_run(&live_sink, &live_cfg, "b", "r", "/p");
    });
    WaitStatus([](const SssvSnapStatus& s) {
        return s.first_record_state == SSSV_SNAP_FIRST_RECORD_OK &&
               s.records >= 1u;
    });
    SssvSnapStatus live_status{};
    Check(sssv_snap_status_read(&live_status) == 1 &&
              live_status.observer_entered == 0u &&
              live_status.observer_done == 0u &&
              live_status.first_record_state == SSSV_SNAP_FIRST_RECORD_OK &&
              live_status.records >= 1u,
          "successful first record visible before observer exit");
    StopAndJoin(live_thread);
    Check(live_rc == 0 &&
              sssv_snap_status_read(&status) == 1 &&
              status.observer_done == 1u && status.core_rc == 0 &&
              status.records >= 2u &&
              status.first_record_state == SSSV_SNAP_FIRST_RECORD_OK,
          "status reports clean observer completion and record count");
    char formatted[512];
    Check(sssv_snap_status_format(&status, formatted, sizeof(formatted)) == 1 &&
              Contains(formatted, "done=1") &&
              Contains(formatted, "core_rc=0") &&
              Contains(formatted, "first=ok") &&
              Contains(formatted, "records="),
          "status formatter includes lifecycle and record fields");
    char tiny[8];
    Check(sssv_snap_status_format(&status, tiny, sizeof(tiny)) == 0,
          "status formatter rejects truncated output");
    Check(sssv_snap_status_read(nullptr) == 0,
          "status read rejects null output");
    SssvSnapStatus synthetic{};
    synthetic.version = 1;
    synthetic.core_rc = 0;
    synthetic.first_failure_rc = 0x1004u;
    synthetic.first_failure_op = 5u;
    synthetic.last_failure_rc = 0x1007u;
    synthetic.last_failure_op = 6u;
    synthetic.final_flush_rc = 0x1007u;
    char raw_line[512];
    Check(sssv_snap_status_format(&synthetic, raw_line, sizeof(raw_line)) == 1 &&
              Contains(raw_line, "first_failure_rc=0x00001004") &&
              Contains(raw_line, "first_failure_op=5") &&
              Contains(raw_line, "last_failure_rc=0x00001007") &&
              Contains(raw_line, "final_flush_rc=0x00001007"),
          "status formatter includes raw failure and flush fields");

    /* Stopped line as the very first record failure (records == 0). */
    sssv_snap_reset();
    sssv_snap_status_reset();
    FakeSink stop_first_fake;
    stop_first_fake.write_fail_after = 0;
    SssvSnapSink stop_first_sink = MakeSink(&stop_first_fake);
    int stop_first_rc = 0;
    RunStopped(&cfg, "b", "r", "/p", &stop_first_fake, &stop_first_rc);
    Check(stop_first_rc == -3 && stop_first_fake.closes == 1 &&
              sssv_snap_status_read(&status) == 1 &&
              status.records == 0u &&
              status.first_record_state == SSSV_SNAP_FIRST_RECORD_FAILED &&
              status.failed_operation == SSSV_SNAP_OPERATION_FINAL_RECORD,
          "status identifies stopped-line failure before any record");

    /* Byte cap smaller than the first line: core 0, limit hit, no records
       and no false record failure. */
    sssv_snap_reset();
    sssv_snap_status_reset();
    FakeSink byte_fake;
    SssvSnapConfig byte_cfg = FastConfig();
    byte_cfg.max_bytes = 60;
    int byte_rc = 0;
    RunStopped(&byte_cfg, "b", "r", "/p", &byte_fake, &byte_rc);
    Check(byte_rc == 0 && byte_fake.closes == 1 &&
              sssv_snap_status_read(&status) == 1 &&
              status.observer_done == 1u && status.core_rc == 0 &&
              status.limit_hit == 1u && status.records == 0u &&
              status.first_record_state == SSSV_SNAP_FIRST_RECORD_PENDING &&
              status.first_failure_rc == 0u,
          "status reports byte cap before first record without false failure");

    /* Final stopped-line failure keeps final-record operation and count. */
    sssv_snap_reset();
    sssv_snap_status_reset();
    FakeSink stop_fake;
    SssvSnapSink stop_sink = MakeSink(&stop_fake);
    SssvSnapConfig slow = FastConfig();
    slow.heartbeat_ms = 100000;
    slow.stall_threshold_ms = 100000;
    slow.stall_repeat_ms = 100000;
    int stop_rc = 0;
    std::thread stop_thread([&] {
        stop_rc = sssv_snap_observer_run(&stop_sink, &slow, "b", "r", "/p");
    });
    WaitWrites(stop_fake, 1);
    {
        std::lock_guard<std::mutex> lock(stop_fake.mu);
        stop_fake.write_fail_after = 1;
    }
    StopAndJoin(stop_thread);
    Check(stop_rc == -3 &&
              sssv_snap_status_read(&status) == 1 &&
              status.records == 1u && status.core_rc == -3 &&
              status.failed_operation == SSSV_SNAP_OPERATION_FINAL_RECORD,
          "status identifies final stopped-line failure");

    /* Record cap sets limit_hit, still completes rc 0 and closes once. */
    sssv_snap_reset();
    sssv_snap_status_reset();
    FakeSink cap_fake;
    SssvSnapSink cap_sink = MakeSink(&cap_fake);
    SssvSnapConfig cap_cfg = FastConfig();
    cap_cfg.sample_interval_ms = 1;
    cap_cfg.min_write_interval_ms = 1;
    cap_cfg.heartbeat_ms = 1;
    cap_cfg.max_records = 1;
    int cap_rc = 0;
    std::thread cap_thread([&] {
        cap_rc = sssv_snap_observer_run(&cap_sink, &cap_cfg, "b", "r", "/p");
    });
    WaitStatus([](const SssvSnapStatus& s) { return s.limit_hit == 1u; });
    StopAndJoin(cap_thread);
    Check(cap_rc == 0 &&
              sssv_snap_status_read(&status) == 1 &&
              status.limit_hit == 1u && status.records == 1u &&
              status.core_rc == 0 && cap_fake.closes == 1 &&
              !Contains(Join(cap_fake.lines), "stopped=1"),
          "status reports record cap and single close");

    /* Coherent reads during concurrent publication. */
    sssv_snap_reset();
    sssv_snap_status_reset();
    FakeSink race_fake;
    SssvSnapSink race_sink = MakeSink(&race_fake);
    SssvSnapConfig race_cfg = FastConfig();
    race_cfg.sample_interval_ms = 1;
    race_cfg.min_write_interval_ms = 1;
    race_cfg.heartbeat_ms = 1;
    race_cfg.max_records = 64;
    int race_rc = 0;
    std::thread race_thread([&] {
        race_rc = sssv_snap_observer_run(&race_sink, &race_cfg, "b", "r", "/p");
    });
    std::atomic<bool> stop_reader{false};
    bool coherent = true;
    std::thread reader([&] {
        uint64_t last_records = 0;
        while (!stop_reader.load()) {
            SssvSnapStatus s{};
            if (sssv_snap_status_read(&s) != 1) {
                coherent = false;
                break;
            }
            if (s.records < last_records) coherent = false;
            if (s.first_record_state > 2u || s.open_state > 4u ||
                s.operation > 8u || s.failed_operation > 8u) {
                coherent = false;
            }
            if (s.first_record_state == SSSV_SNAP_FIRST_RECORD_OK &&
                s.records == 0u) {
                coherent = false;
            }
            if (s.first_failure_rc != 0u && s.first_failure_op == 0u) {
                coherent = false;
            }
            last_records = s.records;
        }
    });
    SleepMs(15);
    StopAndJoin(race_thread);
    stop_reader.store(true);
    reader.join();
    Check(race_rc == 0 && coherent,
          "status snapshot reads remain coherent during publication");
}

}  // namespace

/* Platform time hooks used by native_snapshot.cpp (host implementation). */
extern "C" uint64_t sssv_snapshot_tick_ns(void) {
    return NowNs();
}

extern "C" void sssv_snapshot_sleep_ms(uint32_t ms) {
    SleepMs(ms);
}

int main() {
    TestPositiveAndCleanShutdown();
    TestBlockedMainThreadWithOtherOwner();
    TestStalledGuest();
    TestFailedSink();
    TestBoundedOutput();
    TestCoherentConcurrentPublication();
    TestContractBasicsAndHooks();
    TestLateStageLastReturnMetricsAndDetail();
    TestStatusReporting();
    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
