/* Startup ROM discovery + asset archive bootstrap with progress UI. */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* Resolve/verify the ROM, validate or transactionally rebuild the local O2R
   asset archive, populate BSS game data and drive startup screens.
   Returns 0 when ready to start the game, 1 for a user-requested exit before
   boot (normal mode), -1 for a failure (first failure recorded in run_state).
   In bounded test mode, startup failures fail closed immediately without
   waiting on interactive screens. */
int sssv_native_startup_prepare(int bounded, const char* archive_path);

#ifdef __cplusplus
}
#endif
