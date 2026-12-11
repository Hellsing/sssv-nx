// SSSVRecomp-NX 2026-12-11 (T06c) - minimal recompui stand-in.
//
// The launcher frontend is not part of the native integration. The only
// recompui symbol the game sources reference is get_window_size(), used by the
// aspect-ratio patch. The native VI surface is 1280x720 (recorded by every
// T05b hardware run); returning that extent preserves the downstream maths
// without claiming a window manager.

#include "recompui/recompui.h"

namespace recompui {
    void get_window_size(int &width, int &height) {
        width = 1280;
        height = 720;
    }
}
