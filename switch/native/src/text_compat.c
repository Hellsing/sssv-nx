/*
 * Portable big-endian language text decode for the native source route.
 *
 * See compat/sssvnx_text.h for the format and layout contract. This file has
 * no platform dependencies so the same source is host-tested by
 * switch/native/tests/text_compat_test.cpp.
 */

#include "sssvnx_text.h"

#include <string.h>

#define SSSV_LANG_HEADER_ENTRIES 9u
#define SSSV_LANG_COPY_BYTES 12000u
#define SSSV_LANG_EOM 30000

static void set_reason(char* reason, size_t reason_size, const char* text) {
    if (reason == NULL || reason_size == 0) {
        return;
    }
    size_t i = 0;
    if (text != NULL) {
        while (text[i] != '\0' && i + 1 < reason_size) {
            reason[i] = text[i];
            ++i;
        }
    }
    reason[i] = '\0';
}

static void install_fallback(uint16_t* msg_offsets, size_t msg_offsets_count,
                             int16_t* data, size_t data_capacity) {
    if (msg_offsets != NULL) {
        for (size_t i = 0; i < msg_offsets_count; ++i) {
            msg_offsets[i] = 0;
        }
    }
    if (data != NULL && data_capacity != 0) {
        data[0] = (int16_t)SSSV_LANG_EOM;
    }
}

static int fail(uint16_t* msg_offsets, size_t msg_offsets_count, int16_t* data,
                size_t data_capacity, char* reason, size_t reason_size,
                const char* token) {
    set_reason(reason, reason_size, token);
    install_fallback(msg_offsets, msg_offsets_count, data, data_capacity);
    return -1;
}

static uint32_t read_be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) |
           (uint32_t)p[3];
}

int sssv_native_decode_language(const uint8_t* decompressed, size_t decompressed_size,
                                int language, uint8_t* scratch, size_t scratch_size,
                                uint16_t* msg_offsets, size_t msg_offsets_count,
                                int16_t* data, size_t data_capacity, char* reason,
                                size_t reason_size) {
    set_reason(reason, reason_size, NULL);
    if (decompressed == NULL || scratch == NULL || msg_offsets == NULL || data == NULL) {
        return fail(msg_offsets, msg_offsets_count, data, data_capacity, reason,
                    reason_size, "bad-buffer");
    }
    if (decompressed_size < SSSV_LANG_HEADER_ENTRIES * 4u ||
        scratch_size < SSSV_LANG_COPY_BYTES || data_capacity == 0) {
        return fail(msg_offsets, msg_offsets_count, data, data_capacity, reason,
                    reason_size, "buffer-small");
    }
    if (language < 0 || (uint32_t)language >= SSSV_LANG_HEADER_ENTRIES) {
        return fail(msg_offsets, msg_offsets_count, data, data_capacity, reason,
                    reason_size, "bad-language");
    }

    const uint32_t offset = read_be32(decompressed + (size_t)language * 4u);
    if ((size_t)offset > decompressed_size ||
        decompressed_size - (size_t)offset < SSSV_LANG_COPY_BYTES) {
        return fail(msg_offsets, msg_offsets_count, data, data_capacity, reason,
                    reason_size, "offset-range");
    }

    /* Copy exactly 12000 bytes like the original code, converting each
       big-endian s16 word into host representation. */
    const uint8_t* src = decompressed + (size_t)offset;
    for (size_t i = 0; i < SSSV_LANG_COPY_BYTES; i += 2u) {
        const uint16_t value =
            (uint16_t)(((uint16_t)src[i] << 8) | (uint16_t)src[i + 1]);
        memcpy(scratch + i, &value, sizeof(value));
    }

    int16_t num_msgs = 0;
    memcpy(&num_msgs, scratch, sizeof(num_msgs));
    if (num_msgs < 0 || (size_t)num_msgs > msg_offsets_count) {
        return fail(msg_offsets, msg_offsets_count, data, data_capacity, reason,
                    reason_size, "message-count");
    }

    /* R49: every successful decode (including zero messages) clears the
       caller's entire offsets table so stale entries from an earlier load or
       from the font scratch overlap can never be followed. */
    for (size_t i = 0; i < msg_offsets_count; ++i) {
        msg_offsets[i] = 0;
    }
    size_t src_off = 2u;
    size_t copied = 0u;
    for (int i = 0; i < (int)num_msgs; ++i) {
        if (SSSV_LANG_COPY_BYTES - src_off < 2u) {
            return fail(msg_offsets, msg_offsets_count, data, data_capacity, reason,
                        reason_size, "message-range");
        }
        int16_t msg_length = 0;
        memcpy(&msg_length, scratch + src_off, sizeof(msg_length));
        src_off += 2u;
        if (msg_length < 2 || (msg_length & 1) != 0) {
            return fail(msg_offsets, msg_offsets_count, data, data_capacity, reason,
                        reason_size, "message-length");
        }
        const size_t length = (size_t)msg_length;
        if (length > SSSV_LANG_COPY_BYTES - src_off) {
            return fail(msg_offsets, msg_offsets_count, data, data_capacity, reason,
                        reason_size, "message-range");
        }
        if (copied > data_capacity || length / 2u > data_capacity - copied ||
            copied > 0xFFFFu) {
            return fail(msg_offsets, msg_offsets_count, data, data_capacity, reason,
                        reason_size, "data-range");
        }
        int16_t last_word = 0;
        memcpy(&last_word, scratch + src_off + length - 2u, sizeof(last_word));
        if (last_word != (int16_t)SSSV_LANG_EOM) {
            return fail(msg_offsets, msg_offsets_count, data, data_capacity, reason,
                        reason_size, "message-eom");
        }

        msg_offsets[i] = (uint16_t)copied;
        /* The original game stores at (s16*)(dst) + copied, i.e. 2*copied
           bytes, while advancing copied by the byte length. Preserve that
           exact layout so get_message_address_by_id(data[messages[id]])
           continues to resolve the same words as the N64 build. */
        memcpy((uint8_t*)data + copied * 2u, scratch + src_off, length);
        copied += length;
        src_off += length;
    }

    if (num_msgs == 0) {
        /* Zero-message success is a valid fail-closed empty text state. */
        data[0] = (int16_t)SSSV_LANG_EOM;
    }
    return (int)num_msgs;
}
