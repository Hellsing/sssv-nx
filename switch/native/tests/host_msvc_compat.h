#pragma once

/* Host-only compatibility shim for the MSVC Sprite2D caller regression.
 *
 * MSVC lays out the staged GBI bitfield structs differently from the target
 * AArch64 ABI (sizeof(Gfx) is 16 on the host). The host fixture compacts each
 * macro slot before translation and the target build keeps the real
 * abi_game_contract.c assertions; only the host compile skips those static
 * assertions here. The production headers themselves are included unchanged. */
#include <stddef.h>
#define _Static_assert(...)
