/*
 * Native graphics submission hook (M04A N05).
 *
 * The guest scheduler worker hands each OSScTask here. This file:
 *   1. accepts the task against the game's own task record (C bridge),
 *   2. translates the 8-byte GBI1 stream to 16-byte F3DGfx packets
 *      (gfx_translate),
 *   3. publishes one job to the renderer owner and waits for the consumer
 *      result,
 *   4. returns 0 only when the frame was actually executed, so the worker posts
 *      exactly one completion after the renderer is done with the frame.
 *
 * Fast3D and deko3d are only ever touched from the renderer owner (the main
 * thread that created the window). The worker never calls into libultraship.
 */

#include <cstdio>
#include <cstring>
#include <chrono>
#include <memory>
#include <thread>
#include <unordered_map>
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
#include <atomic>
#endif

#include <libultraship/libultraship.h>
#include <ship/Context.h>
#include <ship/window/MouseStateManager.h>
#include <ship/window/gui/Gui.h>
#include <fast/Fast3dWindow.h>
#include <fast/interpreter.h>
#include <fast/backends/gfx_rendering_api.h>

#include "controller_bridge.h"
#include "framebuffer_readback.h"
#include "framebuffer_sync.h"
#include "f3dex_accept.h"
#include "gfx_bridge.h"
#include "gfx_draw_stages.h"
#include "gfx_translate.h"
#include "hd_textures.h"
#include "run_state.h"
#include "sssv_native_gfx_task.h"
#include "sssvnx_scene_observe.h"
#include "sssvnx_widescreen.h"
#include "startup_diag.h"
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
#include "lus_diag_bridge.h"
#include "native_snapshot.h"
#endif

extern "C" {
#include "sssvnx_gfx_token.h"
}

#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
static std::atomic<int> g_sssvDiagInterpTraceFirstJob{1};
#endif

