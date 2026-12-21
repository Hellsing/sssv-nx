/*
 * Thin bridge between the SSSV-NX native audio runtime and the existing MIT
 * libultraship-nx AudioPlayerPlayFrame/SDLAudioPlayer path.
 *
 * The SDK device is configured at 32000 Hz stereo signed 16-bit by
 * lus_platform.cpp. This bridge binds the AI timing hooks, submits completed
 * PCM buffers only below the SDK's documented 6000-frame DoPlay gate, and
 * records accepted/deferred submissions plus queue depth.
 */
#include <cstdio>
#include <cstdint>
#include <chrono>
#include <mutex>

#include <libultraship/bridge/audiobridge.h>
#include "audio_ai.h"
#include "audio_bridge.h"
#include "sssvnx_audio_hooks.h"
#include "sssvnx_mods.h"

namespace {

int g_bridge_enabled = 0;
uint64_t g_submit_calls = 0;
uint64_t g_submit_frames = 0;
uint64_t g_accepted_frames = 0;
uint64_t g_rejected_frames = 0;
uint64_t g_skipped_frames = 0;
uint64_t g_skipped_buffers = 0;
uint64_t g_ff_discarded_frames = 0;
uint64_t g_errors = 0;
int32_t g_queue_last = 0;
int32_t g_queue_min = 0;
int32_t g_queue_max = 0;
int32_t g_desired_last = 0;
int32_t g_channels_last = 0;
int g_queue_seen = 0;
std::mutex g_bridge_mutex;

uint64_t bridge_now_ns(void* /*user*/) {
    using namespace std::chrono;
    const auto now = steady_clock::now().time_since_epoch();
    return static_cast<uint64_t>(duration_cast<nanoseconds>(now).count());
}

int bridge_submit(void* /*user*/, const int16_t* pcm, uint32_t frames,
                  uint32_t* accepted_frames) {
    std::lock_guard<std::mutex> lock(g_bridge_mutex);
    ++g_submit_calls;
    if (accepted_frames != nullptr) {
        *accepted_frames = 0;
    }
    if (!g_bridge_enabled) {
        ++g_errors;
        g_rejected_frames += frames;
        return -1;
    }
    if (pcm == nullptr || frames == 0 || frames > 4096) {
        ++g_errors;
        g_rejected_frames += frames;
        sssv_audio_fail("bridge-buffer-invalid");
        return -1;
    }
    const size_t bytes = static_cast<size_t>(frames) * 4u;
    const int32_t buffered_before = AudioPlayerBuffered();
    const int32_t desired = AudioPlayerGetDesiredBuffered();
    const int32_t channels = GetNumAudioChannels();
    g_desired_last = desired;
    g_channels_last = channels;
    if (!g_queue_seen || buffered_before < g_queue_min) {
        g_queue_min = buffered_before;
    }
    if (!g_queue_seen || buffered_before > g_queue_max) {
        g_queue_max = buffered_before;
    }
    g_queue_seen = 1;
    if (sssv_native_mods_fast_forward_speed() > 1) {
        /* Temporary fast-forward audio policy: accept and discard the game's
           PCM while accelerated so the 6000-frame SDK queue never backs up.
           The SDK queue drains naturally; normal audio and user volumes
           resume immediately at 1x. */
        g_submit_frames += frames;
        g_ff_discarded_frames += frames;
        g_accepted_frames += frames;
        g_queue_last = buffered_before;
        if (accepted_frames != nullptr) {
            *accepted_frames = frames;
        }
        return 0;
    }
    /* SDLAudioPlayer::DoPlay silently discards any buffer when Buffered() >=
       6000 frames. Diagnose that gate instead of counting it as submitted. */
    if (buffered_before >= 6000) {
        ++g_skipped_buffers;
        g_skipped_frames += frames;
        g_rejected_frames += frames;
        sssv_audio_fail("sdk-queue-full");
        return -1;
    }
    if (channels != 2) {
        ++g_errors;
        g_rejected_frames += frames;
        sssv_audio_fail("sdk-channels");
        return -1;
    }
    g_submit_frames += frames;
    AudioPlayerPlayFrame(reinterpret_cast<const uint8_t*>(pcm), bytes);
    const int32_t buffered_after = AudioPlayerBuffered();
    g_queue_last = buffered_after;
    if (buffered_after > g_queue_max) {
        g_queue_max = buffered_after;
    }
    if (buffered_after < g_queue_min) {
        g_queue_min = buffered_after;
    }
    g_accepted_frames += frames;
    if (accepted_frames != nullptr) {
        *accepted_frames = frames;
    }
    return 0;
}

}  // namespace

extern "C" void sssv_native_audio_bridge_init(void) {
    std::lock_guard<std::mutex> lock(g_bridge_mutex);
    g_submit_calls = 0;
    g_submit_frames = 0;
    g_accepted_frames = 0;
    g_rejected_frames = 0;
    g_skipped_frames = 0;
    g_skipped_buffers = 0;
    g_ff_discarded_frames = 0;
    g_errors = 0;
    g_queue_last = 0;
    g_queue_min = 0;
    g_queue_max = 0;
    g_desired_last = 0;
    g_channels_last = 0;
    g_queue_seen = 0;
    sssv_audio_ai_reset();
    SssvAudioAiHooks hooks;
    hooks.now_ns = bridge_now_ns;
    hooks.submit = bridge_submit;
    hooks.user = nullptr;
    sssv_audio_ai_bind(&hooks);
    g_bridge_enabled = 1;
    std::printf("SSSV_NATIVE_AUDIO_BRIDGE state=enabled rate=32000 channels=2 "
                "format=s16 desired=%d\n",
                AudioPlayerGetDesiredBuffered());
    std::fflush(stdout);
}

extern "C" void sssv_native_audio_bridge_shutdown(void) {
    {
        /* Wait for any in-flight SDK submission before the context is reset. */
        std::lock_guard<std::mutex> lock(g_bridge_mutex);
        g_bridge_enabled = 0;
    }
    /* Unbind the AI submit/clock hooks before the SDK context is destroyed so
       no late submission can enter the bridge during teardown. */
    sssv_audio_ai_bind(nullptr);
}

extern "C" void sssv_native_audio_bridge_report(void) {
    std::lock_guard<std::mutex> lock(g_bridge_mutex);
    const int32_t buffered = g_bridge_enabled ? AudioPlayerBuffered() : g_queue_last;
    std::printf("SSSV_NATIVE_AUDIO_BRIDGE_REPORT enabled=%d submit_calls=%llu "
                "submit_frames=%llu accepted_frames=%llu rejected_frames=%llu "
                "skipped_buffers=%llu skipped_frames=%llu errors=%llu "
                "queue_last=%d queue_min=%d queue_max=%d desired=%d channels=%d "
                "ff_discarded_frames=%llu\n",
                g_bridge_enabled,
                (unsigned long long)g_submit_calls,
                (unsigned long long)g_submit_frames,
                (unsigned long long)g_accepted_frames,
                (unsigned long long)g_rejected_frames,
                (unsigned long long)g_skipped_buffers,
                (unsigned long long)g_skipped_frames,
                (unsigned long long)g_errors,
                (int)buffered, (int)g_queue_min, (int)g_queue_max,
                (int)g_desired_last, (int)g_channels_last,
                (unsigned long long)g_ff_discarded_frames);
    std::fflush(stdout);
}
