// SSSVRecomp-NX 2026-12-11 (T05b) — shared synthetic F3DEX content.

#include "synthetic_content.h"

#include <cstring>
#include <vector>

#include "gbi/rt64_gbi_f3dex.h"
#include "gbi/rt64_gbi_rdp.h"
#include "hle/rt64_rsp.h"
#include "shared/rt64_f3d_defines.h"

namespace sssvnx::synthetic {
    namespace {
        struct DisplayListBuilder {
            std::vector<RT64::DisplayList> words;

            void push(uint32_t w0, uint32_t w1) {
                RT64::DisplayList command;
                command.w0 = w0;
                command.w1 = w1;
                words.push_back(command);
            }
        };

        void commandSetColorImage(DisplayListBuilder &builder, uint32_t address) {
            const uint32_t w0 = 0xFF000000U | (uint32_t(G_IM_FMT_RGBA) << 21) | (uint32_t(G_IM_SIZ_32b) << 19) | (kFramebufferWidth - 1);
            builder.push(w0, address);
        }

        void commandSetScissor(DisplayListBuilder &builder) {
            builder.push(0xED000000U | (0U << 12) | 0U, ((kFramebufferWidth * 4) << 12) | (kFramebufferHeight * 4));
        }

        void commandSetOtherModeH(DisplayListBuilder &builder, uint32_t size, uint32_t offset, uint32_t data) {
            builder.push(0xBA000000U | (size & 0xFFU) | ((offset & 0xFFU) << 8), data);
        }

        void commandSetFillColor(DisplayListBuilder &builder, uint32_t rgba) {
            builder.push(0xF7000000U, rgba);
        }

        void commandFillRect(DisplayListBuilder &builder, uint32_t ulx, uint32_t uly, uint32_t lrx, uint32_t lry) {
            builder.push(0xF6000000U | ((lrx & 0xFFFU) << 12) | (lry & 0xFFFU), ((ulx & 0xFFFU) << 12) | (uly & 0xFFFU));
        }

        void commandMatrix(DisplayListBuilder &builder, uint32_t address, uint8_t params) {
            builder.push(0x01000000U | (uint32_t(params) << 16), address);
        }

        void commandViewport(DisplayListBuilder &builder, uint32_t address) {
            builder.push(0x03000000U | (0x80U << 16), address);
        }

        void commandVertices(DisplayListBuilder &builder, uint32_t address, uint32_t count, uint32_t destination) {
            // F3DEX G_VTX: 6-bit count at bit 10, 7-bit destination at bit 17.
            builder.push(0x04000000U | ((count & 0x3FU) << 10) | ((destination & 0x7FU) << 17), address);
        }

        void commandTriangle(DisplayListBuilder &builder, uint32_t a, uint32_t b, uint32_t c) {
            // F3DEX G_TRI1: 7-bit vertex-cache indices at bits 17, 9 and 1.
            builder.push(0xBF000000U, ((a * 2) << 16) | ((b * 2) << 8) | (c * 2));
        }

        void commandCombineShade(DisplayListBuilder &builder) {
            // 1-cycle (A - B) * C + D with A=D=SHADE, B=ZERO, C=ZERO.
            builder.push(0xFC00008AU, 0x089C013CU);
        }

        void commandSetTextureImage(DisplayListBuilder &builder, uint8_t fmt, uint8_t siz, uint16_t width, uint32_t address) {
            builder.push(0xFD000000U | (uint32_t(fmt) << 21) | (uint32_t(siz) << 19) | (uint32_t(width - 1) & 0xFFFU), address);
        }

        void commandSetTile(DisplayListBuilder &builder, uint8_t tile, uint8_t fmt, uint8_t siz, uint16_t line, uint16_t tmem, uint8_t palette) {
            const uint32_t w0 = 0xF5000000U | (uint32_t(fmt) << 21) | (uint32_t(siz) << 19) | (uint32_t(line & 0x1FFU) << 9) | (uint32_t(tmem) & 0x1FFU);
            const uint32_t w1 = (uint32_t(tile) << 24) | (uint32_t(palette) << 20);
            builder.push(w0, w1);
        }