namespace {

constexpr size_t kArenaWords = 1u << 17; /* 1 MiB of 16-byte packets */
alignas(16) uint64_t g_arena[kArenaWords];

uint32_t g_accepted;
uint32_t g_translated;
uint32_t g_executed;
uint32_t g_presented;
uint32_t g_dropped;
uint32_t g_rejected;
uint64_t g_game_frames;
uint32_t g_sprite_draws;
uint32_t g_sprite_rects;
uint32_t g_sprite_frames;
uint32_t g_rects_max;
size_t g_arena_peak;
int g_last_microcode = -1;
int g_logged_microcode_transitions;
int g_logged_tasks;
uint32_t g_fb_sync_attempts;
uint32_t g_fb_sync_successes;
uint32_t g_fb_sync_failures;
bool g_fb_reported_success;
char g_fb_failure[160];

#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
extern "C" uint32_t sssv_native_gfx_diag_next_sequence(void);
constexpr int kDiagOverlay2MaxTrackedTasks = 8;
constexpr uint64_t kDiagDetailMinJobSequence = 8200u;
constexpr uint64_t kDiagDetailMaxJobSequence = 8400u;
std::atomic<int> g_diagOverlay2RemainingTasks{0};
std::atomic<int> g_diagOverlay2DoneSeq{-1};

/* Reserve one bounded tracking slot for the next submitted task. */
bool DiagOverlay2BeginTask() {
    int remaining = g_diagOverlay2RemainingTasks.load();
    while (remaining > 0 &&
           !g_diagOverlay2RemainingTasks.compare_exchange_weak(remaining, remaining - 1)) {
    }
    return remaining > 0;
}
#endif

void* ResolveToken(void* /*user*/, uint32_t token) {
    return sssvnx_gfx_resolve(token);
}

struct ReadbackContext {
    std::shared_ptr<Fast::Interpreter> interpreter_ref;
    Fast::GfxRenderingAPI* rapi = nullptr;
    int framebuffer_id = -1;
    const char* source_name = nullptr;
    uint32_t source_width = 0u;
    uint32_t source_height = 0u;
};

void ReadbackReason(char* reason, size_t reason_size, const char* text) {
    if (reason == nullptr || reason_size == 0u) {
        return;
    }
    std::snprintf(reason, reason_size, "%s", text != nullptr ? text : "");
}

/*
 * Renderer-owner target selection. The pinned SDK renders directly to the
 * swapchain (fb0) unless the window viewport differs from the renderer
 * resolution or MSAA is requested; in those cases the pure game image is in
 * mGameFb / mGameFbMsaaResolved. Dimensions are the actual target dimensions
 * used by StartFrame so ReadFramebufferToCPU never silently clamps them.
 */
int ReadbackQueryTarget(void* user, SssvFramebufferTarget* out,
                        char* reason, size_t reason_size) {
    ReadbackContext* ctx = static_cast<ReadbackContext*>(user);
    if (ctx == nullptr || out == nullptr) {
        ReadbackReason(reason, reason_size, "readback-context");
        return SSSV_FB_ERR;
    }
    if (g_game_frames == 0u) {
        ReadbackReason(reason, reason_size, "no-presented-frame");
        return SSSV_FB_ERR;
    }
    Ship::Context* context = Ship::Context::GetRawInstance();
    if (context == nullptr) {
        ReadbackReason(reason, reason_size, "no-context");
        return SSSV_FB_ERR;
    }
    auto window = std::dynamic_pointer_cast<Fast::Fast3dWindow>(context->GetWindow());
    if (window == nullptr) {
        ReadbackReason(reason, reason_size, "no-window");
        return SSSV_FB_ERR;
    }
    auto interpreter = window->GetInterpreterWeak().lock();
    if (interpreter == nullptr) {
        ReadbackReason(reason, reason_size, "no-interpreter");
        return SSSV_FB_ERR;
    }
    Fast::GfxRenderingAPI* rapi = interpreter->GetCurrentRenderingAPI();
    if (rapi == nullptr) {
        ReadbackReason(reason, reason_size, "no-renderer");
        return SSSV_FB_ERR;
    }
    const uint32_t view_w = interpreter->mCurDimensions.width;
    const uint32_t view_h = interpreter->mCurDimensions.height;
    if (view_w == 0u || view_h == 0u) {
        ReadbackReason(reason, reason_size, "zero-view-dimensions");
        return SSSV_FB_ERR;
    }
    const bool viewport_matches = interpreter->ViewportMatchesRendererResolution();
    const bool window_target =
        !interpreter->mRendersToFb ||
        (interpreter->mMsaaLevel > 1u && viewport_matches);
    int fb_id;
    uint32_t target_w;
    uint32_t target_h;
    uint32_t vp_x;
    uint32_t vp_y;
    uint32_t vp_w;
    uint32_t vp_h;
    const char* source_name;
    if (window_target) {
        fb_id = 0;
        target_w = interpreter->mGfxCurrentWindowDimensions.width;
        target_h = interpreter->mGfxCurrentWindowDimensions.height;
        if (target_w == 0u || target_h == 0u) {
            target_w = window->GetWidth();
            target_h = window->GetHeight();
        }
        vp_x = (uint32_t)interpreter->mGameWindowViewport.x;
        vp_y = (uint32_t)interpreter->mGameWindowViewport.y;
        vp_w = view_w;
        vp_h = view_h;
        source_name = "fb0";
    } else {
        fb_id = interpreter->mMsaaLevel > 1u ? interpreter->mGameFbMsaaResolved
                                             : interpreter->mGameFb;
        target_w = view_w;
        target_h = view_h;
        vp_x = 0u;
        vp_y = 0u;
        vp_w = target_w;
        vp_h = target_h;
        source_name = interpreter->mMsaaLevel > 1u ? "gamefb-msaa" : "gamefb";
    }
    if (fb_id < 0 || target_w == 0u || target_h == 0u) {
        ReadbackReason(reason, reason_size, "invalid-target-framebuffer");
        return SSSV_FB_ERR;
    }
    if (target_w > SSSV_NATIVE_FB_MAX_SOURCE_PIXELS ||
        target_h > SSSV_NATIVE_FB_MAX_SOURCE_PIXELS ||
        (uint64_t)target_w * target_h > SSSV_NATIVE_FB_MAX_SOURCE_PIXELS) {
        ReadbackReason(reason, reason_size, "source-too-large");
        return SSSV_FB_ERR;
    }
    if ((uint64_t)vp_x + vp_w > target_w ||
        (uint64_t)vp_y + vp_h > target_h) {
        ReadbackReason(reason, reason_size, "viewport-out-of-target");
        return SSSV_FB_ERR;
    }
    std::memset(out, 0, sizeof(*out));
    out->framebuffer_id = fb_id;
    out->source_width = target_w;
    out->source_height = target_h;
    out->view_width = view_w;
    out->view_height = view_h;
    out->viewport_x = vp_x;
    out->viewport_y = vp_y;
    out->viewport_width = vp_w;
    out->viewport_height = vp_h;
    ctx->interpreter_ref = interpreter;
    ctx->rapi = rapi;
    ctx->framebuffer_id = fb_id;
    ctx->source_name = source_name;
    ctx->source_width = target_w;
    ctx->source_height = target_h;
    return SSSV_FB_OK;
}

int ReadbackReadFramebuffer(void* user, int framebuffer_id,
                            uint32_t width, uint32_t height,
                            uint16_t* rgba16_bottom_up,
                            char* reason, size_t reason_size) {
    ReadbackContext* ctx = static_cast<ReadbackContext*>(user);
    if (ctx == nullptr || ctx->rapi == nullptr || rgba16_bottom_up == nullptr) {
        ReadbackReason(reason, reason_size, "readback-invalid-argument");
        return SSSV_FB_ERR;
    }
    if (framebuffer_id != ctx->framebuffer_id ||
        width != ctx->source_width || height != ctx->source_height) {
        ReadbackReason(reason, reason_size, "readback-target-mismatch");
        return SSSV_FB_ERR;
    }
    ctx->rapi->ReadFramebufferToCPU(framebuffer_id, width, height,
                                    rgba16_bottom_up);
    return SSSV_FB_OK;
}

void ReadbackInvalidateTextureCache(void* user) {
    ReadbackContext* ctx = static_cast<ReadbackContext*>(user);
    if (ctx != nullptr && ctx->interpreter_ref != nullptr) {
        ctx->interpreter_ref->TextureCacheClear();
    }
}

int FramebufferReadbackService(void* /*user*/, void* destination,
                               char* reason, size_t reason_size) {
    ++g_fb_sync_attempts;
    ReadbackContext ctx{};
    SssvFramebufferReadbackOps ops;
    std::memset(&ops, 0, sizeof(ops));
    ops.user = &ctx;
    ops.query_target = &ReadbackQueryTarget;
    ops.read_framebuffer = &ReadbackReadFramebuffer;
    ops.invalidate_texture_cache = &ReadbackInvalidateTextureCache;
    char local_reason[160] = {0};
    char* out_reason = (reason != nullptr && reason_size != 0u) ? reason : local_reason;
    const size_t out_size =
        (reason != nullptr && reason_size != 0u) ? reason_size : sizeof(local_reason);
    const int rc = sssv_native_fb_capture(&ops, destination, out_reason, out_size);
    if (rc != SSSV_FB_OK) {
        ++g_fb_sync_failures;
        std::snprintf(g_fb_failure, sizeof(g_fb_failure), "%s",
                      out_reason[0] != '\0' ? out_reason : "capture-failed");
        std::printf("SSSV_NATIVE_FB_SYNC fail reason=%s\n", g_fb_failure);
        std::fflush(stdout);
        return SSSV_FB_SYNC_FAILED;
    }
    ++g_fb_sync_successes;
    uint32_t nonzero = 0u;
    uint32_t fnv = 2166136261u;
    const uint8_t* bytes = static_cast<const uint8_t*>(destination);
    for (uint32_t i = 0; i < SSSV_NATIVE_FB_BYTES; i += 2u) {
        const uint16_t value = (uint16_t)(((uint16_t)bytes[i] << 8) | bytes[i + 1u]);
        if ((value & 0xFFFEu) != 0u) {
            ++nonzero;
        }
        fnv ^= bytes[i];
        fnv *= 16777619u;
        fnv ^= bytes[i + 1u];
        fnv *= 16777619u;
    }
    std::printf("SSSV_NATIVE_FB_SYNC ok source=%s src=%ux%u nonzero=%u fnv=%08X\n",
                ctx.source_name != nullptr ? ctx.source_name : "?",
                (unsigned)ctx.source_width, (unsigned)ctx.source_height,
                (unsigned)nonzero, (unsigned)fnv);
    if (!g_fb_reported_success) {
        g_fb_reported_success = true;
        std::printf("SSSV_NATIVE_GFX fb_cpu=coherent owner=fast3d source=%s "
                    "size=%ux%u\n",
                    ctx.source_name != nullptr ? ctx.source_name : "?",
                    (unsigned)ctx.source_width, (unsigned)ctx.source_height);
    }
    std::fflush(stdout);
    return SSSV_FB_SYNC_OK;
}

int Reject(const char* reason, const char* detail, uint32_t value) {
    ++g_rejected;
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_metric_add(SSSV_SNAP_METRIC_GFX_REJECTED, 1);
#endif
    std::printf("SSSV_NATIVE_GFX_REJECT reason=%s detail=%s value=0x%08X\n",
                reason, detail != nullptr ? detail : "-", value);
    std::fflush(stdout);
    char sticky[160];
    std::snprintf(sticky, sizeof(sticky), "gfx-%s-%s", reason, detail != nullptr ? detail : "-");
    sssv_native_gfx_mark_failure(sticky);
    return -1;
}

int ClassifyUcode(void* /*user*/, const void* text) {
    return sssv_native_gfx_classify_ucode(text);
}

int IsBigEndian(void* /*user*/, const void* target) {
    return sssvnx_gfx_is_big_endian(target);
}

const char* ResolveTextureReplacement(void* /*user*/, const void* image, uint32_t w0) {
    return sssv_native_hd_resolve_texture(image, w0);
}

#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
uint32_t SnapStageForDraw(sssv_native::DrawStage stage) {
    switch (stage) {
        case sssv_native::DrawStage::MouseStartEnter:
        case sssv_native::DrawStage::MouseStartReturn:
            return SSSV_SNAP_STAGE_DRAW_MOUSE_START;
        case sssv_native::DrawStage::GuiStartEnter:
        case sssv_native::DrawStage::GuiStartReturn:
            return SSSV_SNAP_STAGE_DRAW_GUI_START;
        case sssv_native::DrawStage::InterpreterStartEnter:
        case sssv_native::DrawStage::InterpreterStartReturn:
            return SSSV_SNAP_STAGE_DRAW_INTERP_START;
        case sssv_native::DrawStage::InterpreterRunEnter:
        case sssv_native::DrawStage::InterpreterRunReturn:
            return SSSV_SNAP_STAGE_DRAW_INTERP_RUN;
        case sssv_native::DrawStage::GuiEndEnter:
        case sssv_native::DrawStage::GuiEndReturn:
            return SSSV_SNAP_STAGE_DRAW_GUI_END;
        case sssv_native::DrawStage::InterpreterEndEnter:
        case sssv_native::DrawStage::InterpreterEndReturn:
            return SSSV_SNAP_STAGE_DRAW_INTERP_END;
        default:
            return SSSV_SNAP_STAGE_NONE;
    }
}

void SnapDrawStage(sssv_native::DrawStage stage) {
    const uint32_t map = SnapStageForDraw(stage);
    if (map == SSSV_SNAP_STAGE_NONE) {
        return;
    }
    const bool is_return =
        stage == sssv_native::DrawStage::MouseStartReturn ||
        stage == sssv_native::DrawStage::GuiStartReturn ||
        stage == sssv_native::DrawStage::InterpreterStartReturn ||
        stage == sssv_native::DrawStage::InterpreterRunReturn ||
        stage == sssv_native::DrawStage::GuiEndReturn ||
        stage == sssv_native::DrawStage::InterpreterEndReturn;
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, map,
                      is_return ? SSSV_SNAP_PHASE_RETURN : SSSV_SNAP_PHASE_ENTER,
                      nullptr);
}
#endif

