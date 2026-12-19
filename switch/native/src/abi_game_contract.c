/*
 * Compile-time contract for the game-side data structures the native bridge
 * touches. This translation unit is intentionally part of both the game target
 * and the libultra compatibility target: a target that selects different
 * headers or flags must fail here, not at runtime.
 */

#include <stddef.h>
#include <stdint.h>

#include <ultra64.h>
#include <PR/gbi.h>
#include <PR/sched.h>

#include "structs.h"

#include "sssvnx_abi_contract.h"

/* Fixed-point position layout. The pinned big-endian N64 union { s16 h; s32 w; }
   puts h at the high half of the 32-bit word; the staged little-endian target
   overlays w with { u16 fraction; s16 h; } so h is at offset 2. A big-endian
   target would invert the anonymous struct fields, so fail closed there. */
#if !defined(__BYTE_ORDER__) || !defined(__ORDER_LITTLE_ENDIAN__) || \
    __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "sssv-nx staged Pos layout requires a little-endian target"
#endif
SSSVNX_ABI_ASSERT(sizeof(Pos) == 4, "Pos must be 4 bytes");
SSSVNX_ABI_ASSERT(_Alignof(Pos) == 4, "Pos must have 4-byte alignment");
SSSVNX_ABI_ASSERT(offsetof(Pos, w) == 0, "Pos.w must be at offset 0");
SSSVNX_ABI_ASSERT(offsetof(Pos, h) == 2, "Pos.h must be at the high half (offset 2)");
SSSVNX_ABI_ASSERT(sizeof(Position) == 12, "Position must be 12 bytes");
SSSVNX_ABI_ASSERT(offsetof(Position, xPos) == 0, "Position.xPos offset");
SSSVNX_ABI_ASSERT(offsetof(Position, zPos) == 4, "Position.zPos offset");
SSSVNX_ABI_ASSERT(offsetof(Position, yPos) == 8, "Position.yPos offset");

/* Fixed-point FracIntHelper layout. The pinned big-endian union { s32 w; u16
   h.unk0/2/4/6; } aliases h.unk0/unk4 with the high halves of w.unk0/unk4 and
   h.unk2/unk6 with the low halves. The staged little-endian target physically
   orders those halves unk2, unk0, unk6, unk4 while keeping the signed words at
   offsets 0 and 4. See transform_fracint_little_endian. */
SSSVNX_ABI_ASSERT(sizeof(FracIntHelper) == 8, "FracIntHelper must be 8 bytes");
SSSVNX_ABI_ASSERT(_Alignof(FracIntHelper) == 4,
                  "FracIntHelper must have 4-byte alignment");
SSSVNX_ABI_ASSERT(offsetof(FracIntHelper, w.unk0) == 0,
                  "FracIntHelper.w.unk0 offset");
SSSVNX_ABI_ASSERT(offsetof(FracIntHelper, w.unk4) == 4,
                  "FracIntHelper.w.unk4 offset");
SSSVNX_ABI_ASSERT(offsetof(FracIntHelper, h.unk0) == 2,
                  "FracIntHelper.h.unk0 high half of w.unk0");
SSSVNX_ABI_ASSERT(offsetof(FracIntHelper, h.unk2) == 0,
                  "FracIntHelper.h.unk2 low half of w.unk0");
SSSVNX_ABI_ASSERT(offsetof(FracIntHelper, h.unk4) == 6,
                  "FracIntHelper.h.unk4 high half of w.unk4");
SSSVNX_ABI_ASSERT(offsetof(FracIntHelper, h.unk6) == 4,
                  "FracIntHelper.h.unk6 low half of w.unk4");

/* CmdType61 operation bitfields. The pinned header declares unk0 then unk4
   in CmdType61.unk7; on the big-endian N64 the first declared field is the
   high nibble. The staged little-endian target swaps the declarations so unk0
   still aliases the high nibble of the serialized operation byte and unk4 the
   low nibble (see transform_cmd61_little_endian). A big-endian target would
   invert the meaning again, so fail closed there. */
#if !defined(__BYTE_ORDER__) || !defined(__ORDER_LITTLE_ENDIAN__) || \
    __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "sssv-nx staged CmdType61 bitfield layout requires a little-endian target"
