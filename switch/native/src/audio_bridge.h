/* Thin native SDK audio bridge for SSSV-NX (Session 54). */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Bind the AI clock/submit hooks and enable PCM submission. Called only after
   the SDK InitAudio step succeeded. */
void sssv_native_audio_bridge_init(void);
/* Disable submissions before Context teardown. */
void sssv_native_audio_bridge_shutdown(void);
/* Print one bounded queue/acceptance report line. */
void sssv_native_audio_bridge_report(void);

#ifdef __cplusplus
}
#endif
