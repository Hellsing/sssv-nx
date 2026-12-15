/*
 * Host proof for the N64 language-segment boundary on a little-endian host.
 *
 * The pinned game decompresses lang34.dat with RNC and then indexes a big-endian
 * s32 offset table plus big-endian s16 message counts/lengths/characters. On
 * AArch64 LE the original raw pointer reads treat language 2's offset bytes
 * 00 00 04 28 as 0x28040000 instead of 1064. These checks use synthetic
 * big-endian fixtures (no ROM-derived bytes) to pin the host decode, the
 * original dst+copied layout, and fail-closed behavior.
 */

#include <cstdint>
#include <cstdio>
#include <cstring>

extern "C" int sssv_native_decode_language(const uint8_t* decompressed,
                                           size_t decompressed_size, int language,
                                           uint8_t* scratch, size_t scratch_size,
                                           uint16_t* msg_offsets,
                                           size_t msg_offsets_count, int16_t* data,
                                           size_t data_capacity, char* reason,
                                           size_t reason_size);

namespace {

int g_checks = 0;
int g_failures = 0;

void Check(bool condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}

void WriteBe32(uint8_t* p, uint32_t value) {
    p[0] = static_cast<uint8_t>(value >> 24);
    p[1] = static_cast<uint8_t>(value >> 16);
    p[2] = static_cast<uint8_t>(value >> 8);
    p[3] = static_cast<uint8_t>(value);
}

void WriteBe16(uint8_t* p, uint16_t value) {
    p[0] = static_cast<uint8_t>(value >> 8);
    p[1] = static_cast<uint8_t>(value);
}

void WriteWord(uint8_t* p, int16_t value) {
    WriteBe16(p, static_cast<uint16_t>(value));
}

uint32_t ReadBe32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

int16_t HostWord(const uint8_t* p) {
    int16_t value = 0;
    std::memcpy(&value, p, sizeof(value));
    return value;
}

constexpr int kUncompressedSize = 40400;
constexpr int kScratchSize = 12000;
constexpr int kLanguageEnglish = 2;
constexpr int kOffsetEnglish = 1064;

/* Build the title language segment at the real observed offset 1064 so the
   header's BE bytes 00 00 04 28 are exercised. */
void BuildFixture(uint8_t* blob) {
    std::memset(blob, 0, kUncompressedSize);
    WriteBe32(blob + 0, 48u);
    WriteBe32(blob + 4, 56u);
    WriteBe32(blob + 8, static_cast<uint32_t>(kOffsetEnglish));
    WriteBe32(blob + 12, 2040u);
    WriteBe32(blob + 16, 3128u);
    WriteBe32(blob + 20, 4136u);
    WriteBe32(blob + 24, 5216u);
    WriteBe32(blob + 28, 5832u);
    WriteBe32(blob + 32, 6904u);

    uint8_t* seg = blob + kOffsetEnglish;
    WriteBe16(seg + 0, 3);
    int pos = 2;
    WriteBe16(seg + pos, 6);
    pos += 2;
    WriteWord(seg + pos, 0x015E);
    WriteWord(seg + pos + 2, 0x0160);
    WriteWord(seg + pos + 4, 30000);
    pos += 6;
    WriteBe16(seg + pos, 4);
    pos += 2;
    WriteWord(seg + pos, 0x1234);
    WriteWord(seg + pos + 2, 30000);
    pos += 4;
    WriteBe16(seg + pos, 8);
    pos += 2;
    WriteWord(seg + pos, 352);
    WriteWord(seg + pos + 2, 353);
    WriteWord(seg + pos + 4, 354);
    WriteWord(seg + pos + 6, 30000);
}

void ResetOutputs(uint16_t* offsets, size_t offset_count, int16_t* data,
                  size_t data_capacity, uint8_t* scratch, size_t scratch_size,
                  char* reason, size_t reason_size) {
    for (size_t i = 0; i < offset_count; ++i) {
        offsets[i] = 0xFFFF;
    }
    std::memset(data, 0x7F, data_capacity * sizeof(int16_t));
    std::memset(scratch, 0xAA, scratch_size);
    std::memset(reason, 0x55, reason_size);
    reason[0] = '\0';
}

bool AllZeroOffsets(const uint16_t* offsets, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (offsets[i] != 0) {
            return false;
        }
    }
    return true;
}