        void commandSetTileSize(DisplayListBuilder &builder, uint8_t tile, uint16_t uls, uint16_t ult, uint16_t lrs, uint16_t lrt) {
            const uint32_t w0 = 0xF2000000U | (uint32_t(uls & 0xFFFU) << 12) | uint32_t(ult & 0xFFFU);
            const uint32_t w1 = (uint32_t(tile) << 24) | (uint32_t(lrs & 0xFFFU) << 12) | uint32_t(lrt & 0xFFFU);
            builder.push(w0, w1);
        }

        void commandLoadBlock(DisplayListBuilder &builder, uint8_t tile, uint16_t uls, uint16_t ult, uint16_t lrs, uint16_t dxt) {
            const uint32_t w0 = 0xF3000000U | (uint32_t(uls & 0xFFFU) << 12) | uint32_t(ult & 0xFFFU);
            const uint32_t w1 = (uint32_t(tile) << 24) | (uint32_t(lrs & 0xFFFU) << 12) | (uint32_t(dxt) & 0xFFFU);
            builder.push(w0, w1);
        }

        void commandTexture(DisplayListBuilder &builder, uint8_t on, uint8_t tile, uint8_t level, uint16_t sc, uint16_t tc) {
            // F3DEX (not F3DEX2) uses 0xBB for G_TEXTURE; 0xD7 is the F3DEX2 opcode.
            const uint32_t w0 = 0xBB000000U | (uint32_t(level & 0x7U) << 11) | (uint32_t(tile & 0x7U) << 8) | uint32_t(on);
            const uint32_t w1 = (uint32_t(sc) << 16) | uint32_t(tc);
            builder.push(w0, w1);
        }

        void commandSetPrimColor(DisplayListBuilder &builder, uint32_t rgba) {
            builder.push(0xFA000000U, rgba);
        }

        void commandCombineTexture(DisplayListBuilder &builder) {
            // One-cycle texture pass: (TEXEL0 - 0) * 0 + TEXEL0 with primitive
            // alpha zero, so the result is TEXEL0 and its alpha.
            builder.push(0xFC00102AU, 0x089C0079U);
        }

        void commandFullSync(DisplayListBuilder &builder) {
            builder.push(0xE9000000U, 0);
        }

        void commandEndDisplayList(DisplayListBuilder &builder) {
            builder.push(0xB8000000U, 0);
        }

        void writeTexture(uint8_t *rdram) {
            // 16x16 RGBA16 with four 8x8 colour regions: red, green / blue, white.
            const uint16_t red = 0xF801;
            const uint16_t green = 0x07C1;
            const uint16_t blue = 0x003F;
            const uint16_t white = 0xFFFF;
            uint16_t *texture = reinterpret_cast<uint16_t *>(rdram + kTextureAddress);
            for (uint32_t y = 0; y < kTextureSize; y++) {
                for (uint32_t x = 0; x < kTextureSize; x++) {
                    const bool right = (x >= kTextureSize / 2);
                    const bool bottom = (y >= kTextureSize / 2);
                    texture[y * kTextureSize + x] = right ? (bottom ? white : green) : (bottom ? blue : red);
                }
            }
        }

        void writeFixedMatrix(uint8_t *rdram, uint32_t address, const float values[4][4]) {
            RT64::FixedMatrix matrix = {};
            for (uint32_t i = 0; i < 4; i++) {
                for (uint32_t j = 0; j < 4; j++) {
                    const int32_t fixed = int32_t(values[i][j] * 65536.0f);
                    // FixedMatrix::toFloat(i, j) reads column j ^ 1 (the N64's
                    // paired-column ordering). Store each column in its read slot.
                    const uint32_t slot = j ^ 1U;
                    matrix.integer[i][slot] = int16_t(fixed >> 16);
                    matrix.frac[i][slot] = uint16_t(fixed & 0xFFFF);
                }
            }
            std::memcpy(rdram + address, &matrix, sizeof(matrix));
        }

