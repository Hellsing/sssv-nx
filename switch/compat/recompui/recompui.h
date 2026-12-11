#ifndef SSSVNX_COMPAT_RECOMPUI_H
#define SSSVNX_COMPAT_RECOMPUI_H

// Project-owned compatibility header for the Horizon build.
//
// `src/game/recomp_api.cpp` (SSSV_Recomp, compiled locally from the sibling
// checkout) includes "recompui/recompui.h" only to call get_window_size() when
// computing the widescreen aspect ratio. The launcher UI is not part of the
// native integration, so this header supplies that one declaration and the
// implementation reports the VI surface extent.

namespace recompui {
    void get_window_size(int &width, int &height);
}

#endif
