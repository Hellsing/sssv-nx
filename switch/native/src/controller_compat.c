/*
 * Game-ABI controller entry points.
 *
 * libultraship's osContGetReadData writes 4 * 20 bytes into the caller's array.
 * The game allocates 4 * 6 bytes. These implementations keep the LUS 20-byte
 * storage inside controller_bridge.cpp and only copy the five N64 fields into
 * the game's OSContPad.
 */

#include <ultra64.h>

#include "controller_bridge.h"
#include "sssvnx_mods.h"

int32_t osContInit(OSMesgQueue* mq, u8* controllerBits, OSContStatus* status) {
    (void)mq;
    if (controllerBits == NULL || status == NULL) {
        return -1;
    }

    u8 connected = 0;
    if (sssv_native_input_init(&connected) != 0) {
        connected = 0;
    }
    *controllerBits = connected;

    for (s32 i = 0; i < MAXCONTROLLERS; ++i) {
        status[i].type = (connected & (1 << i)) != 0 ? CONT_TYPE_NORMAL : 0;
        status[i].status = 0;
        status[i].errno = (connected & (1 << i)) != 0 ? 0 : 0x08;
    }
    return 0;
}

int32_t osContStartReadData(OSMesgQueue* mq) {
    (void)mq;
    /* The main thread published the newest snapshot after HandleEvents and the
       scheduler posts OS_EVENT_SI every retrace. */
    return 0;
}

void osContGetReadData(OSContPad* pad) {
    if (pad == NULL) {
        return;
    }

    SssvPadInput snapshot[4];
    u8 connected = 0;
    sssv_native_input_snapshot(snapshot, &connected);

    for (s32 i = 0; i < MAXCONTROLLERS; ++i) {
        pad[i].button = 0;
        pad[i].stick_x = 0;
        pad[i].stick_y = 0;
        pad[i].errno = 0;
        if ((connected & (1 << i)) != 0) {
            pad[i].button = (u16)sssv_native_mods_filter_buttons(
                (uint32_t)i, (uint32_t)snapshot[i].button);
            pad[i].stick_x = snapshot[i].stick_x;
            pad[i].stick_y = snapshot[i].stick_y;
            pad[i].errno = snapshot[i].err;
        }
    }
}