/* RenderJob runs only on the renderer-owner (main) thread, matching the
   single-writer invariant of the startup diagnostic log. */
void DiagRenderReject(int code) {
    static bool recorded = false;
    if (!recorded) {
        recorded = true;
        sssv_diag_record(SSSV_DIAG_FIRST_GRAPHICS_REJECT, code, 0);
    }
}

/*
 * The translator asks this for every emitted command, including nested lists.
 * This table mirrors the pinned `f3dexHandlers` + `rdpHandlers` sets, but it is
 * static and safe to call from the guest worker. `GfxGetOpcodeName` reads the
 * interpreter's mutable ucode index, which the worker must not race with the
 * renderer's frame. An unsupported command fails at its source offset instead
 * of being silently dropped by the interpreter.
 */
int AcceptOpcode(void* /*user*/, uint32_t opcode, sssv_native::Microcode microcode) {
    (void)microcode;
    return sssv_native::AcceptF3dexOpcode(static_cast<int8_t>(opcode));
}

#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
/* Diagnostic mirror of Fast3dWindow::DrawAndRunGraphicsCommands
   (libultraship-nx 90af8e5 src/fast/Fast3dWindow.cpp:213-236). The pinned
   method runs these public calls in one function; this path records a
   one-shot stage marker around every call so a hang can be localized inside
   the first draw. It is compiled only into the diagnostic artifact. */
