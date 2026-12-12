// SSSVRecomp-NX 2026-12-12 (M04-T01) - native controller input adapter.
//
// Physical / HIL virtual controller -> libnx HID PadState -> this adapter ->
// ultramodern input callbacks -> existing osCont* controller services -> SSSV.
//
// The adapter owns the only PadState and the only padUpdate() caller. The
// pinned call sites run on the guest thread that executes thread6:
// init_controllers() (defined in thread9.c) is called from thread6.c:222, and
// osContStartReadData/osContGetReadData are in the thread6 loop. The graphics
// thread only reads the published quit request; it never touches the PadState.
// A mutex protects the coherent sample and any unexpected caller.
//
// Boot caveat: SSSV calls osContInit once and only enters its osContStartReadData
// loop when that first query found a controller. The pad must therefore be
// awake and connected before the game's title boot; poll_input (and the exit
// shortcut) does not run when the game cached "disconnected".

#pragma once

#include <cstdint>

#include "ultramodern/input.hpp"

namespace sssvnx::input {
    // Configures HID, initializes the default single-player PadState (player 1
    // plus handheld) and takes the first snapshot. Must be called before
    // recomp::start() so the first osContInit can see a connected controller.
    void Initialize();

    // Runtime poll_input callback (game thread).
    void Poll();

    // Runtime get_input callback. Controller 0 only. A disconnected port 0
    // returns true with a neutral sample so the Runtime writes a fresh zeroed
    // guest pad instead of leaving stale buttons/sticks behind (the wrapper
    // only writes on err_no == 0). Invalid indices or null outputs return
    // false and leave the outputs untouched.
    bool GetInput(int controller_num, uint16_t* buttons, float* x, float* y);

    // Runtime get_connected_device_info callback. Refreshes the snapshot for
    // controller 0 (the one osContInit that SSSV caches) and reports no pak.
    ultramodern::input::connected_device_info_t GetConnectedDeviceInfo(int controller_num);

    // Set when the documented non-gameplay exit shortcut (Minus+ZR held) was
    // detected. Consumed once by the graphics thread.
    bool ConsumeQuitRequest();

    // Clears the published state at controlled shutdown. Does not detach HID.
    void Shutdown();
}