/* Build `count` EOM-only messages; fits the 12000-byte scratch for count <= 500. */
void BuildCountFixture(uint8_t* blob, uint16_t count) {
    BuildFixture(blob);
    uint8_t* seg = blob + kOffsetEnglish;
    WriteBe16(seg, count);
    int pos = 2;
    for (uint16_t i = 0; i < count; ++i) {
        WriteBe16(seg + pos, 2);
        pos += 2;
        WriteWord(seg + pos, 30000);
        pos += 2;
    }
}

/* Two EOM-terminated messages: 6000 bytes and `second_bytes` (32 or 34). */
void BuildTwoLongMessages(uint8_t* blob, uint16_t second_bytes) {
    BuildFixture(blob);
    uint8_t* seg = blob + kOffsetEnglish;
    WriteBe16(seg, 2);
    int pos = 2;
    const uint16_t first_bytes = 6000;
    WriteBe16(seg + pos, first_bytes);
    pos += 2;
    for (int off = 0; off < first_bytes; off += 2) {
        WriteWord(seg + pos + off, off == first_bytes - 2 ? 30000 : 0x1111);
    }
    pos += first_bytes;
    WriteBe16(seg + pos, second_bytes);
    pos += 2;
    for (int off = 0; off < second_bytes; off += 2) {
        WriteWord(seg + pos + off,
                  off == second_bytes - 2 ? 30000 : 0x2222);
    }
}

}  // namespace

