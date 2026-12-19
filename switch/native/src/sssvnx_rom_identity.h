/*
 * Trusted runtime identity of the supported Space Station Silicon Valley
 * revision (US 1.0). These are identity metadata only, never game payload.
 *
 * The SHA-256 is the authoritative verification digest over the canonical
 * big-endian (z64) 8 MiB image after byte-order normalization. The header
 * CRC/name/country fields are diagnostic metadata only and never sufficient
 * to accept an image.
 */
#pragma once

#include <stdint.h>

#define SSSVNX_ROM_SIZE 0x800000u
#define SSSVNX_ROM_SHA256_HEX \
    "B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473"
#define SSSVNX_ROM_SHA1_HEX \
    "E5E09205AA743A9E5043A42DF72ADC379C746B0B"
#define SSSVNX_ROM_XXH3_64_HEX "912A068AADB0D0C5"
#define SSSVNX_ROM_CRC1 0xBFE23884u
#define SSSVNX_ROM_CRC2 0xEF48EAAFu
#define SSSVNX_ROM_IMAGE_NAME "Silicon Valley"
#define SSSVNX_ROM_COUNTRY_CODE 'E'
#define SSSVNX_GAME_ID "sssv.n64.us.1.0"

static const uint8_t SSSVNX_ROM_SHA256_BYTES[32] = {
    0xB1, 0x25, 0xBF, 0x0D, 0x76, 0x15, 0x47, 0xBA,
    0x87, 0x8E, 0x44, 0xEF, 0x83, 0xF9, 0xE1, 0xEC,
    0x3F, 0x40, 0x0D, 0xA7, 0xC4, 0x6C, 0xF9, 0xA4,
    0x04, 0xB6, 0xCA, 0xEE, 0x6F, 0x9B, 0xA4, 0x73,
};
