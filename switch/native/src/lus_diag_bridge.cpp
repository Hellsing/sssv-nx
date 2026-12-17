/* Consumer-side bridge from SDK generic renderer diagnostics to SSSV snapshot
 * slots and stderr trace prefixes. Diagnostic-only (compiled into
 * SSSVNX_NATIVE_DIAGNOSTIC builds). */

#include "lus_diag_bridge.h"

#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC

#include <cstdio>

#include <fast/render_diagnostics.h>

extern "C" {
#include "native_snapshot.h"
}

namespace {

struct StageMapping {
    unsigned int owner;
    unsigned int stage;
};

bool MapStage(Fast::RenderDiagStage stage, StageMapping* out) {
    switch (stage) {
        case Fast::RenderDiagStage::InterpStartFrame:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_INTERP_STARTFRAME };
            return true;
        case Fast::RenderDiagStage::InterpRun:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_INTERP_RUN };
            return true;
        case Fast::RenderDiagStage::InterpEndFrame:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_INTERP_ENDFRAME };
            return true;
        case Fast::RenderDiagStage::InterpCommand:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_INTERP_COMMAND };
            return true;
        case Fast::RenderDiagStage::InterpTextureImport:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_INTERP_TEXTURE_IMPORT };
            return true;
        case Fast::RenderDiagStage::DekoStartFrame:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_STARTFRAME };
            return true;
        case Fast::RenderDiagStage::DekoFenceWait:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_FENCE_WAIT };
            return true;
        case Fast::RenderDiagStage::DekoAcquire:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_ACQUIRE };
            return true;
        case Fast::RenderDiagStage::DekoEndFrame:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_ENDFRAME };
            return true;
        case Fast::RenderDiagStage::DekoSubmit:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_SUBMIT };
            return true;
        case Fast::RenderDiagStage::DekoPresent:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_PRESENT };
            return true;
        case Fast::RenderDiagStage::DekoSignal:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_SIGNAL };
            return true;
        case Fast::RenderDiagStage::DekoFlush:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_FLUSH };
            return true;
        case Fast::RenderDiagStage::DekoFlushWait:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_FLUSH_WAIT };
            return true;
        case Fast::RenderDiagStage::DekoDraw:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_DRAW };
            return true;
        case Fast::RenderDiagStage::DekoCheckQueue:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_CHECK_QUEUE };
            return true;
        case Fast::RenderDiagStage::DekoReadbackWait:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_READBACK_WAIT };
            return true;
        case Fast::RenderDiagStage::DekoTexWriteWait:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_TEX_WRITE_WAIT };
            return true;
        case Fast::RenderDiagStage::DekoScreenshotWait:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_SCREENSHOT_WAIT };
            return true;
        case Fast::RenderDiagStage::DekoTextureUpload:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_TEXTURE_UPLOAD };
            return true;
        case Fast::RenderDiagStage::DekoDeferred:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_DEFERRED };
            return true;
        case Fast::RenderDiagStage::DekoSwapchain:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_SWAPCHAIN };
            return true;
        case Fast::RenderDiagStage::DekoWaitIdle:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_DEKO_WAIT_IDLE };
            return true;
        case Fast::RenderDiagStage::ShaderWait:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_SHADER_WAIT };
            return true;
        case Fast::RenderDiagStage::ShaderIdleWait:
            *out = { SSSV_SNAP_OWNER_LUS_SHADER, SSSV_SNAP_STAGE_LUS_SHADER_IDLE_WAIT };
            return true;
        case Fast::RenderDiagStage::ShaderCompile:
            *out = { SSSV_SNAP_OWNER_LUS_SHADER, SSSV_SNAP_STAGE_LUS_SHADER_COMPILE };
            return true;
        case Fast::RenderDiagStage::ShaderPublish:
            *out = { SSSV_SNAP_OWNER_LUS_SHADER, SSSV_SNAP_STAGE_LUS_SHADER_PUBLISH };
            return true;
        case Fast::RenderDiagStage::ShaderProgramCreate:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_SHADER_PROGRAM_CREATE };
            return true;
        case Fast::RenderDiagStage::ShaderGet:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_SHADER_GET };
            return true;
        case Fast::RenderDiagStage::ShaderBuild:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_SHADER_BUILD };
            return true;
        case Fast::RenderDiagStage::SdlHandleEvents:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_SDL_HANDLE_EVENTS };
            return true;
        case Fast::RenderDiagStage::SdlSwapBegin:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_SDL_SWAP_BEGIN };
            return true;
        case Fast::RenderDiagStage::SdlPacing:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_SDL_PACING };
            return true;
        case Fast::RenderDiagStage::SdlPacingSleep:
            *out = { SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_LUS_SDL_PACING_SLEEP };
            return true;
        default:
            return false;
    }
}