bool DrawFirstFrameInstrumented(Fast::Fast3dWindow* window, const SssvNativeGfxJob& job,
                                Gfx* commands,
                                const std::unordered_map<Mtx*, MtxF>& mtx_replacements,
                                bool overlay2_trace) {
    if (!window->IsFrameReady()) {
        return false;
    }
    auto gui = window->GetGui();
    auto mouse = window->GetMouseStateManager();
    auto interpreter = window->GetInterpreterWeak().lock();
    if (gui == nullptr || mouse == nullptr || interpreter == nullptr) {
        return false;
    }
    static bool first_stage_trace = true;
    const bool trace = first_stage_trace;
    first_stage_trace = false;
    auto on_stage = [trace, overlay2_trace, &job](sssv_native::DrawStage stage) {
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        SnapDrawStage(stage);
#endif
        if (trace) {
            std::printf("SSSV_NATIVE_GFX_STAGE %s\n", sssv_native::DrawStageName(stage));
            std::fflush(stdout);
            sssv_diag_record(SSSV_DIAG_FIRST_GRAPHICS_STAGE, (int64_t)stage,
                             (int64_t)job.sequence);
        }
        if (overlay2_trace) {
            std::printf("SSSV_NATIVE_OVERLAY2_GFX_STAGE %s seq=%u\n",
                        sssv_native::DrawStageName(stage), (unsigned)job.sequence);
            std::fflush(stdout);
        }
    };
    sssv_native::RunInstrumentedDrawStages(
        on_stage,
        [&mouse] { mouse->StartFrame(); },
        [&gui] { gui->StartDraw(); },
        [&interpreter] { interpreter->StartFrame(); },
        [&interpreter, commands, &mtx_replacements] { interpreter->Run(commands, mtx_replacements); },
        [&gui] { gui->EndDraw(); },
        [&interpreter] { interpreter->EndFrame(); });
    return true;
}
#endif

int RenderJob(const SssvNativeGfxJob& job) {
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish_job(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_RENDER,
                          SSSV_SNAP_PHASE_ENTER, job.sequence,
                          (int64_t)job.word_count, 0);
    const bool diag_overlay2_job = job.diag_overlay2_tracked != 0;
    if (diag_overlay2_job) {
        std::printf("SSSV_NATIVE_OVERLAY2_GFX_RENDER_ENTER seq=%u words=%u\n",
                    (unsigned)job.sequence, (unsigned)job.word_count);
        std::fflush(stdout);
    }
#endif
    Ship::Context* context = Ship::Context::GetRawInstance();
    if (context == nullptr) {
        DiagRenderReject(1);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_RENDER,
                          SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
        return Reject("renderer", "no-context", 0);
    }
    auto window = std::dynamic_pointer_cast<Fast::Fast3dWindow>(context->GetWindow());
    if (window == nullptr) {
        DiagRenderReject(2);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_RENDER,
                          SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
        return Reject("renderer", "no-window", 0);
    }

    window->SetRendererUCode(ucode_f3dex);

    /* A not-ready window means DrawAndRunGraphicsCommands would return without
       executing the list. Retry briefly; never retire a frame that was not
       executed. */
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_RENDER_EVENTS,
                      SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
    if (!window->IsFrameReady()) {
        for (int attempt = 0; attempt < 50; ++attempt) {
            window->HandleEvents();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            if (window->IsFrameReady()) {
                break;
            }
        }
    }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_RENDER_EVENTS,
                      SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
    if (!window->IsFrameReady()) {
        DiagRenderReject(3);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_RENDER,
                          SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
        return Reject("frame-not-ready", "window", 0);
    }

#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_RENDER_EVENTS,
                      SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
    window->HandleEvents();
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_RENDER_EVENTS,
                      SSSV_SNAP_PHASE_RETURN, nullptr);
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_RENDER_INPUT,
                      SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
    sssv_native_input_pump();
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_RENDER_INPUT,
                      SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    if (diag_overlay2_job) {
        std::printf("SSSV_NATIVE_OVERLAY2_GFX_DRAW seq=%u words=%u\n",
                    (unsigned)job.sequence, (unsigned)job.word_count);
        std::fflush(stdout);
        sssv_diag_note_int("OVERLAY2_GFX_DRAW_SEQ", (int64_t)job.sequence);
    }
#endif
    {
        static bool first_draw_enter = true;
        if (first_draw_enter) {
            first_draw_enter = false;
            /* Enter marker for DrawAndRunGraphicsCommands(); the actual
               dkQueueSubmitCommands/dkQueuePresentImage occur inside it and
               are marked by FIRST_GRAPHICS_PRESENT on success. */
            sssv_diag_record(SSSV_DIAG_FIRST_GRAPHICS_DRAW_ENTER,
                             (int64_t)job.sequence, (int64_t)job.word_count);
        }
    }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    const bool trace_first_overlay2 =
        diag_overlay2_job && g_sssvDiagInterpTraceFirstJob.exchange(0) != 0;
    if (trace_first_overlay2) {
        sssv_native_lus_diag_set_trace_enabled(true);
    }
    /* Sequence-aware late-stage detail: per-command interpreter stages are
       emitted only for the bounded gameplay window around the deterministic
       frame-8268 stall, keeping overhead out of startup/menus and capping
       the total diagnostic work. */
    const bool trace_detail = job.sequence >= kDiagDetailMinJobSequence &&
                              job.sequence <= kDiagDetailMaxJobSequence;
    if (trace_detail) {
        sssv_native_lus_diag_set_detail_enabled(true);
    }
#endif
    if (auto interpreter = window->GetInterpreterWeak().lock()) {
        sssv_native_hd_sync_renderer(interpreter.get());
        interpreter->mCompressScissorForAspect =
            job.scene.widescreen_mode == SSSV_WIDESCREEN_MODE_BOUNDED_ORIGINAL;
    }
    const bool frame_ready =
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        DrawFirstFrameInstrumented(window.get(), job, reinterpret_cast<Gfx*>(job.words),
                                   std::unordered_map<Mtx*, MtxF>{}, diag_overlay2_job);
#else
        window->DrawAndRunGraphicsCommands(
            reinterpret_cast<Gfx*>(job.words), std::unordered_map<Mtx*, MtxF>{});
