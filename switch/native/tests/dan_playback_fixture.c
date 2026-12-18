/*
 * Host-only wrapper that compiles the real game dan.c unchanged (via the
 * staged copy) and exposes read-only accessors for its static state. The
 * RAM bank symbols are mapped by the generated host shim header to two
 * guarded host arrays defined in dan_host_doubles.c. Never part of production.
 */

#include <string.h>
#include <ultra64.h>
#include "common.h"
#include "dan_host_banks.h"
#include "dan.c"

static RigKeyframe sssvnx_test_extreme_kf[] = {
    { -32768, 32767, 16384, -32768, 32767, -1, 0xFFFFU },
};

/* Leading field is intentionally negative and not a track count: playback
   must still visit all ten fixed bone slots and clear null count-0 slots. */
static RigAnimation sssvnx_test_extreme_anim = {
    -2,
    sssvnx_test_extreme_kf, 1,
    0, 0,
    0, 0,
    0, 0,
    0, 0,
    0, 0,
    0, 0,
    0, 0,
    0, 0,
    0, 0,
    0, 0,
};

uintptr_t sssvnx_test_rom_start(int clip) {
    return (uintptr_t)D_803B6890_7C7F40[clip].romStart;
}

uintptr_t sssvnx_test_rom_end(int clip) {
    return (uintptr_t)D_803B6890_7C7F40[clip].romEnd;
}

uintptr_t sssvnx_test_ram_start(int clip) {
    return (uintptr_t)D_803B6890_7C7F40[clip].ramStart;
}

uintptr_t sssvnx_test_ram_end(int clip) {
    return (uintptr_t)D_803B6890_7C7F40[clip].ramEnd;
}

uintptr_t sssvnx_test_ram_dest(int clip) {
    return (uintptr_t)D_803B6890_7C7F40[clip].ramDest;
}

void *sssvnx_test_clip_anim(int clip) {
    return (void *)D_803B7000_7C86B0[clip].anim;
}

void *sssvnx_test_clip_sfx(int clip) {
    return (void *)D_803B7000_7C86B0[clip].sfx;
}

void sssvnx_test_set_clip_anim(int clip, void *anim) {
    D_803B7000_7C86B0[clip].anim = (RigAnimation *)anim;
}

void sssvnx_test_install_extreme_anim(int clip) {
    D_803B7000_7C86B0[clip].anim = &sssvnx_test_extreme_anim;
}

int sssvnx_test_anim_leading(int clip) {
    RigAnimation *anim = D_803B7000_7C86B0[clip].anim;
    return anim == NULL ? 0 : (int)anim->trackCount;
}

int sssvnx_test_track_count(int clip, int track) {
    RigAnimation *anim = D_803B7000_7C86B0[clip].anim;
    if (anim == NULL || track < 0 || track >= 10) {
        return -9999;
    }
    return (int)anim->boneTrack[track].keyframeCount;
}

uintptr_t sssvnx_test_track_pointer(int clip, int track) {
    RigAnimation *anim = D_803B7000_7C86B0[clip].anim;
    if (anim == NULL || track < 0 || track >= 10) {
        return 0;
    }
    return (uintptr_t)anim->boneTrack[track].keyframes;
}

int32_t sssvnx_test_keyframe_field(int clip, int track, int index, int field) {
    RigAnimation *anim = D_803B7000_7C86B0[clip].anim;
    if (anim == NULL || track < 0 || track >= 10 || field < 0 || field > 6) {
        return -999999;
    }
    if (index < 0 || index >= (int)anim->boneTrack[track].keyframeCount ||
        anim->boneTrack[track].keyframes == NULL) {
        return -999999;
    }
    {
        const RigKeyframe *kf = &anim->boneTrack[track].keyframes[index];
        switch (field) {
            case 0: return kf->rotZ;
            case 1: return kf->rotY;
            case 2: return kf->rotX;
            case 3: return kf->posX;
            case 4: return kf->posZ;
            case 5: return kf->posY;
            case 6: return kf->duration;
            default: return -999999;
        }
    }
}

void sssvnx_test_reset_animation_state(void) {
    int i;
    int j;
    int k;
    for (i = 0; i < 3; ++i) {
        for (j = 0; j < 10; ++j) {
            for (k = 0; k < 3; ++k) {
                gRigPoseStates[i][j].current.rot[k] = 0.0f;
                gRigPoseStates[i][j].current.pos[k] = 0.0f;
                gRigPoseStates[i][j].previous.rot[k] = 0.0f;
                gRigPoseStates[i][j].previous.pos[k] = 0.0f;
                gRigPoseStates[i][j].target.rot[k] = 0.0f;
                gRigPoseStates[i][j].target.pos[k] = 0.0f;
            }
            gRigPoseStates[i][j].elapsed = 0.0f;
            gRigPoseStates[i][j].duration = 0.0f;
            gRigPoseStates[i][j].active = 0;
            gRigPoseStates[i][j].unused = 0;
            D_803F70F8[i][j] = 0;
        }
        D_803F7134[i] = 0;
        D_803F713C[i] = 0;
        D_803F7144[i] = 0;
        D_803F714C[i] = 0;
    }
}