void PublishMetrics() {
    sssv_snap_metric_set(SSSV_SNAP_METRIC_INTERP_COMMANDS,
        Fast::RenderDiagGetCounter(Fast::RenderDiagCounter::InterpCommands));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_INTERP_TRIS,
        Fast::RenderDiagGetCounter(Fast::RenderDiagCounter::InterpTrisSubmitted));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_INTERP_CULLED,
        Fast::RenderDiagGetCounter(Fast::RenderDiagCounter::InterpTrisCulled));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_INTERP_CLIP,
        Fast::RenderDiagGetCounter(Fast::RenderDiagCounter::InterpTrisClipRejected));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_INTERP_FLUSHES,
        Fast::RenderDiagGetCounter(Fast::RenderDiagCounter::InterpVboFlushes));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_INTERP_IMPORTS,
        Fast::RenderDiagGetCounter(Fast::RenderDiagCounter::InterpTextureImports));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_INTERP_SHADER_PROGRAMS,
        Fast::RenderDiagGetCounter(Fast::RenderDiagCounter::InterpShaderProgramCreates));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_SHADER_WAITS,
        Fast::RenderDiagGetCounter(Fast::RenderDiagCounter::ShaderWaits));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_SHADER_COMPILES,
        Fast::RenderDiagGetCounter(Fast::RenderDiagCounter::ShaderCompiles));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_SHADER_COMPILE_FAIL,
        Fast::RenderDiagGetCounter(Fast::RenderDiagCounter::ShaderCompileFailures));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_DEKO_DRAWS,
        Fast::RenderDiagGetCounter(Fast::RenderDiagCounter::DekoDraws));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_DEKO_DRAW_SKIPPED,
        Fast::RenderDiagGetCounter(Fast::RenderDiagCounter::DekoDrawsSkipped));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_DEKO_TRIS,
        Fast::RenderDiagGetCounter(Fast::RenderDiagCounter::DekoDrawTris));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_DEKO_TEXTURE_UPLOADS,
        Fast::RenderDiagGetCounter(Fast::RenderDiagCounter::DekoTextureUploads));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_DEKO_FLUSH_WAITS,
        Fast::RenderDiagGetCounter(Fast::RenderDiagCounter::DekoFlushAndWaits));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_DEKO_DEFERRED_FREES,
        Fast::RenderDiagGetCounter(Fast::RenderDiagCounter::DekoDeferredFrees));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_DEKO_QUEUE_ERRORS,
        Fast::RenderDiagGetCounter(Fast::RenderDiagCounter::DekoQueueErrors));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_TRACE_DROP_SHADER,
        Fast::RenderDiagGetTraceDropped(Fast::RenderDiagChannel::Shader));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_TRACE_DROP_INTERP,
        Fast::RenderDiagGetTraceDropped(Fast::RenderDiagChannel::Interp));
    sssv_snap_metric_set(SSSV_SNAP_METRIC_TRACE_DROP_BACKEND,
        Fast::RenderDiagGetTraceDropped(Fast::RenderDiagChannel::Backend));
}

void OnStage(Fast::RenderDiagStage stage, Fast::RenderDiagPhase phase,
             int64_t v0, int64_t v1, void* /*user*/) {
    StageMapping mapping;
    if (!MapStage(stage, &mapping)) {
        return;
    }
    /* The per-command stage fires on the hot interpreter path; publish the
       cumulative renderer counters from the other (bounded) stage hooks so
       detail mode does not multiply metric stores per command. */
    if (stage != Fast::RenderDiagStage::InterpCommand) {
        PublishMetrics();
    }
    sssv_native_diag_lus_stage(mapping.owner, mapping.stage,
                               static_cast<unsigned int>(phase), v0, v1);
}

void OnTrace(Fast::RenderDiagChannel channel, const char* message, void* /*user*/) {
    const char* prefix = nullptr;
    switch (channel) {
        case Fast::RenderDiagChannel::Shader:
            prefix = "SSSV_NATIVE_SHADER_TRACE";
            break;
        case Fast::RenderDiagChannel::Interp:
            prefix = "SSSV_NATIVE_INTERP_TRACE";
            break;
        case Fast::RenderDiagChannel::Backend:
            prefix = "SSSV_NATIVE_DK_TRACE";
            break;
        default:
            return;
    }
    std::fprintf(stderr, "%s %s\n", prefix, message != nullptr ? message : "");
    std::fflush(stderr);
}

} // namespace

void sssv_native_lus_diag_register(void) {
    Fast::RenderDiagCallbacks callbacks{};
    callbacks.stage = OnStage;
    callbacks.trace = OnTrace;
    callbacks.user = nullptr;
    Fast::SetRenderDiagnostics(&callbacks);
    Fast::SetRenderDiagChannelEnabled(Fast::RenderDiagChannel::Shader, true);
    Fast::SetRenderDiagChannelEnabled(Fast::RenderDiagChannel::Interp, false);
    Fast::SetRenderDiagChannelEnabled(Fast::RenderDiagChannel::Backend, false);
}

void sssv_native_lus_diag_unregister(void) {
    Fast::SetRenderDiagnostics(nullptr);
}

void sssv_native_lus_diag_set_trace_enabled(bool enabled) {
    Fast::SetRenderDiagChannelEnabled(Fast::RenderDiagChannel::Interp, enabled);
    Fast::SetRenderDiagChannelEnabled(Fast::RenderDiagChannel::Backend, enabled);
}

void sssv_native_lus_diag_set_detail_enabled(bool enabled) {
    Fast::RenderDiagSetDetailEnabled(enabled);
}

#endif