#endif
    if (frame_ready) {
        /* Publish the executed frame's SDK surface after draw so the guest's
           next-frame visibility bounds reflect the viewport/scissor that was
           actually used (including bounded-original scissor compression). */
        if (auto interpreter = window->GetInterpreterWeak().lock()) {
            SssvWidescreenSurface surface{};
            surface.valid = 1;
            surface.viewport_center_x =
                (float)interpreter->mRdp->viewport.x +
                (float)interpreter->mRdp->viewport.width * 0.5f;
            surface.viewport_width = (float)interpreter->mRdp->viewport.width;
            surface.scissor_left_x = (float)interpreter->mRdp->scissor.x;
            surface.scissor_right_x =
                (float)interpreter->mRdp->scissor.x +
                (float)interpreter->mRdp->scissor.width;
            surface.output_width = (float)interpreter->mCurDimensions.width;
            surface.output_height = (float)interpreter->mCurDimensions.height;
            surface.adj_x = interpreter->AdjXForAspectRatio(1.0f);
            sssv_native_widescreen_publish_surface(&surface);
        }
    }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    if (trace_detail) {
        sssv_native_lus_diag_set_detail_enabled(false);
    }
    if (trace_first_overlay2) {
        sssv_native_lus_diag_set_trace_enabled(false);
    }
    if (diag_overlay2_job) {
        std::printf("SSSV_NATIVE_OVERLAY2_GFX_DRAW_RETURN seq=%u ok=%d\n",
                    (unsigned)job.sequence, frame_ready ? 1 : 0);
        std::fflush(stdout);
    }
#endif
    if (!frame_ready) {
        /* The list was not executed (or the frame was dropped by the backend).
           Do not report the task as consumed. */
        static bool first_draw_failed = true;
        if (first_draw_failed) {
            first_draw_failed = false;
            sssv_diag_record(SSSV_DIAG_FIRST_GRAPHICS_DRAW_FAILED,
                             (int64_t)job.sequence, 0);
        }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_RENDER,
                          SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
        return Reject("frame-dropped", "draw", 0);
    }
    ++g_executed;
    ++g_presented;
    ++g_game_frames;
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_metric_add(SSSV_SNAP_METRIC_GFX_EXECUTED, 1);
#endif
    /* Presentation-correlated scene evidence: emitted only after the renderer
       returned from DrawAndRunGraphicsCommands()/EndFrame(). */
    sssv_native_scene_emit_presented(&job.scene, job.sequence, g_game_frames);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_note_presented();
#endif
    {
        /* DrawAndRunGraphicsCommands() returns true only after
           Interpreter::EndFrame() -> GfxRenderingAPIDeko3d::EndFrame() executed
           dkQueueSubmitCommands + dkQueuePresentImage + dkQueueFlush. */
        static bool first_presented = true;
        if (first_presented) {
            first_presented = false;
            sssv_diag_record(SSSV_DIAG_FIRST_GRAPHICS_PRESENT,
                             (int64_t)g_game_frames, (int64_t)job.sequence);
        }
    }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    if (diag_overlay2_job) {
        std::printf("SSSV_NATIVE_OVERLAY2_GFX_PRESENT seq=%u game_frames=%llu\n",
                    (unsigned)job.sequence,
                    (unsigned long long)g_game_frames);
        std::fflush(stdout);
        sssv_diag_note_int("OVERLAY2_GFX_PRESENT_SEQ", (int64_t)job.sequence);
    }
#endif
    if (job.sprite_draws != 0) {
        ++g_sprite_frames;
        g_sprite_draws += job.sprite_draws;
        g_sprite_rects += job.sprite_rectangles;
        if (job.sprite_rectangles > g_rects_max) {
            g_rects_max = job.sprite_rectangles;
        }
        /* One presented frame that provably contains an expanded sprite list.
           A translated list alone is not a frame; this line is printed only
           after Fast3D executed and presented it. */
        std::printf("SSSV_NATIVE_GFX_SPRITE_PRESENTED frame=%llu seq=%u draws=%u rects=%u "
                    "arena_peak=%u\n",
                    (unsigned long long)g_game_frames, (unsigned)job.sequence,
                    (unsigned)job.sprite_draws, (unsigned)job.sprite_rectangles,
                    (unsigned)job.arena_peak_words);
        std::fflush(stdout);
    }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish_job(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_PRESENT,
                          SSSV_SNAP_PHASE_POINT, job.sequence,
                          (int64_t)g_game_frames, 0);
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_RENDER,
                      SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
    return 0;
}

}  // namespace

extern "C" void sssv_native_framebuffer_install_service(void) {
    sssv_native_framebuffer_sync_set_service(&FramebufferReadbackService, nullptr);
}

/*
 * Weak hook called by the Horizon scheduler worker (libultra_compat.c).
 * Returns 0 only when the frame was consumed by the renderer; the worker then
 * posts the game's done message. Any other value stalls the guest visibly
 * instead of advancing as if the frame had been retired.
 */
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
extern "C" void sssv_native_gfx_diag_overlay2_arm(void) {
    g_diagOverlay2RemainingTasks.store(kDiagOverlay2MaxTrackedTasks);
}

extern "C" void sssv_native_gfx_diag_overlay2_scheduler_done(int posted) {
    const int seq = g_diagOverlay2DoneSeq.exchange(-1);
    if (posted && seq >= 0) {
        std::printf("SSSV_NATIVE_OVERLAY2_GFX_SCHED_DONE seq=%u\n", (unsigned)seq);
        std::fflush(stdout);
    }
}
#endif

