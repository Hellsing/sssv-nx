//
// RT64
//
// SSSVRecomp-NX 2026-12-11 - T05b P0 correction (MIT, RT64 contributors).
// The production texture cache creates the decode destination as
// RenderFormat::R8G8B8A8_UNORM with STORAGE | UNORDERED_ACCESS
// (src/render/rt64_texture_cache.cpp:1128-1129). DXC assigns
// RWTexture2D<float4> the typed SPIR-V image format Rgba32f by default, so
// the pinned shader and the RGBA8 view disagree. Pin the SPIR-V image format
// to the production view format; stores convert float4 to RGBA8 UNORM.
//

#include "TextureDecoder.hlsli"

#define GROUP_SIZE 8

struct TextureDecodeCB {
    uint2 Resolution;
    uint fmt;
    uint siz;
    uint address;
    uint stride;
    uint tlut;
    uint palette;
};

[[vk::push_constant]] ConstantBuffer<TextureDecodeCB> gConstants : register(b0);
Texture1D<uint> TMEM : register(t1);
[[vk::image_format("rgba8")]] RWTexture2D<float4> RGBA32 : register(u2);

[numthreads(GROUP_SIZE, GROUP_SIZE, 1)]
void CSMain(uint2 coord : SV_DispatchThreadID) {
    if ((coord.x < gConstants.Resolution.x) && (coord.y < gConstants.Resolution.y)) {
        RGBA32[coord] = sampleTMEM(coord, gConstants.siz, gConstants.fmt, gConstants.address, gConstants.stride, gConstants.tlut, gConstants.palette, TMEM);
    }
}