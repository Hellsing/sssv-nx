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

void OnStage(Fast::RenderDiagStage stage, Fast::RenderDiagPhase phase,
             int64_t v0, int64_t v1, void* /*user*/) {
    StageMapping mapping;
    if (!MapStage(stage, &mapping)) {
        return;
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

#endif
