#pragma once

/* Host-only compatibility force-include for compiling switch/native/src/gu_compat.c
 * and the GU probe against the staged 2.0I headers with MSVC.
 *
 * The SDK's PR/os.h declares struct fields named `errno`; MSVC's UCRT errno
 * macro would rewrite those fields into calls. Include the real C headers
 * first (so their declarations and inline bodies are complete), then drop the
 * errno macro before the SDK headers are parsed. */
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef errno
#undef errno
#endif
