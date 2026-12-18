/*
 * Session 55 original SFX bank coverage and raw sample verification.
 *
 * Uses the production native AL bank parser (alBnkfNew) and the production
 * VADPCM/raw16 PCM primitives (audio_mixer.c) against the local owner ROM.
 * No ROM bytes are embedded or printed; optional local-only report/WAV output
 * is written under the gitignored out/ tree.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include <ultra64.h>
#include <PR/libaudio.h>

#include "sssvnx_audio_hooks.h"
#include "audio_mixer.h"
#include "audio_al_internal.h"

/* Pinned original pitch table (source table, not ROM-derived). */
#include "pitch.h"

#define BANK1_FILE_START 0x12EDC0u
#define BANK1_FILE_END   0x133450u
#define TABLE1_START     0x133450u
#define TABLE2_START     0x1C7C80u
#define BANK2_FILE_START 0x1B6510u
#define BANK2_FILE_END   0x1C7C80u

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
static uint8_t g_heap_storage[96 * 1024];

typedef struct {
    int present;
    int empty;
    int sound_entries;
    int needs_multiple;
    const char* first_failure;
    int order;
    int npredictors;
    int wavetable_type;
    uint32_t base;
    uint32_t len;
    uint32_t loop_start;
    uint32_t loop_end;
    uint32_t loop_count;
    int loop_flag;
    int64_t attack;
    int64_t decay;
    int64_t release;
    int attack_volume;
    int decay_volume;
    int sample_pan;
    int sample_volume;
    uint64_t decoded_samples;
    uint64_t nonzero;
    uint64_t clipped;
    uint64_t peak;
    double rms;
    double duration_ms;
    uint64_t hash;
    uint32_t book_offset;
    int key_min;
    int key_max;
    int vel_min;
    int vel_max;
} SoundReport;

static uint8_t* load_bank_file(uint32_t start, uint32_t end, ALHeap* hp) {
    const uint32_t bytes = end - start;
    if ((uint64_t)start + bytes > g_rom_size) {
        return NULL;
    }
    uint8_t* buf = (uint8_t*)alHeapDBAlloc(NULL, 0, hp, 1, (s32)bytes);
    if (buf == NULL) {
        return NULL;
    }
    memcpy(buf, g_rom + start, bytes);
    return buf;
}

