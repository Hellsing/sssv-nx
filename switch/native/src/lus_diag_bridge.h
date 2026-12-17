#pragma once

#include <stdbool.h>

/* Consumer-side diagnostics bridge for the SDK's generic optional renderer
   diagnostics interface (include/fast/render_diagnostics.h). Compiled only into
   diagnostic builds (SSSVNX_NATIVE_DIAGNOSTIC=1). Translates generic SDK stage
   and trace events to SSSV diagnostic slots and stderr trace prefixes; the SDK
   itself carries no game-specific identifiers or diagnostic-store knowledge. */

void sssv_native_lus_diag_register(void);
void sssv_native_lus_diag_unregister(void);
void sssv_native_lus_diag_set_trace_enabled(bool enabled);
void sssv_native_lus_diag_set_detail_enabled(bool enabled);
