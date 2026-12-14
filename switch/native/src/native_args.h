#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* Parses a non-negative decimal argument with no sign, whitespace or trailing
 * characters. Returns the fallback when value is empty/invalid/out of range. */
int sssv_parse_bounded_seconds(const char* value, int fallback);

#ifdef __cplusplus
}
#endif