static const char* decode_sound_raw(const ALSound* snd, int16_t** out_samples,
                                    uint64_t* out_count, SoundReport* rep) {
    memset(rep, 0, sizeof(*rep));
    const char* fail = "none";
    if (snd == NULL || snd->envelope == NULL || snd->wavetable == NULL ||
        snd->keyMap == NULL) {
        rep->first_failure = "null-sound";
        return rep->first_failure;
    }
    const ALEnvelope* env = snd->envelope;
    const ALKeyMap* km = snd->keyMap;
    const ALWaveTable* wt = snd->wavetable;
    rep->present = 1;
    rep->attack = env->attackTime;
    rep->decay = env->decayTime;
    rep->release = env->releaseTime;
    rep->attack_volume = env->attackVolume;
    rep->decay_volume = env->decayVolume;
    rep->sample_pan = snd->samplePan;
    rep->sample_volume = snd->sampleVolume;
    rep->key_min = km->keyMin;
    rep->key_max = km->keyMax;
    rep->vel_min = km->velocityMin;
    rep->vel_max = km->velocityMax;
    rep->wavetable_type = wt->type;
    rep->base = (uint32_t)(uintptr_t)wt->base;
    rep->len = (uint32_t)wt->len;

    if (wt->base == NULL || wt->len <= 0 ||
        (uint64_t)rep->base + (uint64_t)(uint32_t)wt->len > g_rom_size) {
        rep->first_failure = "rom-bounds";
        return rep->first_failure;
    }
    const uint8_t* raw = g_rom + rep->base;
    if (wt->type == AL_ADPCM_WAVE) {
        const ALADPCMBook* book = wt->waveInfo.adpcmWave.book;
        if (book == NULL || book->order < 0 || book->order > 8 ||
            book->npredictors < 1 || book->npredictors > 16) {
            rep->first_failure = "book-invalid";
            return rep->first_failure;
        }
        rep->order = book->order;
        rep->npredictors = book->npredictors;
        rep->book_offset = 0;
        const ALADPCMloop* loop = wt->waveInfo.adpcmWave.loop;
        if (loop != NULL) {
            rep->loop_start = loop->start;
            rep->loop_end = loop->end;
            rep->loop_count = loop->count;
            rep->loop_flag = loop->count != 0 ? 1 : 0;
        }
        const uint32_t frames = (uint32_t)wt->len / 9u;
        const uint32_t count = frames * 16u;
        int16_t* pcm = (int16_t*)malloc((size_t)count * sizeof(int16_t) + 2u);
        if (pcm == NULL) {
            rep->first_failure = "alloc";
            return rep->first_failure;
        }
        SssvVadpcmState st;
        memset(&st, 0, sizeof(st));
        SssvVadpcmBook sb;
        sb.order = book->order;
        sb.npredictors = book->npredictors;
        sb.book = &book->book[0];
        uint32_t produced = 0;
        for (uint32_t f = 0; f < frames; ++f) {
            int16_t frame_out[16];
            if (sssv_vadpcm_decode_frame(&sb, raw + f * 9u, &st, frame_out) != 0) {
                rep->first_failure = "vadpcm-decode";
                fail = rep->first_failure;
                break;
            }
            memcpy(pcm + produced, frame_out, sizeof(frame_out));
            produced += 16u;
        }
        if (strcmp(fail, "none") != 0) {
            free(pcm);
            rep->decoded_samples = produced;
            return fail;
        }
        *out_samples = pcm;
        *out_count = count;
        rep->decoded_samples = count;
    } else if (wt->type == AL_RAW16_WAVE) {
        const uint32_t count = (uint32_t)wt->len / 2u;
        int16_t* pcm = (int16_t*)malloc((size_t)count * sizeof(int16_t) + 2u);
        if (pcm == NULL) {
            rep->first_failure = "alloc";
            return rep->first_failure;
        }
        for (uint32_t i = 0; i < count; ++i) {
            pcm[i] = sssv_pcm16_be(raw + i * 2u);
        }
        const ALRawLoop* loop = wt->waveInfo.rawWave.loop;
        if (loop != NULL) {
            rep->loop_start = loop->start;
            rep->loop_end = loop->end;
            rep->loop_count = loop->count;
            rep->loop_flag = loop->count != 0 ? 1 : 0;
        }
        *out_samples = pcm;
        *out_count = count;
        rep->decoded_samples = count;
    } else {
        rep->first_failure = "wavetable-type";
        return rep->first_failure;
    }

    const int16_t* pcm = *out_samples;
    const uint64_t count = *out_count;
    double sum_sq = 0.0;
    uint64_t hash = 1469598103934665603ULL;
    for (uint64_t i = 0; i < count; ++i) {
        const int16_t v = pcm[i];
        if (v != 0) ++rep->nonzero;
        if (v == 32767 || v == -32768) ++rep->clipped;
        const uint64_t a = v < 0 ? (uint64_t)(-(int64_t)v) : (uint64_t)v;
        if (a > rep->peak) rep->peak = a;
        sum_sq += (double)v * (double)v;
        hash ^= (uint8_t)(v & 0xFF);
        hash *= 1099511628211ULL;
        hash ^= (uint8_t)((uint16_t)v >> 8);
        hash *= 1099511628211ULL;
    }
    rep->rms = count > 0 ? sqrt(sum_sq / (double)count) : 0.0;
    rep->duration_ms = (double)count * 1000.0 / 32000.0;
    rep->hash = hash;
    rep->first_failure = "none";
    return "none";
}

