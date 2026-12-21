#include <cstdint>
#include <cstdio>
#include <cstring>

#include "audio_bridge.h"
#include "audio_ai.h"
#include "sssvnx_mods.h"

/* Fake SDK audio bridge surface. */
static int32_t g_buffered = 0;
static uint64_t g_play_calls = 0;
static uint64_t g_play_frames = 0;
static uint32_t g_play_limits = 0;
static int g_audio_failures = 0;
static SssvAudioAiHooks g_hooks{};

extern "C" int32_t AudioPlayerBuffered(void) { return g_buffered; }
extern "C" int32_t AudioPlayerGetDesiredBuffered(void) { return 3200; }
extern "C" int32_t GetNumAudioChannels(void) { return 2; }
extern "C" void AudioPlayerPlayFrame(const uint8_t* /*buffer*/, size_t size) {
    ++g_play_calls;
    g_play_frames += size / 4u;
    g_buffered += (int32_t)(size / 4u);
    if (g_play_limits != 0u && g_buffered > (int32_t)g_play_limits) {
        ++g_audio_failures;
    }
}

extern "C" void sssv_audio_ai_reset(void) {}
extern "C" void sssv_audio_ai_bind(const SssvAudioAiHooks* hooks) {
    if (hooks == nullptr) {
        std::memset(&g_hooks, 0, sizeof(g_hooks));
    } else {
        g_hooks = *hooks;
    }
}
extern "C" void sssv_audio_fail(const char*) { ++g_audio_failures; }

static int g_checks;
static int g_failures;
static void check(bool cond, const char* what) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}

static int submit(uint32_t frames) {
    static int16_t pcm[4096];
    uint32_t accepted = 0;
    const int rc = g_hooks.submit(g_hooks.user, pcm, frames, &accepted);
    return rc == 0 && accepted == frames ? 0 : -1;
}

int main() {
    SssvModsSnapshot mods{};
    mods.title_buttons = SSSV_MODS_TITLE_PLUS_ONLY;
    mods.startup_skip = SSSV_MODS_SKIP_ORIGINAL;
    mods.animal_detail = SSSV_MODS_DETAIL_ORIGINAL;
    mods.fast_forward_rate = SSSV_MODS_FF_2X;
    mods.fast_forward_mode = SSSV_MODS_FF_MODE_HELD;
    mods.fast_forward_binding = SSSV_MODS_FF_BIND_MINUS;
    sssv_native_mods_fast_forward_reset();
    sssv_native_mods_set_snapshot(&mods);
    sssv_native_audio_bridge_init();
    check(g_hooks.submit != nullptr && g_hooks.now_ns != nullptr,
          "bridge binds AI hooks");

    g_buffered = 0;
    g_play_limits = 6000;
    check(submit(512) == 0, "normal submit accepted");
    check(g_play_calls == 1 && g_play_frames == 512 && g_buffered == 512,
          "normal PCM reaches SDK player");

    sssv_native_mods_fast_forward_input(0, 0);
    sssv_native_mods_fast_forward_input(1, 0);
    check(sssv_native_mods_fast_forward_speed() == 2, "fast forward active 2x");
    g_play_calls = 0;
    g_play_frames = 0;
    for (int i = 0; i < 40; ++i) {
        check(submit(1024) == 0, "fast-forward submit accepted");
    }
    check(g_play_calls == 0 && g_play_frames == 0,
          "fast-forward discards PCM instead of feeding SDK queue");
    check(g_buffered <= 6000 && g_audio_failures == 0,
          "fast-forward keeps SDK queue bounded");
    check(sssv_native_mods_fast_forward_speed() == 2,
          "fast-forward remains active");

    sssv_native_mods_fast_forward_input(0, 1);
    check(sssv_native_mods_fast_forward_speed() == 1,
          "cancel returns immediately to 1x");
    g_buffered = 0;
    g_play_calls = 0;
    g_play_frames = 0;
    check(submit(512) == 0, "normal submit after fast forward accepted");
    check(g_play_calls == 1 && g_play_frames == 512,
          "normal audio path resumes immediately at 1x");

    g_buffered = 6000;
    check(submit(512) != 0, "normal queue-full gate still fails closed");
    sssv_native_audio_bridge_shutdown();
    sssv_native_audio_bridge_report();
    if (g_failures == 0) {
        std::printf("RESULT: PASS checks=%d failures=0\n", g_checks);
        return 0;
    }
    std::printf("RESULT: FAIL checks=%d failures=%d\n", g_checks, g_failures);
    return 1;
}
