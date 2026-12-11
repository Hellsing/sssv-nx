#pragma once

/**
 * C6 runtime specialisation and texture decode.
 *
 * Part 1 links the genuine pinned re-spirv optimizer, measures analysis and
 * repeated optimisation for three non-default specialisation states, and
 * executes both the raw spec-constant shader and the respv-baked shader with a
 * byte-identical readback oracle.
 *
 * Part 2 drives the genuine TextureDecodeCS with synthetic, ROM-independent
 * TMEM contents for representative N64 formats and compares the GPU result with
 * an independent C++ format oracle. CI/TLUT formats are recorded as untested.
 */
bool c6_run();