extern "C" int sssv_native_gfx_submit_task(void* task_ptr) {
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_GFX_TASK,
                      SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
    SssvNativeGfxTask task;
    std::memset(&task, 0, sizeof(task));
    const int status = sssv_native_gfx_task_from_ossc(task_ptr, &task);
    if (status != 0) {
        char detail[32];
        std::snprintf(detail, sizeof(detail), "task-%d", -status);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_GFX_TASK,
                          SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
        return Reject("task", detail, (uint32_t)status);
    }
    ++g_accepted;
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_metric_add(SSSV_SNAP_METRIC_GFX_ACCEPTED, 1);
    {
        SssvSnapValues task_values;
        std::memset(&task_values, 0, sizeof(task_values));
        task_values.loop_count = (uint64_t)g_accepted;
        task_values.v[0] = (int64_t)task.list_bytes;
        task_values.v[1] = (int64_t)task.microcode;
        sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_GFX_TASK,
                          SSSV_SNAP_PHASE_ENTER, &task_values);
    }
#endif

    if (task.microcode == SSSVNX_GFX_S2DEX) {
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_GFX_TASK,
                          SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
        return Reject("microcode", "s2dex-unsupported", 0);
    }
    if (task.microcode == SSSVNX_GFX_OTHER) {
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_GFX_TASK,
                          SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
        return Reject("microcode", "unclassified", 0);
    }
    /* Sprite2D is a supported source microcode: the translator expands the
       sprite commands into F3DEX/RDP texture loads and textured rectangles.
       The emitted stream is always F3DEX, so the renderer stays on ucode_f3dex
       below. */
    if (task.microcode != g_last_microcode) {
        g_last_microcode = task.microcode;
        if (g_logged_microcode_transitions < 16) {
            ++g_logged_microcode_transitions;
            std::printf("SSSV_NATIVE_GFX ucode=%s bytes=%u flags=0x%X\n",
                        sssv_native_gfx_microcode_name(task.microcode),
                        (unsigned)task.list_bytes, (unsigned)task.flags);
            std::fflush(stdout);
        }
    }

    /* The translated lists live in one shared arena. Do not start translating
       the next task while the renderer still owns a list from the previous
       frame: wait until the bridge is idle before touching the arena. */
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    const bool diag_overlay2_task = DiagOverlay2BeginTask();
    uint32_t diag_overlay2_seq = 0;
    if (diag_overlay2_task) {
        std::printf("SSSV_NATIVE_OVERLAY2_GFX_TASK_ENTER accepted=%u microcode=%s bytes=%u\n",
                    (unsigned)g_accepted,
                    sssv_native_gfx_microcode_name(task.microcode),
                    (unsigned)task.list_bytes);
        std::fflush(stdout);
        std::printf("SSSV_NATIVE_OVERLAY2_GFX_IDLE_WAIT_ENTER accepted=%u\n",
                    (unsigned)g_accepted);
        std::fflush(stdout);
    }
#endif
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_GFX_IDLE_WAIT,
                      SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
    const int idle = sssv_native_gfx_job_wait_idle();
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_GFX_IDLE_WAIT,
                      SSSV_SNAP_PHASE_RETURN, nullptr);
    if (diag_overlay2_task) {
        std::printf("SSSV_NATIVE_OVERLAY2_GFX_IDLE_WAIT_RETURN accepted=%u rc=%d\n",
                    (unsigned)g_accepted, idle);
        std::fflush(stdout);
    }
#endif
    if (idle != 0) {
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_GFX_TASK,
                          SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
        return idle;
    }

    sssv_native::TokenResolver resolver{};
    resolver.user = nullptr;
    resolver.resolve = &ResolveToken;
    resolver.classify_ucode = &ClassifyUcode;
    resolver.is_big_endian = &IsBigEndian;
    resolver.accept_opcode = &AcceptOpcode;
    resolver.texture_replacement = &ResolveTextureReplacement;

    sssv_native::Diagnostics diag;
    std::memset(&diag, 0, sizeof(diag));
    sssv_native::TranslatedList translated;
    std::memset(&translated, 0, sizeof(translated));
    size_t used = 0;

    const sssv_native::Microcode initial =
        task.microcode == SSSVNX_GFX_SPRITE2D ? sssv_native::Microcode::SPRITE2D
                                              : sssv_native::Microcode::F3DEX;
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_GFX_TRANSLATE,
                      SSSV_SNAP_PHASE_ENTER, nullptr);
    if (diag_overlay2_task) {
        std::printf("SSSV_NATIVE_OVERLAY2_GFX_TRANSLATE_ENTER accepted=%u bytes=%u\n",
                    (unsigned)g_accepted, (unsigned)task.list_bytes);
        std::fflush(stdout);
    }
#endif
    const bool translate_ok =
        sssv_native::TranslateList(task.list, task.list_bytes, resolver, g_arena, kArenaWords,
                                   &used, &translated, initial, &diag,
                                   /*emit_ucode_header=*/true);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    {
        SssvSnapValues translate_values;
        std::memset(&translate_values, 0, sizeof(translate_values));
        translate_values.loop_count = (uint64_t)g_accepted;
        translate_values.v[0] = translate_ok ? (int64_t)used : 0;
        translate_values.v[1] = translate_ok ? (int64_t)translated.word_count : 0;
        sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_GFX_TRANSLATE,
                          SSSV_SNAP_PHASE_RETURN, &translate_values);
    }
    if (diag_overlay2_task) {
        std::printf("SSSV_NATIVE_OVERLAY2_GFX_TRANSLATE_RETURN accepted=%u ok=%d packets=%zu used_words=%zu\n",
                    (unsigned)g_accepted, translate_ok ? 1 : 0,
                    translate_ok ? translated.word_count / 2 : (size_t)0,
                    translate_ok ? used : (size_t)0);
        std::fflush(stdout);
    }