static void write_wav_mono32(const char* path, const int16_t* pcm, uint64_t count) {
    FILE* f = fopen(path, "wb");
    if (f == NULL) {
        return;
    }
    const uint32_t frames = (uint32_t)count;
    const uint32_t data_bytes = frames * 4u;
    const uint32_t riff_size = 36u + data_bytes;
    uint8_t h[44];
    memset(h, 0, sizeof(h));
    memcpy(h + 0, "RIFF", 4);
    h[4] = (uint8_t)riff_size; h[5] = (uint8_t)(riff_size >> 8);
    h[6] = (uint8_t)(riff_size >> 16); h[7] = (uint8_t)(riff_size >> 24);
    memcpy(h + 8, "WAVEfmt ", 8);
    h[16] = 16; h[20] = 1; h[22] = 2;
    h[24] = 0x00; h[25] = 0x7D;
    h[28] = 0x00; h[29] = 0xF4; h[30] = 0x01;
    h[32] = 4; h[34] = 16;
    memcpy(h + 36, "data", 4);
    h[40] = (uint8_t)data_bytes; h[41] = (uint8_t)(data_bytes >> 8);
    h[42] = (uint8_t)(data_bytes >> 16); h[43] = (uint8_t)(data_bytes >> 24);
    fwrite(h, 1, sizeof(h), f);
    for (uint32_t i = 0; i < frames; ++i) {
        const int16_t v = pcm[i];
        fwrite(&v, sizeof(v), 1, f);
        fwrite(&v, sizeof(v), 1, f);
    }
    fclose(f);
}