        void writeViewport(uint8_t *rdram, uint32_t address) {
            Vp_t viewport = {};
            viewport.vscale[0] = int16_t(120 * 4);
            viewport.vscale[1] = int16_t(160 * 4);
            viewport.vscale[2] = 0;
            viewport.vscale[3] = 511;
            viewport.vtrans[0] = int16_t(120 * 4);
            viewport.vtrans[1] = int16_t(160 * 4);
            viewport.vtrans[2] = 0;
            viewport.vtrans[3] = 0;
            std::memcpy(rdram + address, &viewport, sizeof(viewport));
        }

        void writeVertex(uint8_t *rdram, uint32_t address, uint32_t index, int16_t x, int16_t y) {
            RT64::RSP::Vertex vertex = {};
            vertex.x = x;
            vertex.y = y;
            vertex.z = 0;
            vertex.flag = 0;
            vertex.s = 0;
            vertex.t = 0;
            vertex.color.r = 255;
            vertex.color.g = 255;
            vertex.color.b = 255;
            vertex.color.a = 255;
            std::memcpy(rdram + address + index * sizeof(RT64::RSP::Vertex), &vertex, sizeof(vertex));
        }

        void writeTexturedVertex(uint8_t *rdram, uint32_t address, uint32_t index, int16_t x, int16_t y, int16_t s, int16_t t) {
            RT64::RSP::Vertex vertex = {};
            vertex.x = x;
            vertex.y = y;
            vertex.z = 0;
            vertex.flag = 0;
            vertex.s = s;
            vertex.t = t;
            vertex.color.r = 255;
            vertex.color.g = 255;
            vertex.color.b = 255;
            vertex.color.a = 255;
            std::memcpy(rdram + address + index * sizeof(RT64::RSP::Vertex), &vertex, sizeof(vertex));
        }
    }

    uint64_t BuildDisplayList(uint8_t *rdram, uint32_t triangleLeft, bool withTriangle) {
        DisplayListBuilder builder;

        commandSetColorImage(builder, kFramebufferAddress);
        commandSetScissor(builder);
        commandSetOtherModeH(builder, 2, 20, 3U << 20);
        commandSetFillColor(builder, 0xFF0000FFU);
        commandFillRect(builder, 0, 0, kFramebufferWidth * 4, kFramebufferHeight * 4);
        commandSetOtherModeH(builder, 2, 20, 0U);

        if (withTriangle) {
            const float projection[4][4] = {
                { 1.0f / 160.0f, 0.0f, 0.0f, 0.0f },
                { 0.0f, -1.0f / 120.0f, 0.0f, 0.0f },
                { 0.0f, 0.0f, 1.0f, 0.0f },
                { -1.0f, 1.0f, 0.0f, 1.0f },
            };
            const float modelView[4][4] = {
                { 1.0f, 0.0f, 0.0f, 0.0f },
                { 0.0f, 1.0f, 0.0f, 0.0f },
                { 0.0f, 0.0f, 1.0f, 0.0f },
                { 0.0f, 0.0f, 0.0f, 1.0f },
            };

            writeFixedMatrix(rdram, kMatrixAddress, projection);
            writeFixedMatrix(rdram, kMatrixAddress + sizeof(RT64::FixedMatrix), modelView);
            writeViewport(rdram, kViewportAddress);

            const int16_t left = int16_t(triangleLeft);
            writeVertex(rdram, kVertexAddress, 0, left, 80);
            writeVertex(rdram, kVertexAddress, 1, int16_t(left + 160), 80);
            writeVertex(rdram, kVertexAddress, 2, int16_t(left + 80), 200);

            commandMatrix(builder, kMatrixAddress, 0x03);
            commandMatrix(builder, kMatrixAddress + sizeof(RT64::FixedMatrix), 0x02);
            commandViewport(builder, kViewportAddress);
            commandCombineShade(builder);
            commandVertices(builder, kVertexAddress, 3, 0);
            commandTriangle(builder, 0, 1, 2);
        }

        commandFullSync(builder);
        commandEndDisplayList(builder);

        const size_t bytes = builder.words.size() * sizeof(RT64::DisplayList);
        std::memcpy(rdram + kDisplayListAddress, builder.words.data(), bytes);
        return bytes;
    }