#endif
    if (!translate_ok) {
        std::printf("SSSV_NATIVE_GFX_TRANSLATE_FAIL message=%s list=%p offset=0x%X opcode=0x%02X "
                    "token=0x%08X microcode=%s\n",
                    diag.message, diag.list, (unsigned)diag.source_offset,
                    (unsigned)diag.opcode, (unsigned)diag.token,
                    sssv_native_gfx_microcode_name(task.microcode));
        std::fflush(stdout);
        sssv_native_gfx_mark_failure("gfx-translate");
        ++g_rejected;
        sssv_native_gfx_job_cancel();
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_metric_add(SSSV_SNAP_METRIC_GFX_REJECTED, 1);
        sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_GFX_TASK,
                          SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
        return -1;
    }
    ++g_translated;
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_metric_add(SSSV_SNAP_METRIC_GFX_TRANSLATED, 1);
    sssv_snap_metric_set(SSSV_SNAP_METRIC_XFER_PACKETS, translated.output_packets);
    sssv_snap_metric_set(SSSV_SNAP_METRIC_XFER_WORDS, translated.word_count);
    sssv_snap_metric_set(SSSV_SNAP_METRIC_XFER_DLS, translated.nested_lists);
    sssv_snap_metric_set(SSSV_SNAP_METRIC_XFER_VTX, translated.vtx_commands);
    sssv_snap_metric_set(SSSV_SNAP_METRIC_XFER_TRI, translated.tri_commands);
    sssv_snap_metric_set(SSSV_SNAP_METRIC_XFER_CULL, translated.cull_commands);
    sssv_snap_metric_set(SSSV_SNAP_METRIC_XFER_TEXLOADS, translated.texture_commands);
#endif

    if (g_logged_tasks < 8) {
        ++g_logged_tasks;
        std::printf("SSSV_NATIVE_GFX_TASK seq=%u microcode=%s bytes=%u packets=%zu used_words=%zu "
                    "sprite_draws=%u sprite_rects=%u arena_peak=%zu\n",
                    (unsigned)g_accepted, sssv_native_gfx_microcode_name(task.microcode),
                    (unsigned)task.list_bytes, translated.word_count / 2, used,
                    (unsigned)translated.sprite_draws,
                    (unsigned)translated.sprite_rectangles,
                    translated.arena_peak_words);
        std::fflush(stdout);
    }
    if (translated.sprite_draws != 0) {
        std::printf("SSSV_NATIVE_GFX_SPRITE_LIST seq=%u draws=%u rects=%u arena_peak=%zu\n",
                    (unsigned)g_accepted, (unsigned)translated.sprite_draws,
                    (unsigned)translated.sprite_rectangles,
                    translated.arena_peak_words);
        std::fflush(stdout);
    }
    if (translated.arena_peak_words > g_arena_peak) {
        g_arena_peak = translated.arena_peak_words;
    }

    SssvSceneSnapshot scene;
    std::memset(&scene, 0, sizeof(scene));
    if (!sssv_native_scene_lookup(task.framebuffer, &scene)) {
        std::memset(&scene, 0, sizeof(scene));
    }
    SssvNativeGfxJob job;
    std::memset(&job, 0, sizeof(job));
    job.words = translated.words;
    job.word_count = (uint32_t)translated.word_count;
    job.framebuffer = task.framebuffer;
    job.flags = task.flags;
    job.s2dex = 0;
    job.sprite_draws = translated.sprite_draws;
    job.sprite_rectangles = translated.sprite_rectangles;
    job.arena_peak_words = (uint32_t)translated.arena_peak_words;
    job.scene = scene;
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    job.diag_overlay2_tracked = diag_overlay2_task ? 1 : 0;
    if (diag_overlay2_task) {
        diag_overlay2_seq = sssv_native_gfx_diag_next_sequence();
        std::printf("SSSV_NATIVE_OVERLAY2_GFX_SUBMIT seq=%u accepted=%u microcode=%s bytes=%u\n",
                    (unsigned)diag_overlay2_seq, (unsigned)g_accepted,
                    sssv_native_gfx_microcode_name(task.microcode),
                    (unsigned)task.list_bytes);
        std::fflush(stdout);
    }
    const uint32_t snap_job_seq = sssv_native_gfx_diag_next_sequence();
    /* Bounded G_SETIMG provenance for the same late-job window as the
       per-command detail stages: at most kMaxTextureOrigins lines per job. */
    if (snap_job_seq >= kDiagDetailMinJobSequence &&
        snap_job_seq <= kDiagDetailMaxJobSequence &&
        translated.texture_origin_count > 0u) {
        for (uint32_t ti = 0; ti < translated.texture_origin_count; ++ti) {
            const sssv_native::TextureOrigin& origin =
                translated.texture_origins[ti];
            std::printf("SSSV_NATIVE_TEX_ORIGIN job=%llu idx=%u list=%p "
                        "offset=0x%X op=0x%02X token=0x%08X resolved=%p "
                        "w0=0x%llX\n",
                        (unsigned long long)snap_job_seq, (unsigned)ti,
                        origin.list, (unsigned)origin.source_offset,
                        (unsigned)origin.opcode, (unsigned)origin.token,
                        (void*)origin.resolved,
                        (unsigned long long)origin.w0);
        }
        std::fflush(stdout);
    }
    sssv_snap_publish_job(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_GFX_JOB_RUN,
                          SSSV_SNAP_PHASE_ENTER, snap_job_seq,
                          (int64_t)task.list_bytes, (int64_t)translated.word_count);
    const int job_rc = sssv_native_gfx_job_run(&job);
    sssv_snap_publish_job(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_GFX_JOB_RUN,
                          SSSV_SNAP_PHASE_RETURN, snap_job_seq,
                          (int64_t)job_rc, (int64_t)translated.word_count);
    sssv_snap_publish_job(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_GFX_WORKER_RETURN,
                          SSSV_SNAP_PHASE_POINT, snap_job_seq,
                          (int64_t)job_rc, 0);
    if (diag_overlay2_task) {
        std::printf("SSSV_NATIVE_OVERLAY2_GFX_WORKER_RETURN seq=%u status=%d\n",
                    (unsigned)diag_overlay2_seq, job_rc);
        std::fflush(stdout);
        if (job_rc == 0) {
            g_diagOverlay2DoneSeq.store((int)diag_overlay2_seq);
        }
    }
    sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_GFX_TASK,
                      SSSV_SNAP_PHASE_RETURN, nullptr);
    return job_rc;
#else
    return sssv_native_gfx_job_run(&job);
#endif
}

