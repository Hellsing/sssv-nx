/*
 * Compile-time/host ABI comparison between the project-owned narrow AL header
 * (switch/native/compat/sssvnx_al_audio.h) and the pinned game SDK public
 * header used by audiomgr.c / the game translation units.
 *
 * The same source is compiled twice into one host executable: once against the
 * pinned public 2.0I header, once against the project-owned header. The main
 * translation unit compares every recorded size, offset, alignment and constant
 * value. This is a host-toolchain (LP64) ABI check, not a substitute for the
 * target compiler's own layout check in the cross build.
 */
#include <stdint.h>
#include <stddef.h>

#ifdef SSSV_ABI_MAIN
#include <stdio.h>
#include <string.h>
#else
#ifdef SSSV_ABI_PINNED
#include <ultra64.h>
#include <PR/libaudio.h>
/* Project extension member: mirror the layout expected for ALEvent.msg.csp
   so the pinned/compat union payload sizes can be compared. */
typedef struct {
    ALVoice* voice;
    unsigned int generation;
    unsigned int tag;
} SssvAlCspEvent;
#else
#include "sssvnx_al_audio.h"
#endif
#endif

#if !defined(SSSV_ABI_MAIN)
typedef struct {
    const char* name;
    uint64_t value;
} SssvAbiEntry;

