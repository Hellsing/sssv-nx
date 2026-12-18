/*
 * Session 55 bounded production-path playback coverage for every original SFX
 * bank instrument (ALSndPlayer -> synth -> mixer PCM).
 *
 * Uses the production native bank parser, ALSndPlayer and synth against the
 * local owner ROM (returns 77 without a ROM). Writes a local-only JSON report
 * under the gitignored out/ tree; no ROM bytes are committed or printed.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include <ultra64.h>
#include <PR/libaudio.h>

#include "sssvnx_audio_hooks.h"
#include "pitch.h"

#define BANK2_FILE_START 0x1B6510u
#define BANK2_FILE_END   0x1C7C80u
#define TABLE2_START     0x1C7C80u
#define FRAME_SAMPLES    512u

static int g_checks;
static int g_failures;
static void expect_int(const char* label, int64_t got, int64_t want) {
    ++g_checks;
    if (got != want) {
        ++g_failures;
        printf("FAIL %s got=%lld want=%lld\n", label, (long long)got, (long long)want);
    }
}
static void expect_true(const char* label, int cond) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        printf("FAIL %s\n", label);
    }
}

static uint8_t* g_rom;
static size_t g_rom_size;
static uint8_t g_heap_storage[192 * 1024];
static int16_t g_out[FRAME_SAMPLES * 2];
static uint32_t g_out_token = 0x20000555u;
static void* resolve_token(uint32_t token) {
    return token == g_out_token ? (void*)g_out : NULL;
}
static ALMicroTime idle_handler(void* node) {
    (void)node;
    return 16000;
}

static int render_block(void) {
    Acmd cmds[4];
    s32 cmd_len = 0;
    memset(g_out, 0, sizeof(g_out));
    alAudioFrame(cmds, &cmd_len, (s16*)(uintptr_t)g_out_token, FRAME_SAMPLES);
    return (int)cmd_len;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        printf("usage: audio_sfx_mixed_coverage_host_test <rom.z64> [report.json]\n");
        return 2;
    }
    FILE* rf = fopen(argv[1], "rb");
    if (rf == NULL) {
        printf("RESULT: SKIP missing_rom\n");
        return 77;
    }
    fseek(rf, 0, SEEK_END);
    const long rom_len = ftell(rf);
    fseek(rf, 0, SEEK_SET);
    if (rom_len <= 0) {
        fclose(rf);
        printf("RESULT: FAIL rom_empty\n");
        return 1;
    }
    g_rom_size = (size_t)rom_len;
    g_rom = (uint8_t*)malloc(g_rom_size);
    if (g_rom == NULL || fread(g_rom, 1, g_rom_size, rf) != g_rom_size) {
        fclose(rf);
        printf("RESULT: FAIL rom_read\n");
        return 1;
    }
    fclose(rf);
    if ((uint64_t)BANK2_FILE_END > g_rom_size) {
        free(g_rom);
        printf("RESULT: FAIL rom_size\n");
        return 1;
    }

    sssv_audio_runtime_reset();
    sssv_audio_runtime_set_rom(g_rom, (uint32_t)g_rom_size);
    sssv_audio_runtime_set_output_resolver(resolve_token);

    ALHeap hp;
    alHeapInit(&hp, g_heap_storage, sizeof(g_heap_storage));
    const uint32_t bank_bytes = BANK2_FILE_END - BANK2_FILE_START;
    uint8_t* bank_buf = (uint8_t*)alHeapDBAlloc(NULL, 0, &hp, 1,
                                                (s32)bank_bytes);
    expect_true("mixed bank alloc", bank_buf != NULL);
    if (bank_buf == NULL) {
        free(g_rom);
        printf("RESULT: FAIL bank_alloc\n");
        return 1;
    }
    memcpy(bank_buf, g_rom + BANK2_FILE_START, bank_bytes);
    alBnkfNew((ALBankFile*)bank_buf, (u8*)(uintptr_t)TABLE2_START);
    expect_int("mixed bank parse failure", sssv_audio_failed(), 0);
    if (sssv_audio_failed() || ((ALBankFile*)bank_buf)->bankCount < 1) {
        free(g_rom);
        printf("RESULT: FAIL bank_parse\n");
        return 1;
    }
    ALBank* bank = ((ALBankFile*)bank_buf)->bankArray[0];
    expect_int("mixed bank instCount", bank != NULL ? bank->instCount : 0, 345);
    if (bank == NULL || bank->instCount <= 298) {
        free(g_rom);
        printf("RESULT: FAIL bank_shape\n");
        return 1;
    }

    static ALGlobals globals;
    memset(&globals, 0, sizeof(globals));
    ALSynConfig syn;
    memset(&syn, 0, sizeof(syn));
    syn.maxVVoices = 24;
    syn.maxPVoices = 2;
    syn.maxUpdates = 180;
    syn.outputRate = 32000;
    syn.fxType = AL_FX_NONE;
    syn.heap = &hp;
    alInit(&globals, &syn);
    static ALPlayer idle;
    memset(&idle, 0, sizeof(idle));
    idle.handler = idle_handler;
    alSynAddPlayer(&globals.drvr, &idle);

    ALSndpConfig scfg;
    memset(&scfg, 0, sizeof(scfg));
    scfg.maxSounds = 1;
    scfg.maxEvents = 64;
    scfg.heap = &hp;
    static ALSndPlayer sndp;
    memset(&sndp, 0, sizeof(sndp));
    alSndpNew(&sndp, &scfg);
    expect_int("mixed sndp new failure", sssv_audio_failed(), 0);

    FILE* report = NULL;
    if (argc > 2 && argv[2][0] != '\0') {
        report = fopen(argv[2], "wb");
    }
    int valid_ids = 0;
    int empty_ids = 0;
    int alloc_failures = 0;
    int start_failures = 0;
    int cleanup_failures = 0;
    int silent_ids = 0;
    int forced_stops = 0;
    int natural_stops = 0;
    int total_blocks = 0;
    if (report != NULL) {
        fprintf(report,
            "{\n  \"bank2_instCount\": 345,\n  \"sounds\": [\n");
    }
    int first_json = 1;
    for (int id = 0; id <= 298; ++id) {
        ALInstrument* inst = bank->instArray[id];
        const int empty = inst == NULL || inst->soundCount <= 0 ||
                          inst->soundArray[0] == NULL;
        if (empty) {
            ++empty_ids;
            if (report != NULL) {
                fprintf(report, "%s    {\"id\": %d, \"empty\": true}",
                        first_json ? "" : ",\n", id);
                first_json = 0;
            }
            continue;
        }
        ++valid_ids;
        ALSound* sound = inst->soundArray[0];
        const f32 pitch = D_801546E8[id];
        const int is_loop = sound->wavetable != NULL &&
            ((sound->wavetable->type == AL_ADPCM_WAVE &&
              sound->wavetable->waveInfo.adpcmWave.loop != NULL &&
              sound->wavetable->waveInfo.adpcmWave.loop->count != 0) ||
             (sound->wavetable->type == AL_RAW16_WAVE &&
              sound->wavetable->waveInfo.rawWave.loop != NULL &&
              sound->wavetable->waveInfo.rawWave.loop->count != 0));
        const int decaying =
            (uint32_t)sound->envelope->decayTime != 0xFFFFFFFFu;

        SssvAudioRuntimeMetrics m0, m1;
        sssv_audio_get_runtime_metrics(&m0);
        const ALSndId sid = alSndpAllocate(&sndp, sound);
        int alloc_ok = sid >= 0;
        if (!alloc_ok) ++alloc_failures;
        uint64_t frames_rendered = 0;
        uint64_t nonzero = 0;
        uint64_t peak = 0;
        uint64_t clipped = 0;
        double sum_sq = 0.0;
        int blocks = 0;
        int forced = 0;
        int natural = 0;
        int64_t state = AL_STOPPED;
        if (alloc_ok) {
            alSndpSetSound(&sndp, sid);
            alSndpSetPitch(&sndp, pitch);
            alSndpSetVol(&sndp, 0x5500);
            alSndpSetFXMix(&sndp, 0);
            alSndpPlay(&sndp);
            const int block_limit = (!decaying && is_loop) ? 160 : 320;
            const int loop_bound = is_loop ? 64 : block_limit;
            for (int b = 0; b < block_limit; ++b) {
                render_block();
                ++blocks;
                frames_rendered += FRAME_SAMPLES;
                for (uint32_t i = 0; i < FRAME_SAMPLES * 2u; ++i) {
                    const int16_t v = g_out[i];
                    if (v != 0) ++nonzero;
                    const uint64_t a = v < 0 ? (uint64_t)(-(int64_t)v)
                                             : (uint64_t)v;
                    if (a > peak) peak = a;
                    if (v == 32767 || v == -32768) ++clipped;
                    sum_sq += (double)v * (double)v;
                }
                state = alSndpGetState(&sndp);
                if (state == AL_STOPPED) {
                    if (!forced) natural = 1;
                    break;
                }
                if (b + 1 >= loop_bound) {
                    alSndpStop(&sndp);
                    forced = 1;
                }
            }
            if (state != AL_STOPPED) {
                if (!forced) {
                    alSndpStop(&sndp);
                    forced = 1;
                }
                for (int b = 0; b < 64; ++b) {
                    render_block();
                    ++blocks;
                    frames_rendered += FRAME_SAMPLES;
                    state = alSndpGetState(&sndp);
                    if (state == AL_STOPPED) break;
                }
            }
            if (state != AL_STOPPED) {
                ++cleanup_failures;
            }
            alSndpDeallocate(&sndp, sid);
        }
        total_blocks += blocks;
        sssv_audio_get_runtime_metrics(&m1);
        const uint64_t voices_started = m1.sfx_voices_started - m0.sfx_voices_started;
        const uint64_t voices_freed = m1.sfx_voices_freed - m0.sfx_voices_freed;
        if (alloc_ok && voices_started != 1) ++start_failures;
        if (alloc_ok && voices_freed != 1) ++cleanup_failures;
        if (peak == 0) ++silent_ids;
        if (forced) ++forced_stops;
        if (natural) ++natural_stops;
        const double rms = frames_rendered > 0
            ? sqrt(sum_sq / (double)(frames_rendered * 2u)) : 0.0;
        if (report != NULL) {
            fprintf(report,
                "%s    {\"id\": %d, \"empty\": false, \"native_pitch\": %.9f, "
                "\"loop\": %d, \"allocation_ok\": %d, \"voices_started\": %llu, "
                "\"voices_freed\": %llu, \"blocks\": %d, \"frames\": %llu, "
                "\"natural_stop\": %d, \"forced_stop\": %d, \"nonzero\": %llu, "
                "\"peak\": %llu, \"rms\": %.3f, \"clipped\": %llu, "
                "\"first_failure\": \"%s\"}",
                first_json ? "" : ",\n", id, (double)pitch, is_loop,
                alloc_ok, (unsigned long long)voices_started,
                (unsigned long long)voices_freed, blocks,
                (unsigned long long)frames_rendered, natural, forced,
                (unsigned long long)nonzero, (unsigned long long)peak,
                rms, (unsigned long long)clipped,
                sssv_audio_failed() ? sssv_audio_failure_reason() : "none");
            first_json = 0;
        }
        if (id >= 288 && id <= 298) {
            printf("MIXED_NEWSCASTER id=%d pitch=%.2f blocks=%d frames=%llu "
                   "nonzero=%llu peak=%llu rms=%.1f forced=%d failure=%s\n",
                   id, (double)pitch, blocks,
                   (unsigned long long)frames_rendered,
                   (unsigned long long)nonzero, (unsigned long long)peak,
                   rms, forced, sssv_audio_failed() ? sssv_audio_failure_reason() : "none");
            expect_true("mixed newscaster audible", peak > 3000);
            expect_true("mixed newscaster not forced", forced == 0);
        }
        if (id == 157 || id == 158) {
            printf("MIXED_ENVELOPE_CONTROL id=%d peak=%llu nonzero=%llu\n",
                   id, (unsigned long long)peak,
                   (unsigned long long)nonzero);
            expect_true("attack/decay envelope control audible", peak > 100);
        }
    }
    if (report != NULL) {
        fprintf(report,
            "\n  ],\n  \"valid_ids\": %d,\n  \"empty_ids\": %d,\n"
            "  \"allocation_failures\": %d,\n  \"start_failures\": %d,\n"
            "  \"cleanup_failures\": %d,\n  \"silent_valid_ids\": %d,\n"
            "  \"forced_stops\": %d,\n  \"natural_stops\": %d,\n"
            "  \"total_blocks\": %d\n}\n",
            valid_ids, empty_ids, alloc_failures, start_failures,
            cleanup_failures, silent_ids, forced_stops, natural_stops,
            total_blocks);
        fclose(report);
    }
    printf("MIXED_SUMMARY valid=%d empty=%d alloc_fail=%d start_fail=%d "
           "cleanup_fail=%d silent=%d forced_stops=%d natural_stops=%d "
           "blocks=%d failed=%d\n",
           valid_ids, empty_ids, alloc_failures, start_failures,
           cleanup_failures, silent_ids, forced_stops, natural_stops,
           total_blocks, sssv_audio_failed());
    expect_int("mixed valid ids", valid_ids, 262);
    expect_int("mixed empty ids", empty_ids, 37);
    expect_int("mixed allocation failures", alloc_failures, 0);
    expect_int("mixed start failures", start_failures, 0);
    expect_int("mixed cleanup failures", cleanup_failures, 0);
    expect_int("mixed silent valid ids", silent_ids, 0);
    expect_int("mixed forced loop stops", forced_stops, 45);
    expect_int("mixed natural stops", natural_stops, 217);
    expect_int("mixed stop accounting", forced_stops + natural_stops, valid_ids);
    expect_int("mixed runtime clear", sssv_audio_failed(), 0);

    alClose(&globals);
    free(g_rom);
    printf("RESULT: %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