/* Renderer owner: execute at most one pending frame. Returns 1 when a job was
   consumed (success or visible failure), 0 on timeout. */
extern "C" int sssv_native_gfx_pump(uint64_t timeout_ns) {
    SssvNativeGfxJob job;
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_PUMP_WAIT,
                      SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
    const bool fb_request_pending =
        sssv_native_framebuffer_sync_has_request() != 0;
    const int wait_rc = sssv_native_gfx_job_wait(
        &job, fb_request_pending ? 0u : timeout_ns);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_PUMP_WAIT,
                      SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
    if (!wait_rc) {
        /* Guest framebuffer consumers (thread 7) block until the renderer
           owner reads the presented game image between frames. Service the
           request only when no job is being rendered so ordering is exact. */
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_FB_SYNC,
                          SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
        const int fb_service_rc = sssv_native_framebuffer_sync_service_one();
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_FB_SYNC,
                          SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
        if (fb_service_rc) {
            return 0;
        }
        /* Idle: keep the window event queue drained even when the guest has no
           frame to submit (level loads can be long). */
        static int s_idle_calls = 0;
        ++s_idle_calls;
        const int idle_call = s_idle_calls;
        if (idle_call <= 3) {
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
            sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_PRINT,
                              SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
            std::printf("SSSV_NATIVE_PUMP idle=%d enter\n", idle_call);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
            sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_PRINT,
                              SSSV_SNAP_PHASE_RETURN, nullptr);
            sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_FLUSH,
                              SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
            std::fflush(stdout);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
            sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_FLUSH,
                              SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
        }
        Ship::Context* context = Ship::Context::GetRawInstance();
        if (context != nullptr) {
            auto window = context->GetWindow();
            if (window != nullptr) {
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
                sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_PUMP_IDLE_EVENTS,
                                  SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
                window->HandleEvents();
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
                sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_PUMP_IDLE_EVENTS,
                                  SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
                if (idle_call <= 3) {
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
                    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_PRINT,
                                      SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
                    std::printf("SSSV_NATIVE_PUMP idle=%d events_done\n", idle_call);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
                    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_PRINT,
                                      SSSV_SNAP_PHASE_RETURN, nullptr);
                    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_FLUSH,
                                      SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
                    std::fflush(stdout);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
                    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_FLUSH,
                                      SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
                }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
                sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_PUMP_IDLE_INPUT,
                                  SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
                sssv_native_input_pump();
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
                sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_PUMP_IDLE_INPUT,
                                  SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
                if (idle_call <= 3) {
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
                    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_PRINT,
                                      SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
                    std::printf("SSSV_NATIVE_PUMP idle=%d input_done\n", idle_call);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
                    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_PRINT,
                                      SSSV_SNAP_PHASE_RETURN, nullptr);
                    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_FLUSH,
                                      SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
                    std::fflush(stdout);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
                    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_FLUSH,
                                      SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
                }
            }
        }
        if (idle_call <= 3) {
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
            sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_PRINT,
                              SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
            std::printf("SSSV_NATIVE_PUMP idle=%d return\n", idle_call);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
            sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_PRINT,
                              SSSV_SNAP_PHASE_RETURN, nullptr);
            sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_FLUSH,
                              SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
            std::fflush(stdout);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
            sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_PROGRESS_FLUSH,
                              SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
        }
        return 0;
    }
    {
        static bool first_job_dequeued = true;
        if (first_job_dequeued) {
            first_job_dequeued = false;
            sssv_diag_record(SSSV_DIAG_FIRST_GFX_JOB_DEQUEUED,
                             (int64_t)job.sequence, (int64_t)job.word_count);
        }
    }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish_job(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_DEQUEUED,
                          SSSV_SNAP_PHASE_POINT, job.sequence,
                          (int64_t)job.word_count, 0);
    if (job.diag_overlay2_tracked != 0) {
        std::printf("SSSV_NATIVE_OVERLAY2_GFX_DEQUEUED seq=%u words=%u\n",
                    (unsigned)job.sequence, (unsigned)job.word_count);
        std::fflush(stdout);
        sssv_diag_note_int("OVERLAY2_GFX_DEQUEUED_SEQ", (int64_t)job.sequence);
    }
#endif
    const int status = RenderJob(job);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish_job(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_JOB_FINISH,
                          SSSV_SNAP_PHASE_ENTER, job.sequence, (int64_t)status, 0);
#endif
    sssv_native_gfx_job_finish(status);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish_job(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_JOB_FINISH,
                          SSSV_SNAP_PHASE_RETURN, job.sequence, (int64_t)status, 0);
#endif
    return 1;
}

extern "C" uint64_t sssv_native_game_frames(void) {
    return g_game_frames;
}

/* Report the four distinguished stages, never a merged "ok". */
extern "C" void sssv_native_gfx_report(void) {
    const char* fb_state = g_fb_sync_failures > 0u
                               ? "failed"
                               : (g_fb_sync_successes > 0u ? "coherent" : "untested");
    std::printf("SSSV_NATIVE_GFX_REPORT accepted=%u translated=%u executed=%u presented=%u "
                "dropped=%u rejected=%u frames=%llu fb_cpu=%s failed=%d reason=%s "
                "sprite_frames=%u sprite_draws=%u sprite_rects=%u rects_max=%u "
                "arena_peak=%zu fb_sync_ok=%u fb_sync_fail=%u\n",
                (unsigned)g_accepted, (unsigned)g_translated, (unsigned)g_executed,
                (unsigned)g_presented, (unsigned)g_dropped, (unsigned)g_rejected,
                (unsigned long long)g_game_frames, fb_state,
                sssv_native_gfx_failed(), sssv_native_gfx_failure_reason(),
                (unsigned)g_sprite_frames, (unsigned)g_sprite_draws,
                (unsigned)g_sprite_rects, (unsigned)g_rects_max, g_arena_peak,
                (unsigned)g_fb_sync_successes, (unsigned)g_fb_sync_failures);
    std::fflush(stdout);
}