#define ABI_ENTRIES(X) \
    X("sizeof(ALMicroTime)", sizeof(ALMicroTime)) \
    X("sizeof(ALLink)", sizeof(ALLink)) \
    X("sizeof(ALHeap)", sizeof(ALHeap)) \
    X("sizeof(Acmd)", sizeof(Acmd)) \
    X("sizeof(ALADPCMloop)", sizeof(ALADPCMloop)) \
    X("sizeof(ALADPCMBook)", sizeof(ALADPCMBook)) \
    X("sizeof(ALRawLoop)", sizeof(ALRawLoop)) \
    X("sizeof(ALEnvelope)", sizeof(ALEnvelope)) \
    X("sizeof(ALKeyMap)", sizeof(ALKeyMap)) \
    X("sizeof(ALWaveTable)", sizeof(ALWaveTable)) \
    X("sizeof(ALSound)", sizeof(ALSound)) \
    X("sizeof(ALInstrument)", sizeof(ALInstrument)) \
    X("sizeof(ALBank)", sizeof(ALBank)) \
    X("sizeof(ALBankFile)", sizeof(ALBankFile)) \
    X("sizeof(ALSeqData)", sizeof(ALSeqData)) \
    X("sizeof(ALSeqFile)", sizeof(ALSeqFile)) \
    X("sizeof(ALPlayer)", sizeof(ALPlayer)) \
    X("sizeof(ALVoice)", sizeof(ALVoice)) \
    X("sizeof(ALVoiceConfig)", sizeof(ALVoiceConfig)) \
    X("sizeof(ALSynth)", sizeof(ALSynth)) \
    X("sizeof(ALSynConfig)", sizeof(ALSynConfig)) \
    X("sizeof(ALGlobals)", sizeof(ALGlobals)) \
    X("sizeof(ALSeqMarker)", sizeof(ALSeqMarker)) \
    X("sizeof(ALMIDIEvent)", sizeof(ALMIDIEvent)) \
    X("sizeof(ALTempoEvent)", sizeof(ALTempoEvent)) \
    X("sizeof(ALEndEvent)", sizeof(ALEndEvent)) \
    X("sizeof(ALNoteEvent)", sizeof(ALNoteEvent)) \
    X("sizeof(ALVolumeEvent)", sizeof(ALVolumeEvent)) \
    X("sizeof(ALSeqpVolEvent)", sizeof(ALSeqpVolEvent)) \
    X("sizeof(ALSeqpLoopEvent)", sizeof(ALSeqpLoopEvent)) \
    X("sizeof(ALSeqpPriorityEvent)", sizeof(ALSeqpPriorityEvent)) \
    X("sizeof(ALSeqpSeqEvent)", sizeof(ALSeqpSeqEvent)) \
    X("sizeof(ALSeqpBankEvent)", sizeof(ALSeqpBankEvent)) \
    X("sizeof(ALOscEvent)", sizeof(ALOscEvent)) \
    X("sizeof(ALEvent)", sizeof(ALEvent)) \
    X("sizeof(ALEventListItem)", sizeof(ALEventListItem)) \
    X("sizeof(ALEventQueue)", sizeof(ALEventQueue)) \
    X("sizeof(ALVoiceState)", sizeof(ALVoiceState)) \
    X("sizeof(ALChanState)", sizeof(ALChanState)) \
    X("sizeof(ALSeq)", sizeof(ALSeq)) \
    X("sizeof(ALCMidiHdr)", sizeof(ALCMidiHdr)) \
    X("sizeof(ALCSeq)", sizeof(ALCSeq)) \
    X("sizeof(ALCSeqMarker)", sizeof(ALCSeqMarker)) \
    X("sizeof(ALSeqpConfig)", sizeof(ALSeqpConfig)) \
    X("sizeof(ALSeqPlayer)", sizeof(ALSeqPlayer)) \
    X("sizeof(ALCSPlayer)", sizeof(ALCSPlayer)) \
    X("sizeof(ALSndpConfig)", sizeof(ALSndpConfig)) \
    X("sizeof(ALSndPlayer)", sizeof(ALSndPlayer)) \
    X("offsetof(Acmd, w0)", offsetof(Acmd, words.w0)) \
    X("offsetof(ALEvent, type)", offsetof(ALEvent, type)) \
    X("offsetof(ALEvent, msg)", offsetof(ALEvent, msg)) \
    X("offsetof(ALEventQueue, freeList)", offsetof(ALEventQueue, freeList)) \
    X("offsetof(ALEventQueue, allocList)", offsetof(ALEventQueue, allocList)) \
    X("offsetof(ALEventQueue, eventCount)", offsetof(ALEventQueue, eventCount)) \
    X("offsetof(ALVoice, node)", offsetof(ALVoice, node)) \
    X("offsetof(ALVoice, pvoice)", offsetof(ALVoice, pvoice)) \
    X("offsetof(ALVoice, table)", offsetof(ALVoice, table)) \
    X("offsetof(ALVoice, clientPrivate)", offsetof(ALVoice, clientPrivate)) \
    X("offsetof(ALVoice, state)", offsetof(ALVoice, state)) \
    X("offsetof(ALVoice, priority)", offsetof(ALVoice, priority)) \
    X("offsetof(ALVoice, fxBus)", offsetof(ALVoice, fxBus)) \
    X("offsetof(ALVoice, unityPitch)", offsetof(ALVoice, unityPitch)) \
    X("offsetof(ALVoiceState, next)", offsetof(ALVoiceState, next)) \
    X("offsetof(ALVoiceState, voice)", offsetof(ALVoiceState, voice)) \
    X("offsetof(ALVoiceState, sound)", offsetof(ALVoiceState, sound)) \
    X("offsetof(ALVoiceState, envEndTime)", offsetof(ALVoiceState, envEndTime)) \
    X("offsetof(ALVoiceState, pitch)", offsetof(ALVoiceState, pitch)) \
    X("offsetof(ALVoiceState, vibrato)", offsetof(ALVoiceState, vibrato)) \
    X("offsetof(ALVoiceState, envGain)", offsetof(ALVoiceState, envGain)) \
    X("offsetof(ALVoiceState, channel)", offsetof(ALVoiceState, channel)) \
    X("offsetof(ALVoiceState, key)", offsetof(ALVoiceState, key)) \
    X("offsetof(ALVoiceState, velocity)", offsetof(ALVoiceState, velocity)) \
    X("offsetof(ALVoiceState, envPhase)", offsetof(ALVoiceState, envPhase)) \
    X("offsetof(ALVoiceState, phase)", offsetof(ALVoiceState, phase)) \
    X("offsetof(ALVoiceState, tremelo)", offsetof(ALVoiceState, tremelo)) \
    X("offsetof(ALVoiceState, flags)", offsetof(ALVoiceState, flags)) \
    X("offsetof(ALChanState, instrument)", offsetof(ALChanState, instrument)) \
    X("offsetof(ALChanState, bendRange)", offsetof(ALChanState, bendRange)) \
    X("offsetof(ALChanState, fxId)", offsetof(ALChanState, fxId)) \
    X("offsetof(ALChanState, pan)", offsetof(ALChanState, pan)) \
    X("offsetof(ALChanState, priority)", offsetof(ALChanState, priority)) \
    X("offsetof(ALChanState, vol)", offsetof(ALChanState, vol)) \
    X("offsetof(ALChanState, fxmix)", offsetof(ALChanState, fxmix)) \
    X("offsetof(ALChanState, sustain)", offsetof(ALChanState, sustain)) \
    X("offsetof(ALChanState, pitchBend)", offsetof(ALChanState, pitchBend)) \
    X("offsetof(ALSeqpConfig, maxVoices)", offsetof(ALSeqpConfig, maxVoices)) \
    X("offsetof(ALSeqpConfig, maxEvents)", offsetof(ALSeqpConfig, maxEvents)) \
    X("offsetof(ALSeqpConfig, maxChannels)", offsetof(ALSeqpConfig, maxChannels)) \
    X("offsetof(ALSeqpConfig, debugFlags)", offsetof(ALSeqpConfig, debugFlags)) \
    X("offsetof(ALSeqpConfig, heap)", offsetof(ALSeqpConfig, heap)) \
    X("offsetof(ALSeqpConfig, initOsc)", offsetof(ALSeqpConfig, initOsc)) \
    X("offsetof(ALSeqpConfig, updateOsc)", offsetof(ALSeqpConfig, updateOsc)) \
    X("offsetof(ALSeqpConfig, stopOsc)", offsetof(ALSeqpConfig, stopOsc)) \
    X("offsetof(ALSeqPlayer, node)", offsetof(ALSeqPlayer, node)) \
    X("offsetof(ALSeqPlayer, drvr)", offsetof(ALSeqPlayer, drvr)) \
    X("offsetof(ALSeqPlayer, target)", offsetof(ALSeqPlayer, target)) \
    X("offsetof(ALSeqPlayer, curTime)", offsetof(ALSeqPlayer, curTime)) \
    X("offsetof(ALSeqPlayer, bank)", offsetof(ALSeqPlayer, bank)) \
    X("offsetof(ALSeqPlayer, uspt)", offsetof(ALSeqPlayer, uspt)) \
    X("offsetof(ALSeqPlayer, nextDelta)", offsetof(ALSeqPlayer, nextDelta)) \
    X("offsetof(ALSeqPlayer, state)", offsetof(ALSeqPlayer, state)) \
    X("offsetof(ALSeqPlayer, chanMask)", offsetof(ALSeqPlayer, chanMask)) \
    X("offsetof(ALSeqPlayer, vol)", offsetof(ALSeqPlayer, vol)) \
    X("offsetof(ALSeqPlayer, maxChannels)", offsetof(ALSeqPlayer, maxChannels)) \
    X("offsetof(ALSeqPlayer, debugFlags)", offsetof(ALSeqPlayer, debugFlags)) \
    X("offsetof(ALSeqPlayer, nextEvent)", offsetof(ALSeqPlayer, nextEvent)) \
    X("offsetof(ALSeqPlayer, evtq)", offsetof(ALSeqPlayer, evtq)) \
    X("offsetof(ALSeqPlayer, frameTime)", offsetof(ALSeqPlayer, frameTime)) \
    X("offsetof(ALSeqPlayer, chanState)", offsetof(ALSeqPlayer, chanState)) \
    X("offsetof(ALSeqPlayer, vAllocHead)", offsetof(ALSeqPlayer, vAllocHead)) \
    X("offsetof(ALSeqPlayer, vAllocTail)", offsetof(ALSeqPlayer, vAllocTail)) \
    X("offsetof(ALSeqPlayer, vFreeList)", offsetof(ALSeqPlayer, vFreeList)) \
    X("offsetof(ALSeqPlayer, initOsc)", offsetof(ALSeqPlayer, initOsc)) \
    X("offsetof(ALSeqPlayer, updateOsc)", offsetof(ALSeqPlayer, updateOsc)) \
    X("offsetof(ALSeqPlayer, stopOsc)", offsetof(ALSeqPlayer, stopOsc)) \
    X("offsetof(ALSeqPlayer, loopStart)", offsetof(ALSeqPlayer, loopStart)) \
    X("offsetof(ALSeqPlayer, loopEnd)", offsetof(ALSeqPlayer, loopEnd)) \
    X("offsetof(ALSeqPlayer, loopCount)", offsetof(ALSeqPlayer, loopCount)) \
    X("offsetof(ALCSPlayer, node)", offsetof(ALCSPlayer, node)) \
    X("offsetof(ALCSPlayer, drvr)", offsetof(ALCSPlayer, drvr)) \
    X("offsetof(ALCSPlayer, target)", offsetof(ALCSPlayer, target)) \
    X("offsetof(ALCSPlayer, curTime)", offsetof(ALCSPlayer, curTime)) \
    X("offsetof(ALCSPlayer, bank)", offsetof(ALCSPlayer, bank)) \
    X("offsetof(ALCSPlayer, uspt)", offsetof(ALCSPlayer, uspt)) \
    X("offsetof(ALCSPlayer, nextDelta)", offsetof(ALCSPlayer, nextDelta)) \
    X("offsetof(ALCSPlayer, state)", offsetof(ALCSPlayer, state)) \
    X("offsetof(ALCSPlayer, chanMask)", offsetof(ALCSPlayer, chanMask)) \
    X("offsetof(ALCSPlayer, vol)", offsetof(ALCSPlayer, vol)) \
    X("offsetof(ALCSPlayer, maxChannels)", offsetof(ALCSPlayer, maxChannels)) \
    X("offsetof(ALCSPlayer, debugFlags)", offsetof(ALCSPlayer, debugFlags)) \
    X("offsetof(ALCSPlayer, nextEvent)", offsetof(ALCSPlayer, nextEvent)) \
    X("offsetof(ALCSPlayer, evtq)", offsetof(ALCSPlayer, evtq)) \
    X("offsetof(ALCSPlayer, frameTime)", offsetof(ALCSPlayer, frameTime)) \
    X("offsetof(ALCSPlayer, chanState)", offsetof(ALCSPlayer, chanState)) \
    X("offsetof(ALCSPlayer, vAllocHead)", offsetof(ALCSPlayer, vAllocHead)) \
    X("offsetof(ALCSPlayer, vAllocTail)", offsetof(ALCSPlayer, vAllocTail)) \
    X("offsetof(ALCSPlayer, vFreeList)", offsetof(ALCSPlayer, vFreeList)) \
    X("offsetof(ALCSPlayer, initOsc)", offsetof(ALCSPlayer, initOsc)) \
    X("offsetof(ALCSPlayer, updateOsc)", offsetof(ALCSPlayer, updateOsc)) \
    X("offsetof(ALCSPlayer, stopOsc)", offsetof(ALCSPlayer, stopOsc)) \
    X("offsetof(ALCSeq, base)", offsetof(ALCSeq, base)) \
    X("offsetof(ALCSeq, validTracks)", offsetof(ALCSeq, validTracks)) \
    X("offsetof(ALCSeq, qnpt)", offsetof(ALCSeq, qnpt)) \
    X("offsetof(ALCSeq, lastTicks)", offsetof(ALCSeq, lastTicks)) \
    X("offsetof(ALCSeq, lastDeltaTicks)", offsetof(ALCSeq, lastDeltaTicks)) \
    X("offsetof(ALCSeq, deltaFlag)", offsetof(ALCSeq, deltaFlag)) \
    X("offsetof(ALCSeq, curLoc)", offsetof(ALCSeq, curLoc)) \
    X("offsetof(ALCSeq, curBUPtr)", offsetof(ALCSeq, curBUPtr)) \
    X("offsetof(ALCSeq, curBULen)", offsetof(ALCSeq, curBULen)) \
    X("offsetof(ALCSeq, lastStatus)", offsetof(ALCSeq, lastStatus)) \
    X("offsetof(ALCSeq, evtDeltaTicks)", offsetof(ALCSeq, evtDeltaTicks)) \
    X("offsetof(ALCSeqMarker, validTracks)", offsetof(ALCSeqMarker, validTracks)) \
    X("offsetof(ALCSeqMarker, lastTicks)", offsetof(ALCSeqMarker, lastTicks)) \
    X("offsetof(ALCSeqMarker, lastDeltaTicks)", offsetof(ALCSeqMarker, lastDeltaTicks)) \
    X("offsetof(ALCSeqMarker, curLoc)", offsetof(ALCSeqMarker, curLoc)) \
    X("offsetof(ALCSeqMarker, curBUPtr)", offsetof(ALCSeqMarker, curBUPtr)) \
    X("offsetof(ALCSeqMarker, curBULen)", offsetof(ALCSeqMarker, curBULen)) \
    X("offsetof(ALCSeqMarker, lastStatus)", offsetof(ALCSeqMarker, lastStatus)) \
    X("offsetof(ALCSeqMarker, evtDeltaTicks)", offsetof(ALCSeqMarker, evtDeltaTicks)) \
    X("offsetof(ALEvent, msg.vol.voice)", offsetof(ALEvent, msg.vol.voice)) \
    X("offsetof(ALEvent, msg.vol.delta)", offsetof(ALEvent, msg.vol.delta)) \
    X("offsetof(ALEvent, msg.vol.vol)", offsetof(ALEvent, msg.vol.vol)) \
    X("offsetof(ALEvent, msg.note.voice)", offsetof(ALEvent, msg.note.voice)) \
    X("offsetof(ALEvent, msg.midi.ticks)", offsetof(ALEvent, msg.midi.ticks)) \
    X("offsetof(ALEvent, msg.midi.status)", offsetof(ALEvent, msg.midi.status)) \
    X("offsetof(ALEvent, msg.midi.byte1)", offsetof(ALEvent, msg.midi.byte1)) \
    X("offsetof(ALEvent, msg.midi.byte2)", offsetof(ALEvent, msg.midi.byte2)) \
    X("offsetof(ALEvent, msg.midi.duration)", offsetof(ALEvent, msg.midi.duration)) \
    X("offsetof(ALEvent, msg.tempo.ticks)", offsetof(ALEvent, msg.tempo.ticks)) \
    X("offsetof(ALEvent, msg.tempo.status)", offsetof(ALEvent, msg.tempo.status)) \
    X("offsetof(ALEvent, msg.tempo.type)", offsetof(ALEvent, msg.tempo.type)) \
    X("offsetof(ALEvent, msg.tempo.byte1)", offsetof(ALEvent, msg.tempo.byte1)) \
    X("offsetof(ALEvent, msg.tempo.byte2)", offsetof(ALEvent, msg.tempo.byte2)) \
    X("offsetof(ALEvent, msg.tempo.byte3)", offsetof(ALEvent, msg.tempo.byte3)) \
    X("offsetof(ALEvent, msg.end.status)", offsetof(ALEvent, msg.end.status)) \
    X("offsetof(ALEvent, msg.end.type)", offsetof(ALEvent, msg.end.type)) \
    X("offsetof(ALEvent, msg.spvol.vol)", offsetof(ALEvent, msg.spvol.vol)) \
    X("offsetof(ALEvent, msg.sppriority.chan)", offsetof(ALEvent, msg.sppriority.chan)) \
    X("offsetof(ALEvent, msg.sppriority.priority)", offsetof(ALEvent, msg.sppriority.priority)) \
    X("offsetof(ALEvent, msg.spseq.seq)", offsetof(ALEvent, msg.spseq.seq)) \
    X("offsetof(ALEvent, msg.spbank.bank)", offsetof(ALEvent, msg.spbank.bank)) \
    X("offsetof(ALEvent, msg.loop.start)", offsetof(ALEvent, msg.loop.start)) \
    X("offsetof(ALEvent, msg.loop.end)", offsetof(ALEvent, msg.loop.end)) \
    X("offsetof(ALEvent, msg.loop.count)", offsetof(ALEvent, msg.loop.count)) \
    X("offsetof(ALEvent, msg.osc.vs)", offsetof(ALEvent, msg.osc.vs)) \
    X("offsetof(ALEvent, msg.osc.oscState)", offsetof(ALEvent, msg.osc.oscState)) \
    X("offsetof(ALEvent, msg.osc.chan)", offsetof(ALEvent, msg.osc.chan)) \
    X("sizeof(SssvAlCspEvent)", sizeof(SssvAlCspEvent)) \
    X("offsetof(SssvAlCspEvent, voice)", offsetof(SssvAlCspEvent, voice)) \
    X("offsetof(SssvAlCspEvent, generation)", offsetof(SssvAlCspEvent, generation)) \
    X("offsetof(SssvAlCspEvent, tag)", offsetof(SssvAlCspEvent, tag)) \
    X("offsetof(ALEnvelope, attackTime)", offsetof(ALEnvelope, attackTime)) \
    X("offsetof(ALEnvelope, decayTime)", offsetof(ALEnvelope, decayTime)) \
    X("offsetof(ALEnvelope, releaseTime)", offsetof(ALEnvelope, releaseTime)) \
    X("offsetof(ALEnvelope, attackVolume)", offsetof(ALEnvelope, attackVolume)) \
    X("offsetof(ALEnvelope, decayVolume)", offsetof(ALEnvelope, decayVolume)) \
    X("offsetof(ALKeyMap, velocityMin)", offsetof(ALKeyMap, velocityMin)) \
    X("offsetof(ALKeyMap, velocityMax)", offsetof(ALKeyMap, velocityMax)) \
    X("offsetof(ALKeyMap, keyMin)", offsetof(ALKeyMap, keyMin)) \
    X("offsetof(ALKeyMap, keyMax)", offsetof(ALKeyMap, keyMax)) \
    X("offsetof(ALKeyMap, keyBase)", offsetof(ALKeyMap, keyBase)) \
    X("offsetof(ALKeyMap, detune)", offsetof(ALKeyMap, detune)) \
    X("offsetof(ALWaveTable, base)", offsetof(ALWaveTable, base)) \
    X("offsetof(ALWaveTable, len)", offsetof(ALWaveTable, len)) \
    X("offsetof(ALWaveTable, type)", offsetof(ALWaveTable, type)) \
    X("offsetof(ALWaveTable, flags)", offsetof(ALWaveTable, flags)) \
    X("offsetof(ALSound, envelope)", offsetof(ALSound, envelope)) \
    X("offsetof(ALSound, keyMap)", offsetof(ALSound, keyMap)) \
    X("offsetof(ALSound, wavetable)", offsetof(ALSound, wavetable)) \
    X("offsetof(ALSound, samplePan)", offsetof(ALSound, samplePan)) \
    X("offsetof(ALSound, sampleVolume)", offsetof(ALSound, sampleVolume)) \
    X("offsetof(ALSound, flags)", offsetof(ALSound, flags)) \
    X("offsetof(ALInstrument, volume)", offsetof(ALInstrument, volume)) \
    X("offsetof(ALInstrument, pan)", offsetof(ALInstrument, pan)) \
    X("offsetof(ALInstrument, priority)", offsetof(ALInstrument, priority)) \
    X("offsetof(ALInstrument, bendRange)", offsetof(ALInstrument, bendRange)) \
    X("offsetof(ALInstrument, soundCount)", offsetof(ALInstrument, soundCount)) \
    X("offsetof(ALInstrument, soundArray)", offsetof(ALInstrument, soundArray)) \
    X("offsetof(ALBank, instCount)", offsetof(ALBank, instCount)) \
    X("offsetof(ALBank, flags)", offsetof(ALBank, flags)) \
    X("offsetof(ALBank, sampleRate)", offsetof(ALBank, sampleRate)) \
    X("offsetof(ALBank, percussion)", offsetof(ALBank, percussion)) \
    X("offsetof(ALBank, instArray)", offsetof(ALBank, instArray)) \
    X("offsetof(ALSeq, base)", offsetof(ALSeq, base)) \
    X("offsetof(ALSeq, curPtr)", offsetof(ALSeq, curPtr)) \
    X("offsetof(ALSeq, lastTicks)", offsetof(ALSeq, lastTicks)) \
    X("offsetof(ALSeq, qnpt)", offsetof(ALSeq, qnpt)) \
    X("offsetof(ALSeq, division)", offsetof(ALSeq, division)) \
    X("offsetof(ALSeqMarker, curPtr)", offsetof(ALSeqMarker, curPtr)) \
    X("offsetof(ALSeqMarker, lastTicks)", offsetof(ALSeqMarker, lastTicks)) \
    X("offsetof(ALSeqMarker, curTicks)", offsetof(ALSeqMarker, curTicks)) \
    X("offsetof(ALSndpConfig, maxSounds)", offsetof(ALSndpConfig, maxSounds)) \
    X("offsetof(ALSndpConfig, maxEvents)", offsetof(ALSndpConfig, maxEvents)) \
    X("offsetof(ALSndpConfig, heap)", offsetof(ALSndpConfig, heap)) \
    X("offsetof(ALSndPlayer, node)", offsetof(ALSndPlayer, node)) \
    X("offsetof(ALSndPlayer, evtq)", offsetof(ALSndPlayer, evtq)) \
    X("offsetof(ALSndPlayer, nextEvent)", offsetof(ALSndPlayer, nextEvent)) \
    X("offsetof(ALSndPlayer, drvr)", offsetof(ALSndPlayer, drvr)) \
    X("offsetof(ALSndPlayer, target)", offsetof(ALSndPlayer, target)) \
    X("offsetof(ALSndPlayer, sndState)", offsetof(ALSndPlayer, sndState)) \
    X("offsetof(ALSndPlayer, maxSounds)", offsetof(ALSndPlayer, maxSounds)) \
    X("offsetof(ALSndPlayer, frameTime)", offsetof(ALSndPlayer, frameTime)) \
    X("offsetof(ALSndPlayer, nextDelta)", offsetof(ALSndPlayer, nextDelta)) \
    X("offsetof(ALSndPlayer, curTime)", offsetof(ALSndPlayer, curTime)) \
    X("AL_USEC_PER_FRAME", AL_USEC_PER_FRAME) \
    X("AL_GAIN_CHANGE_TIME", AL_GAIN_CHANGE_TIME) \
    X("AL_EVTQ_END", AL_EVTQ_END) \
    X("AL_STOPPED", AL_STOPPED) \
    X("AL_PLAYING", AL_PLAYING) \
    X("AL_STOPPING", AL_STOPPING) \
    X("AL_PAN_CENTER", AL_PAN_CENTER) \
    X("AL_PAN_LEFT", AL_PAN_LEFT) \
    X("AL_PAN_RIGHT", AL_PAN_RIGHT) \
    X("AL_VOL_FULL", AL_VOL_FULL) \
    X("AL_DEFAULT_PRIORITY", AL_DEFAULT_PRIORITY) \
    X("AL_SUSTAIN", AL_SUSTAIN) \
    X("AL_FX_NONE", AL_FX_NONE) \
    X("AL_FX_SMALLROOM", AL_FX_SMALLROOM) \
    X("AL_FX_BIGROOM", AL_FX_BIGROOM) \
    X("AL_FX_CHORUS", AL_FX_CHORUS) \
    X("AL_FX_FLANGE", AL_FX_FLANGE) \
    X("AL_FX_ECHO", AL_FX_ECHO) \
    X("AL_FX_CUSTOM", AL_FX_CUSTOM) \
    X("AL_BANK_VERSION", AL_BANK_VERSION) \
    X("AL_SEQBANK_VERSION", AL_SEQBANK_VERSION) \
    X("AL_ADPCM_WAVE", AL_ADPCM_WAVE) \
    X("AL_RAW16_WAVE", AL_RAW16_WAVE) \
    X("AL_PHASE_ATTACK", AL_PHASE_ATTACK) \
    X("AL_PHASE_DECAY", AL_PHASE_DECAY) \
    X("AL_PHASE_SUSTAIN", AL_PHASE_SUSTAIN) \
    X("AL_PHASE_RELEASE", AL_PHASE_RELEASE) \
    X("AL_PHASE_SUSTREL", AL_PHASE_SUSTREL) \
    X("AL_SEQ_REF_EVT", AL_SEQ_REF_EVT) \
    X("AL_SEQ_MIDI_EVT", AL_SEQ_MIDI_EVT) \
    X("AL_SEQP_MIDI_EVT", AL_SEQP_MIDI_EVT) \
    X("AL_TEMPO_EVT", AL_TEMPO_EVT) \
    X("AL_SEQ_END_EVT", AL_SEQ_END_EVT) \
    X("AL_NOTE_END_EVT", AL_NOTE_END_EVT) \
    X("AL_SEQP_ENV_EVT", AL_SEQP_ENV_EVT) \
    X("AL_SEQP_META_EVT", AL_SEQP_META_EVT) \
    X("AL_SEQP_PROG_EVT", AL_SEQP_PROG_EVT) \
    X("AL_SEQP_API_EVT", AL_SEQP_API_EVT) \
    X("AL_SEQP_VOL_EVT", AL_SEQP_VOL_EVT) \
    X("AL_SEQP_LOOP_EVT", AL_SEQP_LOOP_EVT) \
    X("AL_SEQP_PRIORITY_EVT", AL_SEQP_PRIORITY_EVT) \
    X("AL_SEQP_SEQ_EVT", AL_SEQP_SEQ_EVT) \
    X("AL_SEQP_BANK_EVT", AL_SEQP_BANK_EVT) \
    X("AL_SEQP_PLAY_EVT", AL_SEQP_PLAY_EVT) \
    X("AL_SEQP_STOP_EVT", AL_SEQP_STOP_EVT) \
    X("AL_SEQP_STOPPING_EVT", AL_SEQP_STOPPING_EVT) \
    X("AL_TRACK_END", AL_TRACK_END) \
    X("AL_CSP_LOOPSTART", AL_CSP_LOOPSTART) \
    X("AL_CSP_LOOPEND", AL_CSP_LOOPEND) \
    X("AL_CSP_NOTEOFF_EVT", AL_CSP_NOTEOFF_EVT) \
    X("AL_TREM_OSC_EVT", AL_TREM_OSC_EVT) \
    X("AL_VIB_OSC_EVT", AL_VIB_OSC_EVT) \
    X("AL_MIDI_NoteOff", AL_MIDI_NoteOff) \
    X("AL_MIDI_NoteOn", AL_MIDI_NoteOn) \
    X("AL_MIDI_PolyKeyPressure", AL_MIDI_PolyKeyPressure) \
    X("AL_MIDI_ControlChange", AL_MIDI_ControlChange) \
    X("AL_MIDI_ProgramChange", AL_MIDI_ProgramChange) \
    X("AL_MIDI_ChannelPressure", AL_MIDI_ChannelPressure) \
    X("AL_MIDI_PitchBendChange", AL_MIDI_PitchBendChange) \
    X("AL_MIDI_Meta", AL_MIDI_Meta) \
    X("AL_MIDI_VOLUME_CTRL", AL_MIDI_VOLUME_CTRL) \
    X("AL_MIDI_PAN_CTRL", AL_MIDI_PAN_CTRL) \
    X("AL_MIDI_PRIORITY_CTRL", AL_MIDI_PRIORITY_CTRL) \
    X("AL_MIDI_SUSTAIN_CTRL", AL_MIDI_SUSTAIN_CTRL) \
    X("AL_MIDI_FX1_CTRL", AL_MIDI_FX1_CTRL) \
    X("AL_MIDI_FX3_CTRL", AL_MIDI_FX3_CTRL) \
    X("AL_MIDI_META_TEMPO", AL_MIDI_META_TEMPO) \
    X("AL_MIDI_META_EOT", AL_MIDI_META_EOT) \
    X("AL_CMIDI_BLOCK_CODE", AL_CMIDI_BLOCK_CODE) \
    X("AL_CMIDI_LOOPSTART_CODE", AL_CMIDI_LOOPSTART_CODE) \
    X("AL_CMIDI_LOOPEND_CODE", AL_CMIDI_LOOPEND_CODE) \
    X("AL_MAX_CHANNELS", AL_MAX_CHANNELS)

