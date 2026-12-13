/*
 * N07-deferred audio boundary for the first native run (M04A N07).
 *
 * The game's `initialise_audio` is not called on this route: it would allocate
 * from an audio heap, DMA two banks and start the AL synth thread, and the
 * synthesis half of libaudio is a MIPS `libultra_rom.a` that has no source in
 * the pin. Instead the game keeps `gAudioInitialized == 0`, and every
 * game-facing audio entry point returns early (verified against
 * src.us/core/audiomgr.c). The symbols below exist only so the pinned
 * `audiomgr.c` / `csplayer.c` objects link.
 *
 * Two categories, deliberately different:
 *   * runtime no-ops: the guarded game code does call these with NULL state
 *     (for example `alSeqpStop(NULL)` from stop_all_sounds during an overlay
 *     load). They return a safe value and are counted.
 *   * initialisation / synthesis internals: nothing on this route may execute
 *     them. A call is a visible fatal error, not a silent no-op.
 *
 * The signatures are the game SDK's, taken from include/2.0I/PR/libaudio.h and
 * from the call sites in csplayer.c for the library-internal `__` functions.
 */

#include <switch.h>

#include <stdio.h>

#include <ultra64.h>
#include "seqp.h"
#include "cseq.h"

static u32 s_audio_noops;
static ALGlobals s_audio_globals_storage;
ALGlobals* alGlobals = &s_audio_globals_storage;

u32 sssv_native_audio_noop_count(void) {
    return s_audio_noops;
}

static void audio_unexpected(const char* name) {
    printf("SSSV_NATIVE_FATAL audio_stub_called name=%s audio=disabled\n", name);
    fflush(stdout);
    appletExit();
}

#define AUDIO_UNEXPECTED(name) audio_unexpected(name)

/* ---- runtime no-ops (called with NULL state by guarded game code) -------- */
void alClose(ALGlobals* glob) { (void)glob; ++s_audio_noops; }
void alHeapInit(ALHeap* hp, u8* base, s32 len) { (void)hp; (void)base; (void)len; ++s_audio_noops; }
void alLink(ALLink* element, ALLink* after) { (void)element; (void)after; ++s_audio_noops; }
void alUnlink(ALLink* element) { (void)element; ++s_audio_noops; }
void alEvtqNew(ALEventQueue* evtq, ALEventListItem* items, s32 itemCount) {
    (void)evtq; (void)items; (void)itemCount; ++s_audio_noops;
}
void alEvtqPostEvent(ALEventQueue* evtq, ALEvent* evt, ALMicroTime delta) {
    (void)evtq; (void)evt; (void)delta; ++s_audio_noops;
}
ALMicroTime alEvtqNextEvent(ALEventQueue* evtq, ALEvent* evt) {
    (void)evtq; (void)evt; ++s_audio_noops; return 0;
}
void alEvtqFlushType(ALEventQueue* evtq, s16 type) { (void)evtq; (void)type; ++s_audio_noops; }
void alCSeqNextEvent(ALCSeq* seq, ALEvent* evt) { (void)seq; (void)evt; ++s_audio_noops; }
f32 alCents2Ratio(s32 cents) { (void)cents; ++s_audio_noops; return 1.0f; }

void alSeqpPlay(ALSeqPlayer* seqp) { (void)seqp; ++s_audio_noops; }
void alSeqpStop(ALSeqPlayer* seqp) { (void)seqp; ++s_audio_noops; }
void alSeqpSetBank(ALSeqPlayer* seqp, ALBank* b) { (void)seqp; (void)b; ++s_audio_noops; }
void alSeqpSetSeq(ALSeqPlayer* seqp, ALSeq* seq) { (void)seqp; (void)seq; ++s_audio_noops; }
void alSeqpSetVol(ALSeqPlayer* seqp, s16 vol) { (void)seqp; (void)vol; ++s_audio_noops; }

void alSndpNew(ALSndPlayer* sndp, ALSndpConfig* c) { (void)sndp; (void)c; ++s_audio_noops; }
void alSndpPlay(ALSndPlayer* sndp) { (void)sndp; ++s_audio_noops; }
void alSndpStop(ALSndPlayer* sndp) { (void)sndp; ++s_audio_noops; }
void alSndpSetSound(ALSndPlayer* sndp, ALSndId id) { (void)sndp; (void)id; ++s_audio_noops; }
void alSndpSetVol(ALSndPlayer* sndp, s16 vol) { (void)sndp; (void)vol; ++s_audio_noops; }
void alSndpSetPan(ALSndPlayer* sndp, ALPan pan) { (void)sndp; (void)pan; ++s_audio_noops; }
void alSndpSetPitch(ALSndPlayer* sndp, f32 pitch) { (void)sndp; (void)pitch; ++s_audio_noops; }
void alSndpSetFXMix(ALSndPlayer* sndp, u8 mix) { (void)sndp; (void)mix; ++s_audio_noops; }
void alSndpDeallocate(ALSndPlayer* sndp, ALSndId id) { (void)sndp; (void)id; ++s_audio_noops; }
ALSndId alSndpAllocate(ALSndPlayer* sndp, ALSound* sound) {
    (void)sndp; (void)sound; ++s_audio_noops; return -1;
}
s32 alSndpGetState(ALSndPlayer* sndp) { (void)sndp; ++s_audio_noops; return 0; }

