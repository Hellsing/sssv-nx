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

#include "controller_bridge.h"
#include "f3dex_accept.h"
#include "gfx_bridge.h"
#include "gfx_draw_stages.h"
#include "gfx_translate.h"
#include "run_state.h"
#include "sssv_native_gfx_task.h"
#include "sssvnx_scene_observe.h"
#include "startup_diag.h"
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
#include "native_snapshot.h"
#endif

extern "C" {
#include "sssvnx_gfx_token.h"
}

#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
static std::atomic<int> g_sssvDiagInterpTrace{0};
static std::atomic<int> g_sssvDiagInterpTraceFirstJob{1};
extern "C" int sssv_native_diag_interp_trace_enabled(void) {
    return g_sssvDiagInterpTrace.load();
}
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
uint32_t g_game_frames;
uint32_t g_sprite_draws;
uint32_t g_sprite_rects;
uint32_t g_sprite_frames;
uint32_t g_rects_max;
size_t g_arena_peak;
int g_last_microcode = -1;
int g_logged_microcode_transitions;
int g_logged_tasks;
int g_fb_notice;

#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
extern "C" uint32_t sssv_native_gfx_diag_next_sequence(void);
constexpr int kDiagOverlay2MaxTrackedTasks = 8;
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

int Reject(const char* reason, const char* detail, uint32_t value) {
    ++g_rejected;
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
        g_sssvDiagInterpTrace.store(1);
    }
#endif
    const bool frame_ready =
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        DrawFirstFrameInstrumented(window.get(), job, reinterpret_cast<Gfx*>(job.words),
                                   std::unordered_map<Mtx*, MtxF>{}, diag_overlay2_job);
#else
        window->DrawAndRunGraphicsCommands(
            reinterpret_cast<Gfx*>(job.words), std::unordered_map<Mtx*, MtxF>{});
#endif
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    if (trace_first_overlay2) {
        g_sssvDiagInterpTrace.store(0);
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
    /* Presentation-correlated scene evidence: emitted only after the renderer
       returned from DrawAndRunGraphicsCommands()/EndFrame(). */
    sssv_native_scene_emit_presented(&job.scene, job.sequence,
                                     (uint32_t)g_game_frames);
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
        std::printf("SSSV_NATIVE_OVERLAY2_GFX_PRESENT seq=%u game_frames=%u\n",
                    (unsigned)job.sequence, (unsigned)g_game_frames);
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
        std::printf("SSSV_NATIVE_GFX_SPRITE_PRESENTED frame=%u seq=%u draws=%u rects=%u "
                    "arena_peak=%u\n",
                    (unsigned)g_game_frames, (unsigned)job.sequence,
                    (unsigned)job.sprite_draws, (unsigned)job.sprite_rectangles,
                    (unsigned)job.arena_peak_words);
        std::fflush(stdout);
    }
    if (!g_fb_notice) {
        g_fb_notice = 1;
        /* Fast3D owns the presented framebuffer; the game's RDRAM framebuffer
           is not written back. The transition code that copies the previous
           frame is therefore not yet supported and must not be claimed. */
        std::printf("SSSV_NATIVE_GFX fb_cpu=unavailable owner=fast3d\n");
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
        sssv_snap_publish(SSSV_SNAP_OWNER_GFX_WORKER, SSSV_SNAP_STAGE_GFX_TASK,
                          SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
        return -1;
    }
    ++g_translated;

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
    const int wait_rc = sssv_native_gfx_job_wait(&job, timeout_ns);
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GFX_PUMP_WAIT,
                      SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
    if (!wait_rc) {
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

extern "C" int sssv_native_game_frames(void) {
    return (int)g_game_frames;
}

/* Report the four distinguished stages, never a merged "ok". */
extern "C" void sssv_native_gfx_report(void) {
    std::printf("SSSV_NATIVE_GFX_REPORT accepted=%u translated=%u executed=%u presented=%u "
                "dropped=%u rejected=%u frames=%u fb_cpu=%s failed=%d reason=%s "
                "sprite_frames=%u sprite_draws=%u sprite_rects=%u rects_max=%u "
                "arena_peak=%zu\n",
                (unsigned)g_accepted, (unsigned)g_translated, (unsigned)g_executed,
                (unsigned)g_presented, (unsigned)g_dropped, (unsigned)g_rejected,
                (unsigned)g_game_frames, g_fb_notice ? "unavailable" : "untested",
                sssv_native_gfx_failed(), sssv_native_gfx_failure_reason(),
                (unsigned)g_sprite_frames, (unsigned)g_sprite_draws,
                (unsigned)g_sprite_rects, (unsigned)g_rects_max, g_arena_peak);
    std::fflush(stdout);
}