int main() {
    static uint8_t blob[kUncompressedSize];
    uint8_t scratch[kScratchSize];
    uint16_t offsets[350];
    int16_t data[7000];
    char reason[64];

    BuildFixture(blob);

    /* Valid decode: the little-endian host must read BE header offset 1064,
       swap every s16 message word, and keep the game's offset/layout rule. */
    ResetOutputs(offsets, 350, data, 7000, scratch, sizeof(scratch), reason,
                 sizeof(reason));
    int messages = sssv_native_decode_language(
        blob, sizeof(blob), kLanguageEnglish, scratch, sizeof(scratch), offsets, 350,
        data, 7000, reason, sizeof(reason));
    Check(messages == 3, "valid language 2 fixture decodes three messages");
    Check(reason[0] == '\0', "successful decode leaves the reason empty");
    Check(offsets[0] == 0 && offsets[1] == 6 && offsets[2] == 10,
          "message offsets keep the original byte counts");
    Check(offsets[3] == 0 && offsets[349] == 0,
          "successful decode clears trailing message offsets (R49 stale-offset guard)");
    Check(HostWord(scratch) == 3, "scratch[0] is host-endian message count 3");
    Check(HostWord(scratch + 2) == 6, "first message length is host-endian 6");
    Check(scratch[4] == 0x5E && scratch[5] == 0x01,
          "big-endian 0x015E is stored in host little-endian byte order");
    Check(HostWord(scratch + 4) == 0x015E && HostWord(scratch + 6) == 0x0160,
          "first message words are byte-swapped");
    Check(data[0] == 0x015E && data[1] == 0x0160 && data[2] == 30000,
          "first message is copied to data[0..2]");
    Check(data[3] == 0x7F7F && data[4] == 0x7F7F && data[5] == 0x7F7F,
          "copied message byte counts preserve the original dst+copied gaps");
    Check(data[6] == 0x1234 && data[7] == 30000,
          "second message is copied at data[offsets[1]]");
    Check(data[8] == 0x7F7F && data[9] == 0x7F7F,
          "second gap is untouched");
    Check(data[10] == 352 && data[11] == 353 && data[12] == 354 &&
              data[13] == 30000,
          "third message is copied at data[offsets[2]]");
    Check(data[offsets[1]] == 0x1234 && data[offsets[2]] == 352,
          "get_message_address_by_id indexing matches the stored offsets");
    Check(ReadBe32(blob + 8) == static_cast<uint32_t>(kOffsetEnglish),
          "fixture header still carries big-endian bytes 00 00 04 28");

    /* Zero-message language segment (observed for language 0 in lang34). */
    BuildFixture(blob);
    WriteBe16(blob + kOffsetEnglish, 0);
    ResetOutputs(offsets, 350, data, 7000, scratch, sizeof(scratch), reason,
                 sizeof(reason));
    messages = sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish, scratch,
                                           sizeof(scratch), offsets, 350, data, 7000,
                                           reason, sizeof(reason));
    Check(messages == 0, "zero-message segment succeeds with 0");
    Check(reason[0] == '\0', "zero-message segment has no error reason");
    Check(AllZeroOffsets(offsets, 350),
          "zero-message success clears the entire offsets table (R49)");
    Check(data[0] == 30000 && data[1] == 0x7F7F,
          "zero-message success installs EOM at data[0] without touching data[1]");

    /* Language index outside the 9-entry header fails closed. */
    ResetOutputs(offsets, 350, data, 7000, scratch, sizeof(scratch), reason,
                 sizeof(reason));
    Check(sssv_native_decode_language(blob, sizeof(blob), 9, scratch, sizeof(scratch),
                                      offsets, 350, data, 7000, reason,
                                      sizeof(reason)) == -1,
          "language index 9 is rejected");
    Check(std::strcmp(reason, "bad-language") == 0,
          "rejected language reports bad-language");
    Check(AllZeroOffsets(offsets, 350) && data[0] == 30000,
          "failed decode installs a safe EOM-only fallback");

    ResetOutputs(offsets, 350, data, 7000, scratch, sizeof(scratch), reason,
                 sizeof(reason));
    Check(sssv_native_decode_language(blob, sizeof(blob), -1, scratch, sizeof(scratch),
                                      offsets, 350, data, 7000, reason,
                                      sizeof(reason)) == -1,
          "negative language index is rejected");
    Check(std::strcmp(reason, "bad-language") == 0,
          "negative language reports bad-language");

    /* The exact broken little-endian interpretation: header offset bytes are
       read as 0x28040000, far outside the 40400-byte decompressed buffer. */
    BuildFixture(blob);
    WriteBe32(blob + 8, 0x28040000u);
    ResetOutputs(offsets, 350, data, 7000, scratch, sizeof(scratch), reason,
                 sizeof(reason));
    Check(sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish, scratch,
                                      sizeof(scratch), offsets, 350, data, 7000,
                                      reason, sizeof(reason)) == -1,
          "wild little-endian header offset is rejected");
    Check(std::strcmp(reason, "offset-range") == 0,
          "wild header offset reports offset-range");
    Check(AllZeroOffsets(offsets, 350) && data[0] == 30000,
          "out-of-range header offset terminates all messages safely");

    /* Truncated / undersized buffers fail before any pointer arithmetic. */
    ResetOutputs(offsets, 350, data, 7000, scratch, sizeof(scratch), reason,
                 sizeof(reason));
    Check(sssv_native_decode_language(blob, 35, kLanguageEnglish, scratch,
                                      sizeof(scratch), offsets, 350, data, 7000,
                                      reason, sizeof(reason)) == -1,
          "decompressed buffer smaller than the 9-entry header is rejected");
    Check(std::strcmp(reason, "buffer-small") == 0,
          "small decompressed buffer reports buffer-small");

    ResetOutputs(offsets, 350, data, 7000, scratch, sizeof(scratch), reason,
                 sizeof(reason));
    Check(sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish, scratch,
                                      kScratchSize - 1, offsets, 350, data, 7000,
                                      reason, sizeof(reason)) == -1,
          "scratch smaller than the 12000-byte copy is rejected");
    Check(std::strcmp(reason, "buffer-small") == 0,
          "small scratch reports buffer-small");

    ResetOutputs(offsets, 350, data, 7000, scratch, sizeof(scratch), reason,
                 sizeof(reason));
    Check(sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish, scratch,
                                      sizeof(scratch), offsets, 350, data, 0, reason,
                                      sizeof(reason)) == -1,
          "zero data capacity is rejected");
    Check(std::strcmp(reason, "buffer-small") == 0,
          "zero data capacity reports buffer-small");

    /* Message-count bounds. */
    BuildFixture(blob);
    WriteBe16(blob + kOffsetEnglish, 351);
    ResetOutputs(offsets, 350, data, 7000, scratch, sizeof(scratch), reason,
                 sizeof(reason));
    Check(sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish, scratch,
                                      sizeof(scratch), offsets, 350, data, 7000,
                                      reason, sizeof(reason)) == -1,
          "message count above the 350-slot table is rejected");
    Check(std::strcmp(reason, "message-count") == 0,
          "overflowing message count reports message-count");
    Check(AllZeroOffsets(offsets, 350) && data[0] == 30000,
          "bad message count installs the safe fallback");

    WriteBe16(blob + kOffsetEnglish, 0xFFFF);
    ResetOutputs(offsets, 350, data, 7000, scratch, sizeof(scratch), reason,
                 sizeof(reason));
    Check(sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish, scratch,
                                      sizeof(scratch), offsets, 350, data, 7000,
                                      reason, sizeof(reason)) == -1,
          "negative message count is rejected");
    Check(std::strcmp(reason, "message-count") == 0,
          "negative message count reports message-count");

    WriteBe16(blob + kOffsetEnglish, 2);
    ResetOutputs(offsets, 1, data, 7000, scratch, sizeof(scratch), reason,
                 sizeof(reason));
    Check(sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish, scratch,
                                      sizeof(scratch), offsets, 1, data, 7000, reason,
                                      sizeof(reason)) == -1,
          "message count above the caller's offset capacity is rejected");
    Check(std::strcmp(reason, "message-count") == 0,
          "offset capacity overflow reports message-count");

    /* Malformed message lengths fail closed. */
    BuildFixture(blob);
    WriteBe16(blob + kOffsetEnglish + 2, 3);
    ResetOutputs(offsets, 350, data, 7000, scratch, sizeof(scratch), reason,
                 sizeof(reason));
    Check(sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish, scratch,
                                      sizeof(scratch), offsets, 350, data, 7000,
                                      reason, sizeof(reason)) == -1,
          "odd message length is rejected");
    Check(std::strcmp(reason, "message-length") == 0,
          "odd message length reports message-length");

    WriteBe16(blob + kOffsetEnglish + 2, 0);
    ResetOutputs(offsets, 350, data, 7000, scratch, sizeof(scratch), reason,
                 sizeof(reason));
    Check(sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish, scratch,
                                      sizeof(scratch), offsets, 350, data, 7000,
                                      reason, sizeof(reason)) == -1,
          "zero message length is rejected");
    Check(std::strcmp(reason, "message-length") == 0,
          "zero message length reports message-length");

    WriteBe16(blob + kOffsetEnglish + 2, 0xFFFF);
    ResetOutputs(offsets, 350, data, 7000, scratch, sizeof(scratch), reason,
                 sizeof(reason));
    Check(sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish, scratch,
                                      sizeof(scratch), offsets, 350, data, 7000,
                                      reason, sizeof(reason)) == -1,
          "negative message length is rejected");
    Check(std::strcmp(reason, "message-length") == 0,
          "negative message length reports message-length");

    WriteBe16(blob + kOffsetEnglish + 2, 12000);
    ResetOutputs(offsets, 350, data, 7000, scratch, sizeof(scratch), reason,
                 sizeof(reason));
    Check(sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish, scratch,
                                      sizeof(scratch), offsets, 350, data, 7000,
                                      reason, sizeof(reason)) == -1,
          "message length beyond the 12000-byte copy is rejected");
    Check(std::strcmp(reason, "message-range") == 0,
          "out-of-copy message length reports message-range");

    BuildFixture(blob);
    ResetOutputs(offsets, 350, data, 7000, scratch, sizeof(scratch), reason,
                 sizeof(reason));
    Check(sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish, scratch,
                                      sizeof(scratch), offsets, 350, data, 1, reason,
                                      sizeof(reason)) == -1,
          "message exceeding data capacity is rejected");
    Check(std::strcmp(reason, "data-range") == 0,
          "data capacity overflow reports data-range");
    Check(AllZeroOffsets(offsets, 350) && data[0] == 30000,
          "data-range failure installs the safe fallback");

    /* A message without the EOM sentinel would make the game text loops walk
       past the decoded data; reject it with the safe fallback. */
    BuildFixture(blob);
    WriteWord(blob + kOffsetEnglish + 2 + 2 + 4, 0x0161);
    ResetOutputs(offsets, 350, data, 7000, scratch, sizeof(scratch), reason,
                 sizeof(reason));
    Check(sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish, scratch,
                                      sizeof(scratch), offsets, 350, data, 7000,
                                      reason, sizeof(reason)) == -1,
          "message without EOM is rejected");
    Check(std::strcmp(reason, "message-eom") == 0,
          "missing EOM reports message-eom");
    Check(AllZeroOffsets(offsets, 350) && data[0] == 30000,
          "missing EOM failure installs the safe fallback");

    /* Null pointers fail closed without dereference. */
    Check(sssv_native_decode_language(nullptr, sizeof(blob), kLanguageEnglish, scratch,
                                      sizeof(scratch), offsets, 350, data, 7000, reason,
                                      sizeof(reason)) == -1,
          "null decompressed pointer is rejected");
    Check(std::strcmp(reason, "bad-buffer") == 0,
          "null decompressed pointer reports bad-buffer");
    Check(sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish, nullptr,
                                      sizeof(scratch), offsets, 350, data, 7000, reason,
                                      sizeof(reason)) == -1,
          "null scratch pointer is rejected");
    Check(sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish, scratch,
                                      sizeof(scratch), nullptr, 350, data, 7000, reason,
                                      sizeof(reason)) == -1,
          "null offsets pointer is rejected");
    Check(sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish, scratch,
                                      sizeof(scratch), offsets, 350, nullptr, 7000,
                                      reason, sizeof(reason)) == -1,
          "null data pointer is rejected");

    /* A reason buffer of zero size must not be written. */
    BuildFixture(blob);
    Check(sssv_native_decode_language(blob, sizeof(blob), 9, scratch, sizeof(scratch),
                                      offsets, 350, data, 7000, nullptr, 0) == -1,
          "null reason output is accepted on failure");
    char guarded[2] = {0x77, 0x77};
    Check(sssv_native_decode_language(blob, sizeof(blob), 9, scratch, sizeof(scratch),
                                      offsets, 350, data, 7000, guarded, 1) == -1,
          "one-byte reason output is accepted on failure");
    Check(guarded[0] == '\0' && guarded[1] == 0x77,
          "reason is truncated with NUL and never overruns");

    /* R47 destination-capacity cases: 200 offsets / 0x1780 (6016) words
       with canaries immediately outside both destinations. */
    {
        static uint16_t off_storage[202];
        static int16_t data_storage[6018];
        uint16_t* off = &off_storage[1];
        int16_t* data = &data_storage[1];
        /* 200 messages succeed exactly at capacity. */
        BuildCountFixture(blob, 200);
        std::memset(off_storage, 0x33, sizeof(off_storage));
        for (int i = 0; i < 6018; ++i) data_storage[i] = 0x5A5A;
        off[-1] = 0xA1A1; off[200] = 0xB2B2;
        data[-1] = 0xC3C3; data[6016] = 0xD4D4;
        int n = sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish,
                                            scratch, sizeof(scratch), off, 200,
                                            data, 6016, reason, sizeof(reason));
        Check(n == 200, "200 messages decode at 200-offset capacity");
        Check(off[0] == 0 && off[199] == 398,
              "200-message offsets preserve byte-counted stride");
        Check(off[-1] == 0xA1A1 && off[200] == 0xB2B2,
              "200-message success leaves offset canaries untouched");
        Check(data[-1] == (int16_t)0xC3C3 && data[6016] == (int16_t)0xD4D4,
              "200-message success leaves data canaries untouched");
        Check(data[0] == 30000 && data[398] == 30000,
              "200 messages write their EOM words inside capacity");

        /* 201 messages fail closed at 200-offset capacity with canaries. */
        BuildCountFixture(blob, 201);
        std::memset(off_storage, 0x33, sizeof(off_storage));
        for (int i = 0; i < 6018; ++i) data_storage[i] = 0x5A5A;
        off[-1] = 0xA1A1; off[200] = 0xB2B2;
        data[-1] = 0xC3C3; data[6016] = 0xD4D4;
        n = sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish,
                                        scratch, sizeof(scratch), off, 200,
                                        data, 6016, reason, sizeof(reason));
        Check(n == -1 && std::strcmp(reason, "message-count") == 0,
              "201 messages fail closed at 200-offset capacity");
        Check(AllZeroOffsets(off, 200) && off[-1] == 0xA1A1 && off[200] == 0xB2B2,
              "201-message failure clears only the 200-offset capacity and preserves canaries");
        Check(data[0] == 30000 && data[1] == 0x5A5A &&
                  data[-1] == (int16_t)0xC3C3 && data[6016] == (int16_t)0xD4D4,
              "capacity failure installs only EOM at data[0] with canaries intact");

        /* Malformed input on the same 200/6016 destination. */
        BuildCountFixture(blob, 1);
        WriteBe16(blob + kOffsetEnglish + 2, 0);
        std::memset(off_storage, 0x33, sizeof(off_storage));
        for (int i = 0; i < 6018; ++i) data_storage[i] = 0x5A5A;
        off[-1] = 0xA1A1; off[200] = 0xB2B2;
        data[-1] = 0xC3C3; data[6016] = 0xD4D4;
        n = sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish,
                                        scratch, sizeof(scratch), off, 200,
                                        data, 6016, reason, sizeof(reason));
        Check(n == -1 && std::strcmp(reason, "message-length") == 0,
              "malformed message on 200/6016 destination fails closed");
        Check(AllZeroOffsets(off, 200) && off[-1] == 0xA1A1 && off[200] == 0xB2B2 &&
                  data[0] == 30000 && data[1] == 0x5A5A &&
                  data[6016] == (int16_t)0xD4D4,
              "malformed input clears only capacities and preserves canaries");

        /* 6000+32 bytes ends at word 6016 (fits exactly). */
        BuildTwoLongMessages(blob, 32);
        std::memset(off_storage, 0x33, sizeof(off_storage));
        for (int i = 0; i < 6018; ++i) data_storage[i] = 0x5A5A;
        off[-1] = 0xA1A1; off[200] = 0xB2B2;
        data[-1] = 0xC3C3; data[6016] = 0xD4D4;
        n = sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish,
                                        scratch, sizeof(scratch), off, 200,
                                        data, 6016, reason, sizeof(reason));
        Check(n == 2, "6000+32-byte messages decode at 6016-word capacity");
        Check(off[0] == 0 && off[1] == 6000,
              "long-message offsets keep the byte-counted stride");
        Check(data[0] == 0x1111 && data[2999] == 30000 &&
                  data[6000] == 0x2222 && data[6015] == 30000,
              "6000+32 ends at word 6016 with both EOM words in place");
        Check(data[6016] == (int16_t)0xD4D4 && off[200] == 0xB2B2,
              "exact 6016-word decode leaves canaries untouched");

        /* 6000+34 bytes would end at word 6017 and must fail at 6016. */
        BuildTwoLongMessages(blob, 34);
        std::memset(off_storage, 0x33, sizeof(off_storage));
        for (int i = 0; i < 6018; ++i) data_storage[i] = 0x5A5A;
        off[-1] = 0xA1A1; off[200] = 0xB2B2;
        data[-1] = 0xC3C3; data[6016] = 0xD4D4;
        n = sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish,
                                        scratch, sizeof(scratch), off, 200,
                                        data, 6016, reason, sizeof(reason));
        Check(n == -1 && std::strcmp(reason, "data-range") == 0,
              "6000+34 bytes ending at word 6017 fails at 6016-word capacity");
        Check(AllZeroOffsets(off, 200) && off[-1] == 0xA1A1 && off[200] == 0xB2B2 &&
                  data[0] == 30000 && data[1] == 0x1111 &&
                  data[6016] == (int16_t)0xD4D4,
              "6017-word failure installs EOM fallback within 6016 capacity and keeps canaries");

        /* The same 6000+34 fixture fits the 7000-word overlay-1 destination. */
        static int16_t big_data_storage[7002];
        int16_t* big_data = &big_data_storage[1];
        std::memset(off_storage, 0x33, sizeof(off_storage));
        for (int i = 0; i < 7002; ++i) big_data_storage[i] = 0x5A5A;
        off[-1] = 0xA1A1; off[350] = 0xB2B2;
        big_data[-1] = 0xC3C3; big_data[7000] = 0xD4D4;
        n = sssv_native_decode_language(blob, sizeof(blob), kLanguageEnglish,
                                        scratch, sizeof(scratch), off, 350,
                                        big_data, 7000, reason, sizeof(reason));
        Check(n == 2 && big_data[0] == 0x1111 && big_data[2999] == 30000 &&
                  big_data[6000] == 0x2222 && big_data[6016] == 30000,
              "6000+34 ends at word 6017 and succeeds at 7000-word capacity");
        Check(big_data[7000] == (int16_t)0xD4D4 && off[350] == 0xB2B2,
              "7000-word decode leaves canaries untouched");
    }

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
