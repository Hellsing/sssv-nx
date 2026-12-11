#pragma once

// SSSVRecomp-NX 2026-12-11 (T06) - real-call-site stage markers.
//
// Each call is placed at the code path it names: the bootstrap, the ROM
// validator, the Runtime callback that constructs the renderer, the first VI,
// the start_game transition, the wrapper that calls the actual generated
// entrypoint, and the renderer's first real display list. Nothing here
// synthesises progress ahead of the code it reports.

extern "C" void sssvnx_stage(const char *name);
extern "C" void sssvnx_stage_failure(const char *name);
