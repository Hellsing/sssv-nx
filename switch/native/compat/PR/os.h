#pragma once

/*
 * Wrapper around the pinned mkst/sssv PR/os.h.
 *
 * The IDO header re-declares bcopy/bcmp/bzero with `int` sizes. newlib (used
 * by libnx and the platform code) declares the same names with size_t, so a
 * translation unit that includes both cannot compile. This bridge renames the
 * IDO declarations before including the original header; nothing in the native
 * platform calls those three functions. If game code ever does, implement the
 * renamed symbols in libultra_compat.c instead of weakening either header.
 */

#define bcopy sssvnx_ido_bcopy
#define bcmp sssvnx_ido_bcmp
#define bzero sssvnx_ido_bzero

#include_next <PR/os.h>

#undef bcopy
#undef bcmp
#undef bzero