void alSynAddPlayer(ALSynth* s, ALPlayer* client) { (void)s; (void)client; ++s_audio_noops; }
s32 alSynAllocVoice(ALSynth* s, ALVoice* v, ALVoiceConfig* vc) {
    (void)s; (void)v; (void)vc; ++s_audio_noops; return -1;
}
void alSynFreeVoice(ALSynth* s, ALVoice* voice) { (void)s; (void)voice; ++s_audio_noops; }
void alSynSetVol(ALSynth* s, ALVoice* v, s16 vol, ALMicroTime delta) {
    (void)s; (void)v; (void)vol; (void)delta; ++s_audio_noops;
}
void alSynSetPitch(ALSynth* s, ALVoice* voice, f32 ratio) { (void)s; (void)voice; (void)ratio; ++s_audio_noops; }
void alSynSetPan(ALSynth* s, ALVoice* voice, ALPan pan) { (void)s; (void)voice; (void)pan; ++s_audio_noops; }
void alSynSetFXMix(ALSynth* s, ALVoice* voice, u8 fxmix) { (void)s; (void)voice; (void)fxmix; ++s_audio_noops; }
void alSynStopVoice(ALSynth* s, ALVoice* voice) { (void)s; (void)voice; ++s_audio_noops; }
void alSynStartVoiceParams(ALSynth* s, ALVoice* voice, ALWaveTable* w, f32 pitch, s16 vol,
                           ALPan pan, u8 fxmix, ALMicroTime t) {
    (void)s; (void)voice; (void)w; (void)pitch; (void)vol; (void)pan; (void)fxmix; (void)t;
    ++s_audio_noops;
}

/* ---- initialisation / synthesis internals: must never execute ----------- */
void alInit(ALGlobals* glob, ALSynConfig* c) { (void)glob; (void)c; AUDIO_UNEXPECTED("alInit"); }
void* alHeapDBAlloc(u8* file, s32 line, ALHeap* hp, s32 num, s32 size) {
    (void)file; (void)line; (void)hp; (void)num; (void)size;
    AUDIO_UNEXPECTED("alHeapDBAlloc");
    return NULL;
}
void alBnkfNew(ALBankFile* f, u8* table) { (void)f; (void)table; AUDIO_UNEXPECTED("alBnkfNew"); }
void alSeqFileNew(ALSeqFile* f, u8* base) { (void)f; (void)base; AUDIO_UNEXPECTED("alSeqFileNew"); }
void alCSeqNew(ALCSeq* seq, u8* ptr) { (void)seq; (void)ptr; AUDIO_UNEXPECTED("alCSeqNew"); }
Acmd* alAudioFrame(Acmd* cmdList, s32* cmdLen, s16* outBuf, s32 outLen) {
    (void)cmdList; (void)outBuf; (void)outLen;
    if (cmdLen != NULL) {
        *cmdLen = 0;
    }
    AUDIO_UNEXPECTED("alAudioFrame");
    return NULL;
}

void __initChanState(ALSeqPlayer* seqp) { (void)seqp; AUDIO_UNEXPECTED("__initChanState"); }
void __setInstChanState(ALSeqPlayer* seqp, ALInstrument* inst, s32 chan) {
    (void)seqp; (void)inst; (void)chan; AUDIO_UNEXPECTED("__setInstChanState");
}
ALVoiceState* __mapVoice(ALSeqPlayer* seqp, u8 key, u8 vel, u8 chan) {
    (void)seqp; (void)key; (void)vel; (void)chan; AUDIO_UNEXPECTED("__mapVoice");
    return NULL;
}
ALVoiceState* __lookupVoice(ALSeqPlayer* seqp, u8 key, u8 chan) {
    (void)seqp; (void)key; (void)chan; AUDIO_UNEXPECTED("__lookupVoice");
    return NULL;
}
ALSound* __lookupSoundQuick(ALSeqPlayer* seqp, u8 key, u8 vel, u8 chan) {
    (void)seqp; (void)key; (void)vel; (void)chan; AUDIO_UNEXPECTED("__lookupSoundQuick");
    return NULL;
}
ALMicroTime __vsDelta(ALVoiceState* vs, ALMicroTime t) {
    (void)vs; (void)t; AUDIO_UNEXPECTED("__vsDelta"); return 0;
}
s16 __vsVol(ALVoiceState* vs, ALSeqPlayer* seqp) { (void)vs; (void)seqp; AUDIO_UNEXPECTED("__vsVol"); return 0; }
ALPan __vsPan(ALVoiceState* vs, ALSeqPlayer* seqp) { (void)vs; (void)seqp; AUDIO_UNEXPECTED("__vsPan"); return 0; }
void __seqpStopOsc(ALSeqPlayer* seqp, ALVoiceState* vs) { (void)seqp; (void)vs; AUDIO_UNEXPECTED("__seqpStopOsc"); }
void __unmapVoice(ALSeqPlayer* seqp, ALVoice* voice) { (void)seqp; (void)voice; AUDIO_UNEXPECTED("__unmapVoice"); }
void __seqpReleaseVoice(ALSeqPlayer* seqp, ALVoice* voice, ALMicroTime delta) {
    (void)seqp; (void)voice; (void)delta; AUDIO_UNEXPECTED("__seqpReleaseVoice");
}
char __voiceNeedsNoteKill(ALSeqPlayer* seqp, ALVoice* voice, ALMicroTime killTime) {
    (void)seqp; (void)voice; (void)killTime; AUDIO_UNEXPECTED("__voiceNeedsNoteKill");
    return 0;
}
void __initFromBank(ALSeqPlayer* seqp, ALBank* b) { (void)seqp; (void)b; AUDIO_UNEXPECTED("__initFromBank"); }
char __alCSeqNextDelta(ALCSeq* seq, s32* deltaTicks) {
    (void)seq; (void)deltaTicks; AUDIO_UNEXPECTED("__alCSeqNextDelta"); return 0;
}