static const SssvAbiEntry kEntries[] = {
#define ENTRY(name, value) { name, (uint64_t)(value) },
    ABI_ENTRIES(ENTRY)
#undef ENTRY
};

#ifdef SSSV_ABI_PINNED
const SssvAbiEntry* ssv_abi_pinned_entries(size_t* count) {
#else
const SssvAbiEntry* ssv_abi_compat_entries(size_t* count) {
#endif
    if (count != NULL) {
        *count = sizeof(kEntries) / sizeof(kEntries[0]);
    }
    return kEntries;
}
#else /* SSSV_ABI_MAIN */
typedef struct {
    const char* name;
    uint64_t value;
} SssvAbiEntry;

extern const SssvAbiEntry* ssv_abi_pinned_entries(size_t* count);
extern const SssvAbiEntry* ssv_abi_compat_entries(size_t* count);

int main(void) {
    size_t pinned_count = 0;
    size_t compat_count = 0;
    const SssvAbiEntry* pinned = ssv_abi_pinned_entries(&pinned_count);
    const SssvAbiEntry* compat = ssv_abi_compat_entries(&compat_count);
    int failures = 0;
    if (pinned_count != compat_count || pinned_count == 0) {
        printf("FAIL count pinned=%zu compat=%zu\n", pinned_count, compat_count);
        return 1;
    }
    for (size_t i = 0; i < pinned_count; ++i) {
        if (strcmp(pinned[i].name, compat[i].name) != 0) {
            printf("FAIL name[%zu] pinned=%s compat=%s\n", i,
                   pinned[i].name, compat[i].name);
            ++failures;
            continue;
        }
        if (pinned[i].value != compat[i].value) {
            printf("FAIL %s pinned=%llu compat=%llu\n", pinned[i].name,
                   (unsigned long long)pinned[i].value,
                   (unsigned long long)compat[i].value);
            ++failures;
        }
    }
    printf("ABI_COMPARE entries=%zu failures=%d\n", pinned_count, failures);
    printf("RESULT: %s failures=%d\n", failures == 0 ? "PASS" : "FAIL",
           failures);
    return failures == 0 ? 0 : 1;
}
#endif