#endif
SSSVNX_ABI_ASSERT(sizeof(CmdType61) == 8, "CmdType61 must be 8 bytes");
SSSVNX_ABI_ASSERT(_Alignof(CmdType61) == 2, "CmdType61 alignment");
SSSVNX_ABI_ASSERT(offsetof(CmdType61, unk0) == 0, "CmdType61.unk0 offset");
SSSVNX_ABI_ASSERT(offsetof(CmdType61, unk2) == 2, "CmdType61.unk2 offset");
SSSVNX_ABI_ASSERT(offsetof(CmdType61, unk4) == 4, "CmdType61.unk4 offset");
SSSVNX_ABI_ASSERT(offsetof(CmdType61, unk6) == 6, "CmdType61.unk6 offset");
SSSVNX_ABI_ASSERT(offsetof(CmdType61, unk7) == 7, "CmdType61.unk7 offset");

/* CmdType77 camera/effect bitfields. The pinned header declares byte 6 as
   s8 unk0:5, u8 unk5:1, u8 unk6:1, u8 pad7:1 and byte 7 as u8 unk0:5,
   u8 unk5:3; on big-endian IDO the first field occupies the high bits, while
   little-endian GCC/Clang allocates the first declared field in the low bits.
   The staged little-endian declarations therefore reverse each one-byte
   declaration order so the original N64 wire positions are preserved
   (see transform_cmd77_little_endian). A big-endian target would invert the
   meaning, so fail closed there. */
#if !defined(__BYTE_ORDER__) || !defined(__ORDER_LITTLE_ENDIAN__) || \
    __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "sssv-nx staged CmdType77 bitfield layout requires a little-endian target"
#endif
SSSVNX_ABI_ASSERT(sizeof(CmdType77) == 8, "CmdType77 must be 8 bytes");
SSSVNX_ABI_ASSERT(_Alignof(CmdType77) == 1, "CmdType77 alignment");
SSSVNX_ABI_ASSERT(offsetof(CmdType77, unk0) == 0, "CmdType77.unk0 offset");
SSSVNX_ABI_ASSERT(offsetof(CmdType77, unk5) == 5, "CmdType77.unk5 offset");
SSSVNX_ABI_ASSERT(offsetof(CmdType77, unk6) == 6, "CmdType77.unk6 offset");
SSSVNX_ABI_ASSERT(offsetof(CmdType77, unk7) == 7, "CmdType77.unk7 offset");

/* OSScTask is written by the game into FrameContext.tasks[taskIdx]. The slot
   must be at least one full OSScTask and the stride must equal the slot. */
SSSVNX_ABI_ASSERT(sizeof(OSScTask) == 0xA0,
                  "OSScTask must be 160 bytes on the native LP64 target");
SSSVNX_ABI_ASSERT(sizeof(((FrameContext*)0)->tasks[0]) == sizeof(OSScTask),
                  "FrameContext task storage must be exactly one OSScTask");
SSSVNX_ABI_ASSERT(offsetof(FrameContext, tasks[1]) - offsetof(FrameContext, tasks[0]) ==
                      sizeof(OSScTask),
                  "FrameContext task slots must not overlap");
SSSVNX_ABI_ASSERT(offsetof(FrameContext, dl) >= 12 * sizeof(OSScTask),
                  "FrameContext.dl must follow all 12 task slots");
SSSVNX_ABI_ASSERT(sizeof(((FrameContext*)0)->framebuffer) == sizeof(uintptr_t),
                  "FrameContext.framebuffer must be a full-width host pointer");

/* Sprite2D descriptor contract (gfx_translate.cpp SpriteDescriptor). The game's
   guSprite2DInit writes through uSprite_t and the translator copies 32 bytes
   from the BASE token, so the fields must be at these LP64 offsets. */
