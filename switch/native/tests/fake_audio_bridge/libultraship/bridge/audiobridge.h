#pragma once
/* Minimal host-test SDK audio bridge surface for audio_bridge.cpp. */
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int32_t AudioPlayerBuffered(void);
int32_t AudioPlayerGetDesiredBuffered(void);
int32_t GetNumAudioChannels(void);
void AudioPlayerPlayFrame(const uint8_t* buffer, size_t size);
#ifdef __cplusplus
}
#endif
