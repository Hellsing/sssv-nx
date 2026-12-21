/*
 * Canonical on-console paths for sssv-nx.
 *
 * The game lives in one folder on the SD card. Every test and production
 * deployment overwrites /switch/sssv-game/sssv-nx.nro; the ROM, logs and save
 * data use the same folder. tools/hil/hil_switch.py mirrors these constants in
 * its allowlist policy.
 */
#pragma once

#define SSSVNX_GAME_ROOT "/switch/sssv-game"
#define SSSVNX_GAME_NRO_PATH "/switch/sssv-game/sssv-nx.nro"
#define SSSVNX_GAME_ROM_PATH "sdmc:/switch/sssv-game/rom.z64"
#define SSSVNX_GAME_ASSET_DIR "sdmc:/switch/sssv-game/data"
/* Optional user-supplied HD texture pack; never part of the strict base
 * archive or release artifacts. Missing/invalid packs fall back to stock. */
#define SSSVNX_GAME_TEXTURES_DIR "sdmc:/switch/sssv-game/Textures"
/* Application-owned cache directory: runtime archive/backups/temp files live
 * here, separate from user-supplied ROM/log/config/save paths in the game
 * folder.  The legacy location above is kept only as a read/migrate source. */
#define SSSVNX_GAME_CACHE_DIR "sdmc:/switch/sssv-game/cache"
#define SSSVNX_GAME_ARCHIVE_PATH "sdmc:/switch/sssv-game/cache/sssv-assets.o2r"
#define SSSVNX_GAME_LEGACY_ARCHIVE_PATH "sdmc:/switch/sssv-game/sssv-assets.o2r"
#define SSSVNX_DIAG_LOG_PATH "/switch/sssv-game/native-diag.log"
#define SSSVNX_BOOT_LOG_PATH "/switch/sssv-game/native-boot.log"
#define SSSVNX_SNAPSHOT_LOG_PATH "/switch/sssv-game/native-snapshot.log"
