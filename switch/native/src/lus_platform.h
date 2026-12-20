/* Post-validation SDK resource manager mounting for the native route. */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* Mount an already strictly validated O2R archive into libultraship's
 * ResourceManager/ArchiveManager.  Returns 0 only when the SDK opens the
 * archive read-only and parses its manifest (SDK-compatible schema).  Called
 * only after ROM verification and archive validation/decoding succeed. */
int sssv_native_lus_mount_archive(const char* archive_path);

#ifdef __cplusplus
}
#endif