int main(int argc, char** argv) {
    if (argc < 2) {
        printf("usage: audio_sfx_coverage_host_test <rom.z64> [report.json] [raw_wav_dir]\n");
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

    sssv_audio_runtime_reset();
    sssv_audio_runtime_set_rom(g_rom, (uint32_t)g_rom_size);

    ALHeap hp;
    alHeapInit(&hp, g_heap_storage, sizeof(g_heap_storage));
    uint8_t* bank1 = load_bank_file(BANK1_FILE_START, BANK1_FILE_END, &hp);
    uint8_t* bank2 = load_bank_file(BANK2_FILE_START, BANK2_FILE_END, &hp);
    expect_true("bank1 buffer", bank1 != NULL);
    expect_true("bank2 buffer", bank2 != NULL);
    if (bank1 == NULL || bank2 == NULL) {
        free(g_rom);
        printf("RESULT: FAIL buffer_alloc\n");
        return 1;
    }
    alBnkfNew((ALBankFile*)bank1, (u8*)(uintptr_t)TABLE1_START);
    alBnkfNew((ALBankFile*)bank2, (u8*)(uintptr_t)TABLE2_START);
    expect_int("bank parse failure", sssv_audio_failed(), 0);
    if (sssv_audio_failed() ||
        ((ALBankFile*)bank1)->bankCount < 1 ||
        ((ALBankFile*)bank2)->bankCount < 1) {
        free(g_rom);
        printf("RESULT: FAIL bank_parse\n");
        return 1;
    }

    SssvAudioRuntimeMetrics m;
    sssv_audio_get_runtime_metrics(&m);
    printf("COVERAGE_BANKS bank_files=%u banks=%u instruments=%u sounds=%u "
           "loops=%u books=%u arena_used=%u arena_peak=%u\n",
           m.bank_files, m.banks, m.instruments, m.sounds, m.loops, m.books,
           m.native_arena_used, m.native_arena_peak);
    expect_int("bank files parsed", (int)m.bank_files, 2);
    expect_int("banks parsed", (int)m.banks, 2);
    expect_int("instruments parsed", (int)m.instruments, 318);
    expect_int("sounds parsed", (int)m.sounds, 381);
    expect_int("loops parsed", (int)m.loops, 110);
    expect_int("books parsed", (int)m.books, 381);

    ALBankFile* bf1 = (ALBankFile*)bank1;
    ALBankFile* bf2 = (ALBankFile*)bank2;
    expect_int("bank1 bankCount", bf1->bankCount, 1);
    expect_int("bank2 bankCount", bf2->bankCount, 1);
    ALBank* b1 = bf1->bankArray[0];
    ALBank* b2 = bf2->bankArray[0];
    expect_int("bank1 instCount", b1->instCount, 10);
    expect_int("bank2 instCount", b2->instCount, 345);
    if (b1->instCount < 1 || b2->instCount <= 298) {
        free(g_rom);
        printf("RESULT: FAIL bank_count\n");
        return 1;
    }

    int bank2_empty = 0;
    int bank2_nonempty = 0;
    for (int i = 0; i < b2->instCount; ++i) {
        ALInstrument* inst = b2->instArray[i];
        if (inst == NULL || inst->soundCount <= 0 || inst->soundArray[0] == NULL) {
            ++bank2_empty;
        } else {
            ++bank2_nonempty;
        }
    }
    int bank1_nonempty = 0;
    for (int i = 0; i < b1->instCount; ++i) {
        ALInstrument* inst = b1->instArray[i];
        if (inst != NULL && inst->soundCount > 0 && inst->soundArray[0] != NULL) {
            ++bank1_nonempty;
        }
    }
    printf("COVERAGE_BANK_SPLIT bank1_inst=%d bank1_nonempty=%d "
           "bank2_inst=%d bank2_nonempty=%d bank2_empty=%d\n",
           b1->instCount, bank1_nonempty, b2->instCount, bank2_nonempty, bank2_empty);
    expect_int("bank1 nonempty", bank1_nonempty, 10);
    expect_int("bank2 nonempty", bank2_nonempty, 308);
    expect_int("bank2 empty slots", bank2_empty, 37);
    expect_int("bank2 total slots", b2->instCount, 345);

    /* Boundary and alias checks (original D_80154C4C valid indices 0..298). */
    for (int id = 288; id <= 298; ++id) {
        ALInstrument* inst = b2->instArray[id];
        expect_true("newscaster instrument present", inst != NULL && inst->soundCount > 0);
        ALSound* snd = inst != NULL ? inst->soundArray[0] : NULL;
        expect_true("newscaster sound present", snd != NULL);
        expect_true("newscaster wavetable present",
                    snd != NULL && snd->wavetable != NULL && snd->wavetable->len > 0);
        expect_true("newscaster pitch 0.75", D_801546E8[id] > 0.74999f && D_801546E8[id] < 0.75001f);
    }
    const int alias_hi[4] = {288, 289, 290, 298};
    const int alias_lo[4] = {32, 33, 34, 42};
    for (int k = 0; k < 4; ++k) {
        ALInstrument* hi = b2->instArray[alias_hi[k]];
        ALInstrument* lo = b2->instArray[alias_lo[k]];
        ALSound* sh = hi != NULL && hi->soundCount > 0 ? hi->soundArray[0] : NULL;
        ALSound* sl = lo != NULL && lo->soundCount > 0 ? lo->soundArray[0] : NULL;
        expect_true("alias hi/lo distinct instruments", hi != lo);
        expect_true("alias hi/lo distinct sounds", sh != sl);
        expect_true("alias hi/lo distinct wavetables",
                    sh != NULL && sl != NULL &&
                    sh->wavetable != sl->wavetable &&
                    sh->wavetable->base != sl->wavetable->base);
    }
    expect_true("pitch[87] 1.0", D_801546E8[87] > 0.99999f && D_801546E8[87] < 1.00001f);
    expect_true("pitch[143] 0.25", D_801546E8[143] > 0.24999f && D_801546E8[143] < 0.25001f);

    SoundReport rep[299];
    memset(rep, 0, sizeof(rep));
    FILE* report = NULL;
    if (argc > 2 && argv[2][0] != '\0') {
        report = fopen(argv[2], "wb");
        if (report != NULL) {
            fprintf(report,
                "{\n  \"bank1_instCount\": %d,\n  \"bank2_instCount\": %d,\n"
                "  \"bank2_empty_slots\": %d,\n  \"bank2_nonempty\": %d,\n"
                "  \"instruments_parsed\": %u,\n  \"sounds_parsed\": %u,\n"
                "  \"loops_parsed\": %u,\n  \"books_parsed\": %u,\n  \"sounds\": [\n",
                b1->instCount, b2->instCount, bank2_empty, bank2_nonempty,
                m.instruments, m.sounds, m.loops, m.books);
        }
    }
    int first_json = 1;
    const char* wav_dir = argc > 3 ? argv[3] : NULL;
    int valid_sounds = 0;
    int empty_ids = 0;
    int decode_failures = 0;
    int zero_ids = 0;
    int multi_sound_ids = 0;
    int loop_sounds = 0;
    const int wav_ids[] = {143, 87};
    for (int id = 0; id <= 298; ++id) {
        ALInstrument* inst = b2->instArray[id];
        SoundReport* r = &rep[id];
        if (inst == NULL || inst->soundCount <= 0 || inst->soundArray[0] == NULL) {
            ++empty_ids;
            r->present = 0;
            r->empty = 1;
            r->first_failure = "empty-instrument";
            if (report != NULL) {
                fprintf(report, "%s    {\"id\": %d, \"empty\": true}", first_json ? "" : ",\n", id);
                first_json = 0;
            }
            continue;
        }
        ++valid_sounds;
        if (inst->soundCount > 1) ++multi_sound_ids;
        /* Game playback selects sndArrayIndex (0 for the newscaster and most callers). */
        ALSound* snd = inst->soundArray[0];
        int16_t* pcm = NULL;
        uint64_t count = 0;
        const char* fail = decode_sound_raw(snd, &pcm, &count, r);
        r->sound_entries = inst->soundCount;
        r->needs_multiple = inst->soundCount > 1;
        r->first_failure = fail;
        if (strcmp(fail, "none") != 0) ++decode_failures;
        if (r->nonzero == 0) ++zero_ids;
        if (r->loop_flag) ++loop_sounds;
        if (report != NULL) {
            fprintf(report,
                "%s    {\"id\": %d, \"empty\": false, \"instrument_volume\": %u, "
                "\"instrument_pan\": %u, \"sound_count\": %d, \"sound_array_index\": 0, "
                "\"sample_volume\": %d, \"sample_pan\": %d, \"envelope\": {\"attack\": %lld, "
                "\"decay\": %lld, \"release\": %lld, \"attack_volume\": %d, "
                "\"decay_volume\": %d}, \"keymap\": {\"key_min\": %d, \"key_max\": %d, "
                "\"velocity_min\": %d, \"velocity_max\": %d}, \"wavetable_type\": %d, "
                "\"wavetable_base\": %u, \"wavetable_len\": %u, \"adpcm_order\": %d, "
                "\"adpcm_npredictors\": %d, \"loop_flag\": %d, \"loop_start\": %u, "
                "\"loop_end\": %u, \"loop_count\": %u, \"native_pitch\": %.9f, "
                "\"decoded_samples\": %llu, \"duration_ms\": %.3f, \"nonzero\": %llu, "
                "\"peak\": %llu, \"rms\": %.3f, \"clipped\": %llu, \"decoder_failure\": \"%s\", "
                "\"sample_hash\": \"%016llx\"}",
                first_json ? "" : ",\n", id,
                (unsigned)inst->volume, (unsigned)inst->pan, inst->soundCount,
                r->sample_volume, r->sample_pan,
                (long long)r->attack, (long long)r->decay, (long long)r->release,
                r->attack_volume, r->decay_volume,
                r->key_min, r->key_max, r->vel_min, r->vel_max,
                r->wavetable_type, r->base, r->len, r->order, r->npredictors,
                r->loop_flag, r->loop_start, r->loop_end, r->loop_count,
                (double)D_801546E8[id],
                (unsigned long long)r->decoded_samples, r->duration_ms,
                (unsigned long long)r->nonzero, (unsigned long long)r->peak,
                r->rms, (unsigned long long)r->clipped, r->first_failure,
                (unsigned long long)r->hash);
            first_json = 0;
        }
        const int is_wav = (id == wav_ids[0] || id == wav_ids[1] ||
                            (id >= 288 && id <= 298));
        if (is_wav) {
            printf("COVERAGE_SELECTED id=%d base=0x%X len=%u order=%d npred=%d "
                   "loop=%d samples=%llu nonzero=%llu peak=%llu rms=%.1f clipped=%llu "
                   "failure=%s hash=%016llx\n",
                   id, r->base, r->len, r->order, r->npredictors, r->loop_flag,
                   (unsigned long long)r->decoded_samples,
                   (unsigned long long)r->nonzero,
                   (unsigned long long)r->peak, r->rms,
                   (unsigned long long)r->clipped, fail,
                   (unsigned long long)r->hash);
        }
        if (wav_dir != NULL && is_wav && pcm != NULL) {
            char path[512];
            snprintf(path, sizeof(path), "%s/raw_sfx_%03d.wav", wav_dir, id);
            write_wav_mono32(path, pcm, count);
        }
        free(pcm);
    }
    if (report != NULL) {
        fprintf(report,
            "\n  ],\n  \"valid_sound_ids\": %d,\n  \"empty_instrument_ids\": %d,\n"
            "  \"decode_failures\": %d,\n  \"silent_valid_ids\": %d,\n"
            "  \"list_sounds_in_multi_sound_ids\": %d,\n  \"loop_ids\": %d\n}\n",
            valid_sounds, empty_ids, decode_failures, zero_ids, multi_sound_ids, loop_sounds);
        fclose(report);
    }
    printf("COVERAGE_SUMMARY valid_ids=%d empty_ids=%d decode_failures=%d "
           "silent_valid_ids=%d multi_sound_ids=%d loop_ids=%d\n",
           valid_sounds, empty_ids, decode_failures, zero_ids, multi_sound_ids, loop_sounds);
    expect_int("coverage valid sound ids", valid_sounds, 262);
    expect_int("coverage empty instrument ids", empty_ids, 37);
    expect_int("coverage decode failures", decode_failures, 0);
    expect_int("coverage silent valid ids", zero_ids, 0);
    expect_int("coverage multi-sound ids", multi_sound_ids, 0);
    expect_int("coverage looping ids", loop_sounds, 46);
    for (int id = 0; id <= 298; ++id) {
        if (!rep[id].empty) {
            expect_int("valid id decode ok",
                       strcmp(rep[id].first_failure, "none") == 0, 1);
            expect_true("valid id decoded nonzero", rep[id].nonzero > 0);
        }
    }

    /* Known-good control: the newscaster raw samples must contain audible
       content through the production decoder. */
    const int control_ids[] = {143, 87, 288, 289, 290, 291, 292, 293, 294, 295, 296, 297, 298};
    for (unsigned k = 0; k < sizeof(control_ids) / sizeof(control_ids[0]); ++k) {
        const int id = control_ids[k];
        expect_int("control decode ok", strcmp(rep[id].first_failure, "none") == 0, 1);
        expect_true("control decoded nonzero", rep[id].nonzero > 100);
        expect_true("control decoded peak", rep[id].peak > 1000);
        expect_true("control no clipping", rep[id].clipped == 0);
    }
    expect_true("alias content distinct 288/32", rep[288].hash != rep[32].hash);
    expect_true("alias content distinct 289/33", rep[289].hash != rep[33].hash);
    expect_true("alias content distinct 290/34", rep[290].hash != rep[34].hash);
    expect_true("alias content distinct 298/42", rep[298].hash != rep[42].hash);

    expect_int("coverage runtime no failure", sssv_audio_failed(), 0);

    free(g_rom);
    printf("RESULT: %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