    uint64_t BuildTexturedDisplayList(uint8_t *rdram) {
        DisplayListBuilder builder;

        commandSetColorImage(builder, kFramebufferAddress);
        commandSetScissor(builder);
        commandSetOtherModeH(builder, 2, 20, 3U << 20);
        commandSetFillColor(builder, 0x000000FFU);
        commandFillRect(builder, 0, 0, kFramebufferWidth * 4, kFramebufferHeight * 4);
        commandSetOtherModeH(builder, 2, 20, 0U);

        const float projection[4][4] = {
            { 1.0f / 160.0f, 0.0f, 0.0f, 0.0f },
            { 0.0f, -1.0f / 120.0f, 0.0f, 0.0f },
            { 0.0f, 0.0f, 1.0f, 0.0f },
            { -1.0f, 1.0f, 0.0f, 1.0f },
        };
        const float modelView[4][4] = {
            { 1.0f, 0.0f, 0.0f, 0.0f },
            { 0.0f, 1.0f, 0.0f, 0.0f },
            { 0.0f, 0.0f, 1.0f, 0.0f },
            { 0.0f, 0.0f, 0.0f, 1.0f },
        };
        writeFixedMatrix(rdram, kMatrixAddress, projection);
        writeFixedMatrix(rdram, kMatrixAddress + sizeof(RT64::FixedMatrix), modelView);
        writeViewport(rdram, kViewportAddress);

        writeTexture(rdram);
        commandSetTextureImage(builder, uint8_t(G_IM_FMT_RGBA), uint8_t(G_IM_SIZ_16b), kTextureSize, kTextureAddress);
        commandSetTile(builder, 0, uint8_t(G_IM_FMT_RGBA), uint8_t(G_IM_SIZ_16b), 4, 0, 0);
        commandLoadBlock(builder, 0, 0, 0, kTextureSize * kTextureSize - 1, 0);
        commandSetTileSize(builder, 0, 0, 0, (kTextureSize - 1) * 4, (kTextureSize - 1) * 4);
        commandTexture(builder, 1, 0, 0, 0xFFFF, 0xFFFF);
        commandSetPrimColor(builder, 0x00000000U);
        commandCombineTexture(builder);

        const int16_t left = 80;
        const int16_t top = 80;
        const int16_t right = 240;
        const int16_t bottom = 200;
        const int16_t sMax = int16_t(kTextureSize * 32);
        const int16_t tMax = int16_t(kTextureSize * 32);
        writeTexturedVertex(rdram, kVertexAddress, 0, left, top, 0, 0);
        writeTexturedVertex(rdram, kVertexAddress, 1, right, top, sMax, 0);
        writeTexturedVertex(rdram, kVertexAddress, 2, right, bottom, sMax, tMax);
        writeTexturedVertex(rdram, kVertexAddress, 3, left, bottom, 0, tMax);

        builder.push(0xB7000000U, 0U);
        commandMatrix(builder, kMatrixAddress, 0x03);
        commandMatrix(builder, kMatrixAddress + sizeof(RT64::FixedMatrix), 0x02);
        commandViewport(builder, kViewportAddress);
        commandVertices(builder, kVertexAddress, 4, 0);
        commandTriangle(builder, 0, 1, 2);
        commandTriangle(builder, 0, 2, 3);

        commandFullSync(builder);
        commandEndDisplayList(builder);

        const size_t bytes = builder.words.size() * sizeof(RT64::DisplayList);
        std::memcpy(rdram + kDisplayListAddress, builder.words.data(), bytes);
        return bytes;
    }

    void WriteSyntheticUcode(uint8_t *rdram) {
        // Deterministic, obviously synthetic bytes. A real F3DEX image is
        // deliberately absent: the fixture must not carry ROM-derived data.
        for (uint32_t i = 0; i < kUcodeSize; i++) {
            rdram[kUcodeAddress + i] = uint8_t(0x40U + ((i * 7U) & 0x3FU));
        }
        for (uint32_t i = 0; i < kUcodeDataSize; i++) {
            rdram[kUcodeDataAddress + i] = uint8_t(0x80U + ((i * 13U) & 0x7FU));
        }
    }
}