SSSVNX_ABI_ASSERT(sizeof(uSprite) == 32, "uSprite must be the 32-byte LP64 descriptor");
SSSVNX_ABI_ASSERT(sizeof(uSprite_t) == 32, "uSprite_t must be the 32-byte LP64 descriptor");
SSSVNX_ABI_ASSERT(offsetof(uSprite_t, SourceImagePointer) == 0, "uSprite source pointer");
SSSVNX_ABI_ASSERT(offsetof(uSprite_t, TlutPointer) == 8, "uSprite tlut pointer");
SSSVNX_ABI_ASSERT(offsetof(uSprite_t, Stride) == 16, "uSprite stride");
SSSVNX_ABI_ASSERT(offsetof(uSprite_t, SubImageWidth) == 18, "uSprite subimage width");
SSSVNX_ABI_ASSERT(offsetof(uSprite_t, SubImageHeight) == 20, "uSprite subimage height");
SSSVNX_ABI_ASSERT(offsetof(uSprite_t, SourceImageType) == 22, "uSprite format");
SSSVNX_ABI_ASSERT(offsetof(uSprite_t, SourceImageBitSize) == 23, "uSprite texel size");
SSSVNX_ABI_ASSERT(offsetof(uSprite_t, SourceImageOffsetS) == 24, "uSprite offset S");
SSSVNX_ABI_ASSERT(offsetof(uSprite_t, SourceImageOffsetT) == 26, "uSprite offset T");
SSSVNX_ABI_ASSERT(sizeof(((Gfx*)0)->words.w0) == 4, "one GBI1 packet word is 32 bits");
SSSVNX_ABI_ASSERT(sizeof(TexRect) == 16, "TexRect must be two 8-byte packets");

/* Dan rig native layout (N64 source layout is 0x54 bytes with 4-byte N64
   pointers; raw ROM bytes can never be cast to this native type). */
SSSVNX_ABI_ASSERT(sizeof(RigKeyframe) == 0xE, "RigKeyframe must be 14 bytes");
SSSVNX_ABI_ASSERT(sizeof(BoneTrack) == 16, "BoneTrack must be 16 bytes on LP64");
SSSVNX_ABI_ASSERT(offsetof(RigAnimation, boneTrack) == 8,
                  "RigAnimation must have an 8-byte alignment gap");
SSSVNX_ABI_ASSERT(offsetof(RigAnimation, boneTrack) + 10 * sizeof(BoneTrack) == 0xA8,
                  "ten native BoneTrack entries require 0xA8 bytes");

/* Runtime-extracted data layouts (sssvnx_assets.c decoders). ObjectData is
   rebuilt field-by-field because N64 pointers are 4 bytes and vary in offset;
   the host LP64 layout below is the contract enforced at compile time. */
SSSVNX_ABI_ASSERT(sizeof(ObjectData) == 0xB8, "ObjectData host size");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, displayList1) == 0x08, "ObjectData.dl1");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, displayList2) == 0x10, "ObjectData.dl2");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, displayList3) == 0x18, "ObjectData.dl3");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, unk10) == 0x20, "ObjectData.unk10");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, unk14) == 0x24, "ObjectData.unk14");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, orientationMode) == 0x25, "ObjectData.orientationMode");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, unk16) == 0x26, "ObjectData.unk16");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, collision) == 0x28, "ObjectData.collision");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, collisionIdx) == 0x30, "ObjectData.collisionIdx");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, pad1E) == 0x32, "ObjectData.pad1E");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, unk20) == 0x34, "ObjectData.unk20");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, unk70) == 0x84, "ObjectData.unk70");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, unk80) == 0x94, "ObjectData.unk80");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, behaviourFlags) == 0x96, "ObjectData.behaviourFlags");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, unk83) == 0x97, "ObjectData.unk83");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, updateCallback) == 0x98, "ObjectData.updateCallback");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, unk88) == 0xA0, "ObjectData.unk88");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, unk8E) == 0xA6, "ObjectData.unk8E");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, unk94) == 0xAC, "ObjectData.unk94");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, pad95) == 0xAD, "ObjectData.pad95");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, shadow) == 0xAE, "ObjectData.shadow");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, shadowAlpha) == 0xB1, "ObjectData.shadowAlpha");
SSSVNX_ABI_ASSERT(offsetof(ObjectData, unk9A) == 0xB2, "ObjectData.unk9A");
SSSVNX_ABI_ASSERT(sizeof(DemoInput) == 6, "DemoInput size");
SSSVNX_ABI_ASSERT(sizeof(struct098) == 8 && offsetof(struct098, id) == 4, "struct098 layout");
SSSVNX_ABI_ASSERT(sizeof(struct099) == 24, "struct099 size");
SSSVNX_ABI_ASSERT(offsetof(struct099, unk0) == 0 && offsetof(struct099, unk4) == 4 &&
                  offsetof(struct099, unk6) == 6 && offsetof(struct099, pad7) == 7 &&
                  offsetof(struct099, unkB) == 11 && offsetof(struct099, unkE) == 14 &&
                  offsetof(struct099, unk10) == 16 && offsetof(struct099, unk12) == 18,
                  "struct099 field offsets");
