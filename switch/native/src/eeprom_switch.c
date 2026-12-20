/*
 * Horizon glue for the project-owned EEPROM store (N07/session 43).
 *
 * Exports the game's exact libultra 2.0I osEeprom* symbols against the
 * portable core (libultraship's copy is compile-time renamed to
 * lus_osEeprom* in CMakeLists.txt) and prepares the isolated directory under
 * /switch/sssv-game/saves/<m04-id>/ before game boot.
 */

#include <switch.h>

#include <stdio.h>
#include <string.h>

#include <ultra64.h>

#include "sssvnx_eeprom.h"
#include "save_id_policy.h"

s32 osEepromProbe(OSMesgQueue* mq) {
    (void)mq;
    /* Match the pinned libultraship-nx fork ebc73baf os_eeprom.cpp:
       osEepromProbe returns EEPROM_TYPE_4K (0x01). */
    return 1;
}

s32 osEepromLongRead(OSMesgQueue* mq, u8 address, u8* buffer, int length) {
    (void)mq;
    return (s32)sssv_eeprom_read_block((uint32_t)address, buffer,
                                       (int32_t)length);
}

s32 osEepromLongWrite(OSMesgQueue* mq, u8 address, u8* buffer, int length) {
    (void)mq;
    return (s32)sssv_eeprom_write_block((uint32_t)address, buffer,
                                        (int32_t)length);
}

s32 osEepromRead(OSMesgQueue* mq, u8 address, u8* buffer) {
    return osEepromLongRead(mq, address, buffer, 8);
}

s32 osEepromWrite(OSMesgQueue* mq, u8 address, u8* buffer) {
    return osEepromLongWrite(mq, address, buffer, 8);
}

static int ensure_fs_dir(FsFileSystem* fs, const char* path) {
    FsDirEntryType type = FsDirEntryType_File;
    Result rc = fsFsGetEntryType(fs, path, &type);
    if (R_SUCCEEDED(rc)) {
        return type == FsDirEntryType_Dir ? 0 : -1;
    }
    rc = fsFsCreateDirectory(fs, path);
    if (R_SUCCEEDED(rc)) {
        return 0;
    }
    type = FsDirEntryType_File;
    rc = fsFsGetEntryType(fs, path, &type);
    return (R_SUCCEEDED(rc) && type == FsDirEntryType_Dir) ? 0 : -1;
}

int sssv_native_save_prepare(void) {
    const char* id;
    char fs_dir[SSSV_EEPROM_PATH_MAX];
    int written;
    FsFileSystem fs;
    Result rc;
    int ok;
    FILE* probe;
    if (!sssv_eeprom_store_is_isolated()) {
        return 0;
    }
    id = sssv_eeprom_store_id();
    if (!sssv_save_id_valid(id)) {
        return -1;
    }
    written = snprintf(fs_dir, sizeof(fs_dir),
                       "/switch/sssv-game/saves/%s", id);
    if (written < 0 || (size_t)written >= sizeof(fs_dir)) {
        return -1;
    }
    rc = fsOpenSdCardFileSystem(&fs);
    if (R_FAILED(rc)) {
        return -1;
    }
    ok = ensure_fs_dir(&fs, "/switch/sssv-game/saves");
    if (ok == 0) {
        ok = ensure_fs_dir(&fs, fs_dir);
    }
    fsFsClose(&fs);
    if (ok != 0) {
        return -1;
    }
    if (sssv_eeprom_store_path_protected()) {
        return -1;
    }
    /* Verify the isolated file is openable/writable before game boot. A new
       0-byte file makes the game's initial read fail into its normal
       reset-and-write initialization path, which writes the isolated file. */
    probe = fopen(sssv_eeprom_store_path(), "ab");
    if (probe == NULL) {
        return -1;
    }
    (void)fclose(probe);
    return 0;
}