int sssvnx_test_pose_active(int slot, int bone) {
    return (int)gRigPoseStates[slot][bone].active;
}

float sssvnx_test_pose_target_rot(int slot, int bone, int axis) {
    return gRigPoseStates[slot][bone].target.rot[axis];
}

float sssvnx_test_pose_target_pos(int slot, int bone, int axis) {
    return gRigPoseStates[slot][bone].target.pos[axis];
}

float sssvnx_test_pose_duration(int slot, int bone) {
    return gRigPoseStates[slot][bone].duration;
}

float sssvnx_test_pose_elapsed(int slot, int bone) {
    return gRigPoseStates[slot][bone].elapsed;
}

int sssvnx_test_pose_key_index(int slot, int bone) {
    return (int)D_803F70F8[slot][bone];
}

int sssvnx_test_slot_clip(int slot) {
    return (int)D_803F7134[slot];
}

int sssvnx_test_slot_mask(int slot) {
    return (int)D_803F713C[slot];
}

int sssvnx_test_slot_frame(int slot) {
    return (int)D_803F714C[slot];
}

int sssvnx_test_slot_sfx_index(int slot) {
    return (int)D_803F7144[slot];
}

/* Synthetic display-list capture for render_rig_instance_xlu() stack balance. */
#define SSSVNX_TEST_RIG_DL_CAPACITY 1024u
static DisplayList sssvnx_rig_context;
static Gfx sssvnx_rig_dl[SSSVNX_TEST_RIG_DL_CAPACITY];
static Gfx *sssvnx_rig_begin;
static Gfx *sssvnx_rig_end;

int sssvnx_test_rig_capacity(void) {
    return (int)SSSVNX_TEST_RIG_DL_CAPACITY;
}

void sssvnx_test_rig_begin(void) {
    int bank;
    int bone;
    int axis;
    memset(&sssvnx_rig_context, 0, sizeof(sssvnx_rig_context));
    memset(sssvnx_rig_dl, 0, sizeof(sssvnx_rig_dl));
    gDisplayListContext = &sssvnx_rig_context;
    for (bank = 0; bank < 3; ++bank) {
        for (bone = 0; bone < 10; ++bone) {
            for (axis = 0; axis < 3; ++axis) {
                const float rot = (float)(100 * bank + 10 * bone + axis + 1) * 0.5f;
                const float pos = (float)(100 * bank + 10 * bone + axis + 1) * 300.0f;
                gRigPoseStates[bank][bone].current.rot[axis] = rot;
                gRigPoseStates[bank][bone].previous.rot[axis] = rot - 1.0f;
                gRigPoseStates[bank][bone].target.rot[axis] = rot + 2.0f;
                gRigPoseStates[bank][bone].current.pos[axis] = pos;
                gRigPoseStates[bank][bone].previous.pos[axis] = pos - 3.0f;
                gRigPoseStates[bank][bone].target.pos[axis] = pos + 4.0f;
            }
        }
    }
    sssvnx_rig_begin = sssvnx_rig_dl;
    sssvnx_rig_end = sssvnx_rig_dl;
    gXluDL = sssvnx_rig_dl;
}

int sssvnx_test_rig_emit(int idx, int arg7) {
    sssvnx_rig_begin = gXluDL;
    render_rig_instance_xlu(123456, -234567, 345678, 15, -25, 0x1800,
                            (u8)idx, (u8)arg7);
    sssvnx_rig_end = gXluDL;
    return (int)(sssvnx_rig_end - sssvnx_rig_begin);
}

int sssvnx_test_rig_command_count(void) {
    return (int)(sssvnx_rig_end - sssvnx_rig_begin);
}

int sssvnx_test_rig_matrix_push_count(void) {
    int count = 0;
    Gfx *cmd;
    for (cmd = sssvnx_rig_begin; cmd < sssvnx_rig_end; ++cmd) {
        const unsigned int opcode = (cmd->words.w0 >> 24) & 0xFFu;
        const unsigned int attr = (cmd->words.w0 >> 16) & 0xFFu;
        if (opcode == G_MTX && (attr & G_MTX_PUSH) != 0u) {
            ++count;
        }
    }
    return count;
}

int sssvnx_test_rig_matrix_pop_count(void) {
    int count = 0;
    Gfx *cmd;
    for (cmd = sssvnx_rig_begin; cmd < sssvnx_rig_end; ++cmd) {
        const unsigned int opcode = (cmd->words.w0 >> 24) & 0xFFu;
        if (opcode == ((unsigned int)G_POPMTX & 0xFFu)) {
            ++count;
        }
    }
    return count;
}

int sssvnx_test_rig_display_list_count(void) {
    int count = 0;
    Gfx *cmd;
    for (cmd = sssvnx_rig_begin; cmd < sssvnx_rig_end; ++cmd) {
        const unsigned int opcode = (cmd->words.w0 >> 24) & 0xFFu;
        if (opcode == G_DL) {
            ++count;
        }
    }
    return count;
}

int sssvnx_test_rig_modelview_used(void) {
    return (int)sssvnx_rig_context.usedModelViewMtxs;
}