SSSVNX_ABI_ASSERT(sizeof(struct107) == 14, "struct107 size");

/* Serialized level-data boundary (svle wire layout vs native LevelConfig).
   Only the 0xA0-byte .dat prefix is wire data; runtime fields after it keep
   their native layout. */
SSSVNX_ABI_ASSERT(sizeof(LevelConfig) == 0x148, "LevelConfig must be 0x148 bytes");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, unk0) == 0x00, "unk0 offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, fogMin) == 0x02, "fogMin offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, fogMax) == 0x04, "fogMax offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, fogRed) == 0x06, "fogRed offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, fogGreen) == 0x08, "fogGreen offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, fogBlue) == 0x0A, "fogBlue offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, nearClip) == 0x0C, "nearClip offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, farClip) == 0x0E, "farClip offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, waterTileX) == 0x10, "waterTileX offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, waterTileZ) == 0x12, "waterTileZ offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, waterTileWidth) == 0x14, "waterTileWidth offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, waterTileDepth) == 0x16, "waterTileDepth offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, unk18) == 0x18, "unk18 offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, animalId) == 0x1A, "animalId offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, unk1C) == 0x1C, "unk1C offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, unk1E) == 0x1E, "unk1E offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, segment) == 0x20, "segment offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, waterWaveMode) == 0x22, "waterWaveMode offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, pad24) == 0x24, "pad24 offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, sourceFovY) == 0x40, "sourceFovY offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, primDepthOffset) == 0x42, "primDepthOffset offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, pad44) == 0x44, "pad44 offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, waterMode) == 0x4C, "waterMode offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, startHeading) == 0x4E, "startHeading offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, cameraHeading) == 0x50, "cameraHeading offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, textureBank) == 0x52, "textureBank offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, waterPrimRed) == 0x54, "waterPrimRed offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, cellLightingModes) == 0x5C, "cellLightingModes offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, pad74) == 0x74, "pad74 offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, useDynamicLightDir) == 0x75, "useDynamicLightDir offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, lightDirX) == 0x76, "lightDirX offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, pad79) == 0x79, "pad79 offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, padA0) == 0xA0, "padA0 offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, entranceTeleporter) == 0xC0, "entranceTeleporter offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, exitTeleporter) == 0xC8, "exitTeleporter offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, evoSuitColor) == 0xDA, "evoSuitColor offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, screenWidth) == 0xE6, "screenWidth offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, ready) == 0xE8, "ready offset");
SSSVNX_ABI_ASSERT(offsetof(LevelConfig, fovY) == 0xEC, "fovY offset");
SSSVNX_ABI_ASSERT(sizeof(struct090) == 0x16, "cob wire record size");
SSSVNX_ABI_ASSERT(sizeof(struct091) == 0x10, "can wire record size");
SSSVNX_ABI_ASSERT(sizeof(struct092) == 0x6, "joi wire record size");
SSSVNX_ABI_ASSERT(sizeof(struct097) == 0x1A, "cha wire record size");
SSSVNX_ABI_ASSERT(sizeof(struct074) == 0x14, "cam B wire record size");
SSSVNX_ABI_ASSERT(sizeof(struct105) == 0x8, "cam A wire record size");
SSSVNX_ABI_ASSERT(sizeof(struct063) == 0x8, "map wire record size");
SSSVNX_ABI_ASSERT(sizeof(struct064) == 0xC, "mat wire record size");
SSSVNX_ABI_ASSERT(sizeof(struct116) == 0x8, "type14 wire record size");
SSSVNX_ABI_ASSERT(sizeof(CmdWrapper) == 0xA, "command wire record size");
SSSVNX_ABI_ASSERT(sizeof(Cmd) == 0x8, "command union size");
