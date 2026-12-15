/*
 * Bounded RNC Method-1 corpus/malformed host test.
 *
 * The corpus and expected hashes are generated at test time from the verified
 * local ROM by build_level_rnc_all_test.py using the independent Python rncu
 * reference; no ROM-derived bytes are committed here.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sssvnx_level.h"
#include "rnc_cases.h"

static uint64_t fnv1a64(const uint8_t *data, size_t bytes) {
    uint64_t h = 0xCBF29CE484222325ULL;
    for (size_t i = 0; i < bytes; ++i) {
        h ^= data[i];
        h *= 0x100000001B3ULL;
    }
    return h;
}

static int g_checks;
static int g_failures;

static void check(int condition, const char *what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        if (g_failures <= 40) {
            printf("FAIL: %s\n", what);
        }
    }
}

int main(int argc, char **argv) {
    static uint8_t out[0x40000 + 64];
    FILE *f;
    long file_size;
    uint8_t *corpus;
    size_t expected_size = 0;
    uint32_t first_offset = 0;
    uint32_t first_comp_len = 0;
    uint32_t first_usize = 0;
    int first_seen = 0;

    for (size_t i = 0; i < kRncCaseCount; ++i) {
        if (kRncCases[i].offset != expected_size) {
            printf("FAIL: corpus offset discontinuity at case %zu\n", i);
            return 1;
        }
        expected_size += kRncCases[i].comp_len;
        if (!first_seen) {
            first_seen = 1;
            first_offset = kRncCases[i].offset;
            first_comp_len = kRncCases[i].comp_len;
            first_usize = kRncCases[i].usize;
        }
    }
    if (argc < 2) {
        printf("FAIL: corpus path argument missing\n");
        return 1;
    }
    f = fopen(argv[1], "rb");
    if (f == NULL) {
        printf("FAIL: corpus open\n");
        return 1;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        printf("FAIL: corpus seek\n");
        return 1;
    }
    file_size = ftell(f);
    if (file_size < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        printf("FAIL: corpus tell/seek\n");
        return 1;
    }
    if ((size_t)file_size != expected_size) {
        fclose(f);
        printf("FAIL: corpus size %ld != %zu\n", file_size, expected_size);
        return 1;
    }
    corpus = (uint8_t *)malloc(expected_size ? expected_size : 1);
    if (corpus == NULL) {
        fclose(f);
        printf("FAIL: corpus allocation\n");
        return 1;
    }
    if (expected_size != 0 &&
        fread(corpus, 1, expected_size, f) != expected_size) {
        fclose(f);
        free(corpus);
        printf("FAIL: corpus read\n");
        return 1;
    }
    fclose(f);

    for (size_t i = 0; i < kRncCaseCount; ++i) {
        const RncCase *c = &kRncCases[i];
        uint32_t got = 0;
        int rc;
        memset(out, 0xA5, (size_t)c->usize + 64u);
        rc = sssv_native_unpack_rnc_bounded(
            corpus + c->offset, c->comp_len, out, c->usize + 64u, &got);
        if (rc != 0 && g_failures < 20) {
            printf("CASE_FAIL idx=%zu rc=%d usize=%u label=%s\n",
                   i, rc, c->usize, c->label);
        }
        check(rc == 0, "corpus decode rc");
        check(got == c->usize, "corpus decoded size");
        if (rc == 0) {
            uint64_t hash = fnv1a64(out, c->usize);
            check(hash == c->fnv, "corpus decoded hash matches python oracle");
        }
        int guard_ok = 1;
        for (uint32_t j = 0; j < 64u; ++j) {
            if (out[c->usize + j] != 0xA5) {
                guard_ok = 0;
                break;
            }
        }
        check(guard_ok, "corpus destination guard intact");
    }

    /* Malformed header and body checks. */
    {
        static uint8_t tiny[64];
        static uint8_t dst[128];
        static const uint8_t valid_header[18] = {
            'R','N','C',1, 0,0,0,16, 0,0,0,4, 0,0,0,0,0,0
        };
        uint32_t got = 0;
        check(sssv_native_unpack_rnc_bounded(NULL, 18, dst, sizeof(dst), &got) != 0,
              "null source rejected");
        check(sssv_native_unpack_rnc_bounded(valid_header, 18, NULL, 128, &got) != 0,
              "null destination rejected");
        check(sssv_native_unpack_rnc_bounded(valid_header, 17, dst, sizeof(dst), &got) != 0,
              "short header rejected");
        memcpy(tiny, valid_header, 18);
        tiny[0] = 'X';
        check(sssv_native_unpack_rnc_bounded(tiny, 22, dst, sizeof(dst), &got) != 0,
              "bad magic rejected");
        memcpy(tiny, valid_header, 18);
        tiny[3] = 2;
        check(sssv_native_unpack_rnc_bounded(tiny, 22, dst, sizeof(dst), &got) != 0,
              "method 2 rejected");
        memcpy(tiny, valid_header, 18);
        tiny[7] = 0;
        check(sssv_native_unpack_rnc_bounded(tiny, 22, dst, sizeof(dst), &got) != 0,
              "zero uncompressed size rejected");
        memcpy(tiny, valid_header, 18);
        check(sssv_native_unpack_rnc_bounded(tiny, 22, dst, 15, &got) != 0,
              "uncompressed size above capacity rejected");
        memcpy(tiny, valid_header, 18);
        tiny[11] = 0;
        check(sssv_native_unpack_rnc_bounded(tiny, 22, dst, sizeof(dst), &got) != 0,
              "zero compressed size rejected");
        memcpy(tiny, valid_header, 18);
        tiny[11] = 5;
        check(sssv_native_unpack_rnc_bounded(tiny, 22, dst, sizeof(dst), &got) != 0,
              "compressed size past source rejected");
        memcpy(tiny, valid_header, 18);
        memset(tiny + 18, 0, 4);
        memset(dst, 0xA5, sizeof(dst));
        check(sssv_native_unpack_rnc_bounded(tiny, 22, dst, sizeof(dst), &got) != 0,
              "zero-body stream rejected");
        {
            int intact = 1;
            for (size_t i = 0; i < sizeof(dst); ++i) {
                if (dst[i] != 0xA5) {
                    intact = 0;
                    break;
                }
            }
            check(intact, "malformed rejection leaves destination untouched");
        }
        if (first_seen && first_comp_len > 0) {
            check(sssv_native_unpack_rnc_bounded(corpus + first_offset,
                                                first_comp_len - 1,
                                                dst, sizeof(dst), &got) != 0,
                  "truncated corpus stream rejected");
            check(sssv_native_unpack_rnc_bounded(corpus + first_offset,
                                                first_comp_len,
                                                dst,
                                                first_usize > 0 ? first_usize - 1 : 0,
                                                &got) != 0,
                  "corpus destination capacity rejected");
        }
    }

    free(corpus);
    printf("RNC_CORPUS cases=%zu bytes=%zu\n", kRncCaseCount, expected_size);
    printf("RESULT %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
