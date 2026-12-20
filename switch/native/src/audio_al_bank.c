/*
 * Big-endian ALBankFile/ALSeqFile materialization into the bounded native
 * arena (original project code, Session 54).
 *
 * The pinned game DMAs big-endian N64 data into the audio heap and calls
 * alBnkfNew/alSeqFileNew. On LP64 the pointer-bearing structures cannot be
 * patched in place, so the raw bytes are validated and decoded into native
 * structures; the first bytes of the raw buffer receive a native ALBankFile /
 * ALSeqFile header so the game's direct field reads stay valid.
 */
#include <stdio.h>
#include <string.h>
#include <stddef.h>

#include "audio_al_internal.h"

static uint16_t rd_be16(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static uint32_t rd_be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static int range_ok(uint32_t off, uint32_t len, uint32_t size) {
    return off <= size && len <= size - off;
}

void sssv_al_bank_reset(void) {
    g_al.seq_count = 0;
    memset(g_al.seqs, 0, sizeof(g_al.seqs));
    g_al.metrics.bank_files = 0;
    g_al.metrics.banks = 0;
    g_al.metrics.instruments = 0;
    g_al.metrics.sounds = 0;
    g_al.metrics.envelopes = 0;
    g_al.metrics.keymaps = 0;
    g_al.metrics.wavetables = 0;
    g_al.metrics.loops = 0;
    g_al.metrics.books = 0;
    g_al.metrics.sequences = 0;
}

/* ---- sequence file ------------------------------------------------------ */

uint32_t sssvnx_audio_seqfile_count(const uint8_t* rom_base) {
    sssv_al_lock();
    const uint32_t off = (uint32_t)(uintptr_t)rom_base;
    const uint8_t* p = sssv_al_rom_slice(off, 4);
    if (p == NULL) {
        sssv_audio_fail("seqfile-rom-bounds");
        sssv_al_unlock();
        return 0;
    }
    const uint16_t revision = rd_be16(p);
    const uint16_t count = rd_be16(p + 2);
    if (revision != 0x5331 || count == 0 || count > 1024) {
        sssv_audio_fail("seqfile-header");
        sssv_al_unlock();
        return 0;
    }
    sssv_al_unlock();
    return count;
}

uint32_t sssvnx_audio_seqfile_size(uint32_t seq_count) {
    if (seq_count == 0 || seq_count > 1024) {
        return 0;
    }
    return 8u + (uint32_t)sizeof(ALSeqData) * seq_count;
}

uint32_t sssvnx_audio_seqfile_dma_bytes(uint32_t seq_count) {
    if (seq_count == 0 || seq_count > 1024) {
        return 0;
    }
    return 4u + 8u * seq_count;
}

static void write_empty_seqfile_header(ALSeqFile* file, uint32_t alloc) {
    if (file == NULL || alloc < 8u) {
        return;
    }
    file->revision = (s16)0x5331;
    file->seqCount = 0;
    memset((uint8_t*)file + 4, 0, 4);
    if (alloc >= offsetof(ALSeqFile, seqArray) + sizeof(ALSeqData)) {
        memset(&file->seqArray[0], 0, sizeof(ALSeqData));
    }
}

void sssv_audio_register_sequence(const void* buffer, uint32_t bytes) {
    sssv_al_lock();
    if (buffer == NULL || bytes == 0 || bytes > 0x7FFFu) {
        sssv_audio_fail("sequence-register-invalid");
        sssv_al_unlock();
        return;
    }
    const uint32_t alloc = sssv_al_lookup_alloc(buffer);
    if (alloc != 0 && bytes > alloc) {
        sssv_audio_fail("sequence-register-size");
        sssv_al_unlock();
        return;
    }
    for (uint32_t i = 0; i < g_al.seq_count; ++i) {
        if (g_al.seqs[i].ptr == (const uint8_t*)buffer) {
            g_al.seqs[i].bytes = bytes;
            sssv_al_unlock();
            return;
        }
    }
    if (g_al.seq_count < SSSV_AL_MAX_SEQ_BUFFERS) {
        g_al.seqs[g_al.seq_count].ptr = (const uint8_t*)buffer;
        g_al.seqs[g_al.seq_count].bytes = bytes;
        ++g_al.seq_count;
    } else {
        memmove(&g_al.seqs[0], &g_al.seqs[1],
                sizeof(g_al.seqs[0]) * (SSSV_AL_MAX_SEQ_BUFFERS - 1));
        g_al.seqs[SSSV_AL_MAX_SEQ_BUFFERS - 1].ptr = (const uint8_t*)buffer;
        g_al.seqs[SSSV_AL_MAX_SEQ_BUFFERS - 1].bytes = bytes;
    }
    sssv_al_unlock();
}

void alSeqFileNew(ALSeqFile* file, u8* base) {
    sssv_al_lock();
    if (file == NULL) {
        sssv_audio_fail("seqfile-null");
        sssv_al_unlock();
        return;
    }
    const uint32_t alloc = sssv_al_lookup_alloc(file);
    if (alloc < 8) {
        sssv_audio_fail("seqfile-buffer-unknown");
        sssv_al_unlock();
        return;
    }
    const uint8_t* raw = (const uint8_t*)file;
    const uint16_t revision = rd_be16(raw);
    const uint16_t count = rd_be16(raw + 2);
    if (revision != 0x5331 || count == 0 || count > 1024) {
        write_empty_seqfile_header(file, alloc);
        sssv_audio_fail("seqfile-header");
        sssv_al_unlock();
        return;
    }
    const uint32_t needed = 8u + (uint32_t)sizeof(ALSeqData) * count;
    const uint32_t dma_bytes = 4u + 8u * count;
    if (needed > alloc || dma_bytes > alloc) {
        write_empty_seqfile_header(file, alloc);
        sssv_audio_fail("seqfile-buffer-size");
        sssv_al_unlock();
        return;
    }
    const uint32_t base_off = (uint32_t)(uintptr_t)base;
    /* Decode backwards because raw entries start at offset 4 while the native
       ALSeqFile seqArray starts at offset 8 with a 16-byte stride on LP64. */
    for (int i = (int)count - 1; i >= 0; --i) {
        const uint32_t raw_off = rd_be32(raw + 4 + 8u * (uint32_t)i);
        const uint32_t raw_len = rd_be32(raw + 8 + 8u * (uint32_t)i);
        if (raw_len == 0 || raw_len > 0x7FFFu) {
            write_empty_seqfile_header(file, alloc);
            sssv_audio_fail("seqfile-entry");
            sssv_al_unlock();
            return;
        }
        if ((uint64_t)base_off + raw_off > 0xFFFFFFFFULL) {
            write_empty_seqfile_header(file, alloc);
            sssv_audio_fail("seqfile-entry-offset");
            sssv_al_unlock();
            return;
        }
        const uint32_t absolute = base_off + raw_off;
        if (g_al.rom != NULL && g_al.rom_size != 0 &&
            !sssv_al_rom_range_ok(absolute, raw_len)) {
            write_empty_seqfile_header(file, alloc);
            sssv_audio_fail("seqfile-entry-rom");
            sssv_al_unlock();
            return;
        }
        uint8_t* dst = (uint8_t*)file + offsetof(ALSeqFile, seqArray) +
                       (size_t)i * sizeof(ALSeqData);
        ALSeqData entry;
        memset(&entry, 0, sizeof(entry));
        entry.offset = (u8*)(uintptr_t)absolute;
        entry.len = (s32)raw_len;
        memcpy(dst, &entry, sizeof(entry));
    }
    file->revision = (s16)revision;
    file->seqCount = (s16)count;
    memset((uint8_t*)file + 4, 0, 4);
    g_al.metrics.sequences = count;
    sssv_al_unlock();
}

/* ---- bank file ---------------------------------------------------------- */

static ALEnvelope* parse_envelope(const uint8_t* raw, uint32_t size, uint32_t off) {
    if (!range_ok(off, 16, size)) {
        sssv_audio_fail("bank-envelope-oob");
        return NULL;
    }
    const uint32_t attack_raw = rd_be32(raw + off + 0);
    const uint32_t decay_raw = rd_be32(raw + off + 4);
    const uint32_t release_raw = rd_be32(raw + off + 8);
    const uint32_t env_cap = 0x0FFFFFFFu;
    if (attack_raw > env_cap || release_raw > env_cap ||
        (decay_raw != 0xFFFFFFFFu && decay_raw > env_cap)) {
        sssv_audio_fail("bank-envelope-range");
        return NULL;
    }
    ALEnvelope* env = (ALEnvelope*)sssv_al_arena_alloc(sizeof(ALEnvelope), 8);
    if (env == NULL) {
        return NULL;
    }
    env->attackTime = (ALMicroTime)attack_raw;
    env->decayTime = (decay_raw == 0xFFFFFFFFu)
        ? (ALMicroTime)-1 : (ALMicroTime)decay_raw;
    env->releaseTime = (ALMicroTime)release_raw;
    env->attackVolume = raw[off + 12];
    env->decayVolume = raw[off + 13];
    ++g_al.metrics.envelopes;
    return env;
}

static ALKeyMap* parse_keymap(const uint8_t* raw, uint32_t size, uint32_t off) {
    if (!range_ok(off, 6, size)) {
        sssv_audio_fail("bank-keymap-oob");
        return NULL;
    }
    ALKeyMap* km = (ALKeyMap*)sssv_al_arena_alloc(sizeof(ALKeyMap), 8);
    if (km == NULL) {
        return NULL;
    }
    km->velocityMin = raw[off + 0];
    km->velocityMax = raw[off + 1];
    km->keyMin = raw[off + 2];
    km->keyMax = raw[off + 3];
    km->keyBase = raw[off + 4];
    km->detune = (s8)raw[off + 5];
    ++g_al.metrics.keymaps;
    return km;
}

static ALADPCMBook* parse_book(const uint8_t* raw, uint32_t size, uint32_t off) {
    if (!range_ok(off, 8, size)) {
        sssv_audio_fail("bank-book-oob");
        return NULL;
    }
    const s32 order = (s32)rd_be32(raw + off + 0);
    const s32 npred = (s32)rd_be32(raw + off + 4);
    if (order < 0 || order > 8 || npred < 1 || npred > 16) {
        sssv_audio_fail("bank-book-shape");
        return NULL;
    }
    const uint32_t coeffs = (uint32_t)order * (uint32_t)npred * 8u;
    const uint32_t bytes = 8u + coeffs * 2u;
    if (!range_ok(off, bytes, size)) {
        sssv_audio_fail("bank-book-size");
        return NULL;
    }
    ALADPCMBook* book = (ALADPCMBook*)sssv_al_arena_alloc(bytes, 8);
    if (book == NULL) {
        return NULL;
    }
    book->order = order;
    book->npredictors = npred;
    s16* dst = &book->book[0];
    for (uint32_t i = 0; i < coeffs; ++i) {
        dst[i] = (s16)rd_be16(raw + off + 8 + 2u * i);
    }
    ++g_al.metrics.books;
    return book;
}

static ALADPCMloop* parse_adpcm_loop(const uint8_t* raw, uint32_t size,
                                     uint32_t off, uint32_t total_samples) {
    if (!range_ok(off, 44, size)) {
        sssv_audio_fail("bank-loop-oob");
        return NULL;
    }
    const uint32_t start = rd_be32(raw + off + 0);
    const uint32_t end = rd_be32(raw + off + 4);
    const uint32_t count = rd_be32(raw + off + 8);
    if (start > end || end > total_samples) {
        sssv_audio_fail("bank-loop-range");
        return NULL;
    }
    ALADPCMloop* loop = (ALADPCMloop*)sssv_al_arena_alloc(sizeof(ALADPCMloop), 8);
    if (loop == NULL) {
        return NULL;
    }
    loop->start = start;
    loop->end = end;
    loop->count = count;
    for (int i = 0; i < 16; ++i) {
        loop->state[i] = (s16)rd_be16(raw + off + 12 + (uint32_t)i * 2u);
    }
    ++g_al.metrics.loops;
    return loop;
}

static ALRawLoop* parse_raw_loop(const uint8_t* raw, uint32_t size,
                                 uint32_t off, uint32_t total_samples) {
    if (!range_ok(off, 12, size)) {
        sssv_audio_fail("bank-rawloop-oob");
        return NULL;
    }
    const uint32_t start = rd_be32(raw + off + 0);
    const uint32_t end = rd_be32(raw + off + 4);
    const uint32_t count = rd_be32(raw + off + 8);
    if (start > end || end > total_samples) {
        sssv_audio_fail("bank-rawloop-range");
        return NULL;
    }
    ALRawLoop* loop = (ALRawLoop*)sssv_al_arena_alloc(sizeof(ALRawLoop), 8);
    if (loop == NULL) {
        return NULL;
    }
    loop->start = start;
    loop->end = end;
    loop->count = count;
    ++g_al.metrics.loops;
    return loop;
}

static ALWaveTable* parse_wavetable(const uint8_t* raw, uint32_t size,
                                    uint32_t off, uint32_t table_off) {
    if (!range_ok(off, 20, size)) {
        sssv_audio_fail("bank-wavetable-oob");
        return NULL;
    }
    const uint32_t rel_base = rd_be32(raw + off + 0);
    const uint32_t len = rd_be32(raw + off + 4);
    const uint8_t type = raw[off + 8];
    const uint8_t flags = raw[off + 9];
    const uint32_t loop_off = rd_be32(raw + off + 12);
    const uint32_t book_off = rd_be32(raw + off + 16);
    if (flags != 0) {
        sssv_audio_fail("bank-wave-flags");
        return NULL;
    }
    if (len == 0 || len > 0x1000000u ||
        (uint64_t)table_off + rel_base + len > 0xFFFFFFFFULL) {
        sssv_audio_fail("bank-wave-size");
        return NULL;
    }
    const uint32_t base_off = table_off + rel_base;
    if (g_al.rom != NULL && g_al.rom_size != 0 &&
        !sssv_al_rom_range_ok(base_off, len)) {
        sssv_audio_fail("bank-wave-rom-bounds");
        return NULL;
    }
    ALWaveTable* wt = (ALWaveTable*)sssv_al_arena_alloc(sizeof(ALWaveTable), 8);
    if (wt == NULL) {
        return NULL;
    }
    wt->base = (u8*)(uintptr_t)base_off;
    wt->len = (s32)len;
    wt->type = type;
    wt->flags = 1;
    if (type == AL_ADPCM_WAVE) {
        const uint32_t total = (len / 9u) * 16u;
        if (book_off == 0) {
            sssv_audio_fail("bank-book-missing");
            return NULL;
        }
        wt->waveInfo.adpcmWave.book = parse_book(raw, size, book_off);
        if (wt->waveInfo.adpcmWave.book == NULL) {
            return NULL;
        }
        wt->waveInfo.adpcmWave.loop = NULL;
        if (loop_off != 0) {
            wt->waveInfo.adpcmWave.loop =
                parse_adpcm_loop(raw, size, loop_off, total);
            if (wt->waveInfo.adpcmWave.loop == NULL) {
                return NULL;
            }
        }
    } else if (type == AL_RAW16_WAVE) {
        const uint32_t total = len / 2u;
        wt->waveInfo.rawWave.loop = NULL;
        if (loop_off != 0) {
            wt->waveInfo.rawWave.loop = parse_raw_loop(raw, size, loop_off, total);
            if (wt->waveInfo.rawWave.loop == NULL) {
                return NULL;
            }
        }
    } else {
        sssv_audio_fail("bank-wave-type");
        return NULL;
    }
    ++g_al.metrics.wavetables;
    return wt;
}

static ALSound* parse_sound(const uint8_t* raw, uint32_t size, uint32_t off,
                            uint32_t table_off) {
    if (!range_ok(off, 16, size)) {
        sssv_audio_fail("bank-sound-oob");
        return NULL;
    }
    const uint32_t env_off = rd_be32(raw + off + 0);
    const uint32_t km_off = rd_be32(raw + off + 4);
    const uint32_t wt_off = rd_be32(raw + off + 8);
    const uint8_t flags = raw[off + 14];
    if (flags != 0) {
        sssv_audio_fail("bank-sound-flags");
        return NULL;
    }
    ALSound* snd = (ALSound*)sssv_al_arena_alloc(sizeof(ALSound), 8);
    if (snd == NULL) {
        return NULL;
    }
    snd->envelope = parse_envelope(raw, size, env_off);
    snd->keyMap = parse_keymap(raw, size, km_off);
    snd->wavetable = parse_wavetable(raw, size, wt_off, table_off);
    if (snd->envelope == NULL || snd->keyMap == NULL || snd->wavetable == NULL) {
        return NULL;
    }
    snd->samplePan = raw[off + 12];
    snd->sampleVolume = raw[off + 13];
    snd->flags = 1;
    ++g_al.metrics.sounds;
    return snd;
}

static ALInstrument g_empty_instrument;

static ALInstrument* parse_instrument(const uint8_t* raw, uint32_t size,
                                      uint32_t off, uint32_t table_off) {
    if (off == 0) {
        return &g_empty_instrument;
    }
    if (!range_ok(off, 16, size)) {
        sssv_audio_fail("bank-inst-oob");
        return NULL;
    }
    const uint8_t flags = raw[off + 3];
    const s16 sound_count = (s16)rd_be16(raw + off + 14);
    if (flags != 0 || sound_count < 0 || sound_count > 256) {
        sssv_audio_fail("bank-inst-shape");
        return NULL;
    }
    const uint32_t raw_bytes = 16u + 4u * (uint32_t)sound_count;
    if (!range_ok(off, raw_bytes, size)) {
        sssv_audio_fail("bank-inst-size");
        return NULL;
    }
    const uint32_t native_count = sound_count > 0 ? (uint32_t)sound_count : 1u;
    const uint32_t native_bytes =
        (uint32_t)offsetof(ALInstrument, soundArray) +
        native_count * (uint32_t)sizeof(ALSound*);
    ALInstrument* inst = (ALInstrument*)sssv_al_arena_alloc(native_bytes, 8);
    if (inst == NULL) {
        return NULL;
    }
    inst->volume = raw[off + 0];
    inst->pan = raw[off + 1];
    inst->priority = raw[off + 2];
    inst->flags = 1;
    inst->tremType = raw[off + 4];
    inst->tremRate = raw[off + 5];
    inst->tremDepth = raw[off + 6];
    inst->tremDelay = raw[off + 7];
    inst->vibType = raw[off + 8];
    inst->vibRate = raw[off + 9];
    inst->vibDepth = raw[off + 10];
    inst->vibDelay = raw[off + 11];
    inst->bendRange = (s16)rd_be16(raw + off + 12);
    inst->soundCount = sound_count;
    for (s32 i = 0; i < sound_count; ++i) {
        const uint32_t snd_off = rd_be32(raw + off + 16 + 4u * (uint32_t)i);
        ALSound* snd = parse_sound(raw, size, snd_off, table_off);
        if (snd == NULL) {
            return NULL;
        }
        inst->soundArray[i] = snd;
    }
    ++g_al.metrics.instruments;
    return inst;
}

static ALBank* parse_bank(const uint8_t* raw, uint32_t size, uint32_t off,
                          uint32_t table_off) {
    if (!range_ok(off, 12, size)) {
        sssv_audio_fail("bank-bank-oob");
        return NULL;
    }
    const s16 inst_count = (s16)rd_be16(raw + off + 0);
    const uint8_t flags = raw[off + 2];
    const s32 sample_rate = (s32)rd_be32(raw + off + 4);
    const uint32_t perc_off = rd_be32(raw + off + 8);
    if (flags != 0 || inst_count < 0 || inst_count > 1024) {
        sssv_audio_fail("bank-bank-shape");
        return NULL;
    }
    const uint32_t raw_bytes = 12u + 4u * (uint32_t)inst_count;
    if (!range_ok(off, raw_bytes, size)) {
        sssv_audio_fail("bank-bank-size");
        return NULL;
    }
    const uint32_t native_count = inst_count > 0 ? (uint32_t)inst_count : 1u;
    const uint32_t native_bytes =
        (uint32_t)offsetof(ALBank, instArray) +
        native_count * (uint32_t)sizeof(ALInstrument*);
    ALBank* bank = (ALBank*)sssv_al_arena_alloc(native_bytes, 8);
    if (bank == NULL) {
        return NULL;
    }
    bank->instCount = inst_count;
    bank->flags = 1;
    bank->pad = 0;
    bank->sampleRate = sample_rate;
    bank->percussion = NULL;
    if (perc_off != 0) {
        bank->percussion = parse_instrument(raw, size, perc_off, table_off);
        if (bank->percussion == NULL) {
            return NULL;
        }
    }
    for (s32 i = 0; i < inst_count; ++i) {
        const uint32_t inst_off = rd_be32(raw + off + 12 + 4u * (uint32_t)i);
        ALInstrument* inst = parse_instrument(raw, size, inst_off, table_off);
        if (inst == NULL) {
            return NULL;
        }
        bank->instArray[i] = inst;
    }
    ++g_al.metrics.banks;
    return bank;
}

/* Empty bank used to keep game field reads safe after a fail-closed parse. */
static ALBank g_empty_bank;

static void init_empty_bank_types(void) {
    memset(&g_empty_instrument, 0, sizeof(g_empty_instrument));
    g_empty_instrument.pan = AL_PAN_CENTER;
    g_empty_instrument.priority = AL_DEFAULT_PRIORITY;
    g_empty_instrument.flags = 1;
    g_empty_instrument.bendRange = 200;
    g_empty_instrument.soundCount = 0;
    g_empty_instrument.soundArray[0] = NULL;
    memset(&g_empty_bank, 0, sizeof(g_empty_bank));
    g_empty_bank.sampleRate = 32000;
    g_empty_bank.flags = 1;
    g_empty_bank.instArray[0] = &g_empty_instrument;
}

static void write_empty_bank_header(ALBankFile* file, uint32_t alloc) {
    const uint32_t array_off = (uint32_t)offsetof(ALBankFile, bankArray);
    if (file == NULL || alloc < array_off + sizeof(ALBank*)) {
        return;
    }
    init_empty_bank_types();
    file->revision = AL_BANK_VERSION;
    file->bankCount = 1;
    memset((uint8_t*)file + 4, 0, 4);
    ALBank** array = (ALBank**)((uint8_t*)file + array_off);
    array[0] = &g_empty_bank;
}

void alBnkfNew(ALBankFile* file, u8* table) {
    sssv_al_lock();
    if (file == NULL) {
        sssv_audio_fail("bank-null");
        sssv_al_unlock();
        return;
    }
    const uint32_t size = sssv_al_lookup_alloc(file);
    if (size < 16) {
        sssv_audio_fail("bank-buffer-unknown");
        sssv_al_unlock();
        return;
    }
    const uint8_t* raw = (const uint8_t*)file;
    const uint16_t revision = rd_be16(raw);
    const s16 bank_count = (s16)rd_be16(raw + 2);
    if (revision != AL_BANK_VERSION || bank_count < 1 || bank_count > 64) {
        write_empty_bank_header(file, size);
        sssv_audio_fail("bank-version");
        sssv_al_unlock();
        return;
    }
    if (!range_ok(4, 4u * (uint32_t)bank_count, size)) {
        write_empty_bank_header(file, size);
        sssv_audio_fail("bank-header-size");
        sssv_al_unlock();
        return;
    }
    const uint32_t table_off = (uint32_t)(uintptr_t)table;
    init_empty_bank_types();
    uint32_t bank_offs[64];
    for (s32 i = 0; i < bank_count; ++i) {
        bank_offs[i] = rd_be32(raw + 4 + 4u * (uint32_t)i);
    }
    ALBank* banks[64];
    for (s32 i = 0; i < bank_count; ++i) {
        banks[i] = parse_bank(raw, size, bank_offs[i], table_off);
        if (banks[i] == NULL) {
            break;
        }
    }
    /* Always install a native header so game reads never touch raw BE data. */
    const uint32_t array_off = (uint32_t)offsetof(ALBankFile, bankArray);
    if (!range_ok(array_off, (uint32_t)bank_count * (uint32_t)sizeof(ALBank*),
                  size)) {
        write_empty_bank_header(file, size);
        sssv_audio_fail("bank-native-header-size");
        sssv_al_unlock();
        return;
    }
    file->revision = AL_BANK_VERSION;
    file->bankCount = bank_count;
    memset((uint8_t*)file + 4, 0, 4);
    ALBank** array = (ALBank**)((uint8_t*)file + array_off);
    for (s32 i = 0; i < bank_count; ++i) {
        array[i] = (banks[i] != NULL && !g_al.failed) ? banks[i]
                                                      : &g_empty_bank;
    }
    ++g_al.metrics.bank_files;
    sssv_al_unlock();
}
