/*
 * Focused host harness for the real staged dan.c selection/playback code and
 * the generated typed clip data. The two DMA scratch banks are guarded host
 * arrays; host doubles live only in the tests directory and are never linked
 * into production. This proves the host data path, not a hardware menu run.
 */

#include <cmath>
#include <cstdint>
#include <cstdio>

extern "C" {
void func_803976E0_7A8D90(void);
void func_80397734_7A8DE4(short clip, unsigned char slot);
void func_80397840_7A8EF0(void);

uintptr_t sssvnx_test_rom_start(int clip);
uintptr_t sssvnx_test_rom_end(int clip);
uintptr_t sssvnx_test_ram_start(int clip);
uintptr_t sssvnx_test_ram_end(int clip);
uintptr_t sssvnx_test_ram_dest(int clip);
void *sssvnx_test_clip_anim(int clip);
void *sssvnx_test_clip_sfx(int clip);
void sssvnx_test_set_clip_anim(int clip, void *anim);
void sssvnx_test_install_extreme_anim(int clip);
int sssvnx_test_anim_leading(int clip);
int sssvnx_test_track_count(int clip, int track);
uintptr_t sssvnx_test_track_pointer(int clip, int track);
int32_t sssvnx_test_keyframe_field(int clip, int track, int index, int field);
void sssvnx_test_reset_animation_state(void);
int sssvnx_test_pose_active(int slot, int bone);
float sssvnx_test_pose_target_rot(int slot, int bone, int axis);
float sssvnx_test_pose_target_pos(int slot, int bone, int axis);
float sssvnx_test_pose_duration(int slot, int bone);
float sssvnx_test_pose_elapsed(int slot, int bone);
int sssvnx_test_pose_key_index(int slot, int bone);
int sssvnx_test_slot_clip(int slot);
int sssvnx_test_slot_mask(int slot);
int sssvnx_test_slot_frame(int slot);
int sssvnx_test_slot_sfx_index(int slot);

void sssvnx_test_rig_begin(void);
int sssvnx_test_rig_capacity(void);
int sssvnx_test_rig_emit(int idx, int arg7);
int sssvnx_test_rig_command_count(void);
int sssvnx_test_rig_matrix_push_count(void);
int sssvnx_test_rig_matrix_pop_count(void);
int sssvnx_test_rig_display_list_count(void);
int sssvnx_test_rig_modelview_used(void);

void sssvnx_test_reset_host_state(void);
uint32_t sssvnx_test_dma_calls(void);
uint32_t sssvnx_test_last_dma_dev(void);
uint32_t sssvnx_test_last_dma_bytes(void);
uintptr_t sssvnx_test_last_dma_dest(void);
uint32_t sssvnx_test_inval_calls(void);
uintptr_t sssvnx_test_last_inval_addr(void);
int32_t sssvnx_test_last_inval_bytes(void);
uintptr_t sssvnx_test_bank0_base(void);
uintptr_t sssvnx_test_bank1_base(void);
void sssvnx_test_reset_banks(void);
int sssvnx_test_guards_intact(void);
uint8_t sssvnx_test_bank_byte(int bank, uint32_t offset);
uint8_t sssvnx_test_expected_dma_byte(uint32_t dev_offset, uint32_t index);
}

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

bool Near(float a, float b) {
    const float diff = std::fabs(a - b);
    const float scale = std::fabs(b) > 1.0f ? std::fabs(b) : 1.0f;
    return diff <= 1e-4f * scale + 1e-4f;
}

#define CHECK(cond) Check((cond), #cond)

const int kClipCount = 33;
const uint32_t kBank0Size = 0x1480u;
const uint32_t kBank1Size = 0x840u;

int AnimTrackCount(int clip, int track) {
    return sssvnx_test_track_count(clip, track);
}

int32_t Kf(int clip, int track, int index, int field) {
    return sssvnx_test_keyframe_field(clip, track, index, field);
}

void Select(int clip, int slot) {
    func_80397734_7A8DE4((short)clip, (unsigned char)slot);
}

void VerifyDmaForClip(int clip, int expected_bank) {
    const uintptr_t bank = expected_bank == 0 ? sssvnx_test_bank0_base()
                                              : sssvnx_test_bank1_base();
    const uint32_t dev = (uint32_t)sssvnx_test_rom_start(clip);
    const uint32_t length = (uint32_t)(sssvnx_test_rom_end(clip) -
                                       sssvnx_test_rom_start(clip));
    CHECK(sssvnx_test_last_dma_dev() == dev);
    CHECK(sssvnx_test_last_dma_bytes() == length);
    CHECK(sssvnx_test_last_dma_dest() == sssvnx_test_ram_dest(clip));
    CHECK(sssvnx_test_last_dma_dest() == sssvnx_test_ram_start(clip));
    CHECK(sssvnx_test_last_dma_dest() == bank);
    CHECK(sssvnx_test_inval_calls() >= 1);
    CHECK(sssvnx_test_last_inval_addr() == sssvnx_test_ram_start(clip));
    CHECK(sssvnx_test_last_inval_bytes() ==
          (int32_t)(sssvnx_test_ram_end(clip) - sssvnx_test_ram_start(clip)));
    CHECK(sssvnx_test_guards_intact() != 0);
    CHECK(sssvnx_test_bank_byte(expected_bank, 0) ==
          sssvnx_test_expected_dma_byte(dev, 0));
    CHECK(sssvnx_test_bank_byte(expected_bank, length - 1) ==
          sssvnx_test_expected_dma_byte(dev, length - 1));
}

void VerifyPlaybackMatches(int clip, int slot) {
    const uintptr_t base = sssvnx_test_ram_start(clip);
    (void)base;
    for (int track = 0; track < 10; ++track) {
        const int count = AnimTrackCount(clip, track);
        CHECK(count >= 0);
        const int mask_bit = (sssvnx_test_slot_mask(slot) >> track) & 1;
        const int idx_before = 0;
        (void)idx_before;
        if (count == 0 || mask_bit == 0) {
            continue;
        }
        const int32_t rot_z = Kf(clip, track, 0, 0);
        const int32_t rot_y = Kf(clip, track, 0, 1);
        const int32_t rot_x = Kf(clip, track, 0, 2);
        const int32_t pos_x = Kf(clip, track, 0, 3);
        const int32_t pos_z = Kf(clip, track, 0, 4);
        const int32_t pos_y = Kf(clip, track, 0, 5);
        const int32_t duration = Kf(clip, track, 0, 6);
        CHECK(Near(sssvnx_test_pose_target_rot(slot, track, 0),
                   (float)rot_x * 180.0f / 32768.0f));
        CHECK(Near(sssvnx_test_pose_target_rot(slot, track, 1),
                   -((float)rot_z * 180.0f / 32768.0f)));
        CHECK(Near(sssvnx_test_pose_target_rot(slot, track, 2),
                   -((float)rot_y * 180.0f / 32768.0f)));
        CHECK(Near(sssvnx_test_pose_target_pos(slot, track, 0),
                   (float)pos_x));
        CHECK(Near(sssvnx_test_pose_target_pos(slot, track, 1),
                   -(float)pos_z));
        CHECK(Near(sssvnx_test_pose_target_pos(slot, track, 2),
                   -(float)pos_y));
        CHECK(Near(sssvnx_test_pose_duration(slot, track),
                   (float)duration));
    }
}

void TestTableAndData() {
    const uintptr_t bank0 = sssvnx_test_bank0_base();
    const uintptr_t bank1 = sssvnx_test_bank1_base();
    CHECK(bank0 != bank1);
    uint32_t max0 = 0;
    uint32_t max1 = 0;
    for (int clip = 0; clip < kClipCount; ++clip) {
        const uintptr_t rom_start = sssvnx_test_rom_start(clip);
        const uintptr_t rom_end = sssvnx_test_rom_end(clip);
        const uintptr_t ram_start = sssvnx_test_ram_start(clip);
        const uintptr_t ram_end = sssvnx_test_ram_end(clip);
        const uintptr_t ram_dest = sssvnx_test_ram_dest(clip);
        CHECK(rom_start < rom_end);
        CHECK(ram_dest == ram_start);
        const uint32_t rom_len = (uint32_t)(rom_end - rom_start);
        const uint32_t ram_len = (uint32_t)(ram_end - ram_start);
        CHECK(rom_len == ram_len);
        CHECK(rom_len != 0);
        if (clip <= 22) {
            CHECK(ram_start == bank0);
            CHECK(ram_len <= kBank0Size);
            if (ram_len > max0) {
                max0 = ram_len;
            }
        } else {
            CHECK(ram_start == bank1);
            CHECK(ram_len <= kBank1Size);
            if (ram_len > max1) {
                max1 = ram_len;
            }
        }
        void* anim = sssvnx_test_clip_anim(clip);
        CHECK(anim != nullptr);
        {
            const int leading = sssvnx_test_anim_leading(clip);
            int count_sum = 0;
            for (int track = 0; track < 10; ++track) {
                const int count = AnimTrackCount(clip, track);
                CHECK(count >= 0);
                count_sum += count;
                if (count == 0) {
                    CHECK(sssvnx_test_track_pointer(clip, track) == 0);
                } else {
                    CHECK(sssvnx_test_track_pointer(clip, track) != 0);
                    CHECK(Kf(clip, track, 0, 6) >= 0);
                    CHECK(Kf(clip, track, count - 1, 6) >= 0);
                }
            }
            CHECK(leading == count_sum);
        }
    }
    CHECK(max0 == kBank0Size);
    CHECK(max1 == kBank1Size);

    /* Clips 13 and 21 share the original VRAM rig address 0x803FE52C but are
       distinct ROM-qualified symbols/definitions in different ROM segments. */
    CHECK(sssvnx_test_rom_start(13) != sssvnx_test_rom_start(21));
    CHECK(sssvnx_test_ram_start(13) == sssvnx_test_ram_start(21));
    CHECK(sssvnx_test_clip_anim(13) != sssvnx_test_clip_anim(21));
    {
        bool differs = false;
        for (int track = 0; track < 10 && !differs; ++track) {
            const int c13 = AnimTrackCount(13, track);
            const int c21 = AnimTrackCount(21, track);
            if (c13 != c21) {
                differs = true;
                break;
            }
            for (int idx = 0; idx < c13 && !differs; ++idx) {
                for (int field = 0; field < 7; ++field) {
                    if (Kf(13, track, idx, field) != Kf(21, track, idx, field)) {
                        differs = true;
                        break;
                    }
                }
            }
        }
        CHECK(differs);
    }
    CHECK(sssvnx_test_clip_sfx(0) != nullptr);
}

void TestSelection() {
    /* Exact call from overlay2_7A0DA0.c line 551: func_80397734_7A8DE4(10, 0). */
    sssvnx_test_reset_animation_state();
    sssvnx_test_reset_host_state();
    sssvnx_test_reset_banks();
    Select(10, 0);
    CHECK(sssvnx_test_slot_clip(0) == 10);
    CHECK(sssvnx_test_slot_mask(0) == 0x3FF);
    CHECK(sssvnx_test_slot_frame(0) == 0);
    CHECK(sssvnx_test_slot_sfx_index(0) == 0);
    CHECK(sssvnx_test_slot_clip(1) == 0);
    CHECK(sssvnx_test_slot_clip(2) == 0);
    CHECK(sssvnx_test_dma_calls() == 1);
    VerifyDmaForClip(10, 0);
    for (int bone = 0; bone < 10; ++bone) {
        CHECK(sssvnx_test_pose_key_index(0, bone) == 0);
        CHECK(Near(sssvnx_test_pose_duration(0, bone), 0.0f));
        CHECK(Near(sssvnx_test_pose_elapsed(0, bone), 0.0f));
    }

    /* Slot offsets from D_803B6B24_7C81D4: 0, 23 and 10. */
    sssvnx_test_reset_animation_state();
    sssvnx_test_reset_host_state();
    sssvnx_test_reset_banks();
    Select(10, 0);
    CHECK(sssvnx_test_slot_clip(0) == 10);
    VerifyDmaForClip(10, 0);
    sssvnx_test_reset_host_state();
    Select(0, 1);
    CHECK(sssvnx_test_slot_clip(1) == 23);
    VerifyDmaForClip(23, 1);
    sssvnx_test_reset_host_state();
    Select(0, 2);
    CHECK(sssvnx_test_slot_clip(2) == 10);
    VerifyDmaForClip(10, 0);
    CHECK(sssvnx_test_slot_clip(0) == 10);
    CHECK(sssvnx_test_slot_clip(1) == 23);

    /* Bank 0: longest (clip 0, 0x1480) then short (clip 1, 0x410). */
    sssvnx_test_reset_animation_state();
    sssvnx_test_reset_host_state();
    sssvnx_test_reset_banks();
    Select(0, 0);
    CHECK(sssvnx_test_last_dma_bytes() == kBank0Size);
    VerifyDmaForClip(0, 0);
    {
        const uint32_t dev0 = (uint32_t)sssvnx_test_rom_start(0);
        const uint8_t tail0 = sssvnx_test_bank_byte(0, 0x1000);
        CHECK(tail0 == sssvnx_test_expected_dma_byte(dev0, 0x1000));
        sssvnx_test_reset_host_state();
        Select(1, 0);
        CHECK(sssvnx_test_last_dma_bytes() == 0x410u);
        VerifyDmaForClip(1, 0);
        const uint32_t dev1 = (uint32_t)sssvnx_test_rom_start(1);
        CHECK(sssvnx_test_bank_byte(0, 0) ==
              sssvnx_test_expected_dma_byte(dev1, 0));
        CHECK(sssvnx_test_bank_byte(0, 0x1000) ==
              sssvnx_test_expected_dma_byte(dev0, 0x1000));
        CHECK(sssvnx_test_guards_intact() != 0);
    }

    /* Bank 1: longest (clip 28, 0x840) then short (clip 23, 0x100). */
    sssvnx_test_reset_animation_state();
    sssvnx_test_reset_host_state();
    sssvnx_test_reset_banks();
    Select(28, 0);
    CHECK(sssvnx_test_last_dma_bytes() == kBank1Size);
    VerifyDmaForClip(28, 1);
    {
        const uint32_t dev28 = (uint32_t)sssvnx_test_rom_start(28);
        const uint8_t tail28 = sssvnx_test_bank_byte(1, 0x700);
        CHECK(tail28 == sssvnx_test_expected_dma_byte(dev28, 0x700));
        sssvnx_test_reset_host_state();
        Select(23, 0);
        CHECK(sssvnx_test_last_dma_bytes() == 0x100u);
        VerifyDmaForClip(23, 1);
        const uint32_t dev23 = (uint32_t)sssvnx_test_rom_start(23);
        CHECK(sssvnx_test_bank_byte(1, 0) ==
              sssvnx_test_expected_dma_byte(dev23, 0));
        CHECK(sssvnx_test_bank_byte(1, 0x700) ==
              sssvnx_test_expected_dma_byte(dev28, 0x700));
        CHECK(sssvnx_test_guards_intact() != 0);
    }

    /* Repeated loads. */
    sssvnx_test_reset_animation_state();
    sssvnx_test_reset_host_state();
    sssvnx_test_reset_banks();
    Select(13, 0);
    VerifyDmaForClip(13, 0);
    CHECK(sssvnx_test_dma_calls() == 1);
    Select(13, 0);
    VerifyDmaForClip(13, 0);
    CHECK(sssvnx_test_dma_calls() == 2);
    CHECK(sssvnx_test_slot_clip(0) == 13);
    CHECK(sssvnx_test_slot_frame(0) == 0);

    /* Both bank-0 clips 13 and 21 keep distinct table entries and anim data. */
    sssvnx_test_reset_animation_state();
    sssvnx_test_reset_host_state();
    sssvnx_test_reset_banks();
    Select(13, 0);
    VerifyDmaForClip(13, 0);
    const uint32_t dev13 = sssvnx_test_last_dma_dev();
    sssvnx_test_reset_host_state();
    Select(21, 0);
    VerifyDmaForClip(21, 0);
    const uint32_t dev21 = sssvnx_test_last_dma_dev();
    CHECK(dev13 != dev21);
    CHECK(sssvnx_test_slot_clip(0) == 21);
}

void TestPlayback() {
    sssvnx_test_reset_animation_state();
    sssvnx_test_reset_host_state();
    sssvnx_test_reset_banks();
    Select(10, 0);
    func_80397840_7A8EF0();
    CHECK(sssvnx_test_slot_frame(0) == 1);
    VerifyPlaybackMatches(10, 0);
    for (int track = 0; track < 10; ++track) {
        const int count = AnimTrackCount(10, track);
        if (count > 0) {
            CHECK(sssvnx_test_pose_key_index(0, track) == 1);
        } else {
            CHECK(((sssvnx_test_slot_mask(0) >> track) & 1) == 0);
        }
    }
    /* Advance through the whole clip; every key index stays in range and the
       active mask eventually clears all tracks. */
    const int max_count = 10000;
    for (int step = 0; step < max_count; ++step) {
        func_80397840_7A8EF0();
        for (int track = 0; track < 10; ++track) {
            const int count = AnimTrackCount(10, track);
            const int idx = sssvnx_test_pose_key_index(0, track);
            CHECK(idx >= 0 && idx <= count);
        }
        if (sssvnx_test_slot_mask(0) == 0) {
            break;
        }
    }
    CHECK(sssvnx_test_slot_mask(0) == 0);

    /* Clip 9 track 8 is a NULL count-0 track; playback clears its mask bit
       without dereferencing, while real tracks still apply keyframes. */
    sssvnx_test_reset_animation_state();
    sssvnx_test_reset_host_state();
    sssvnx_test_reset_banks();
    Select(9, 0);
    func_80397840_7A8EF0();
    CHECK(AnimTrackCount(9, 8) == 0);
    CHECK(sssvnx_test_track_pointer(9, 8) == 0);
    CHECK(((sssvnx_test_slot_mask(0) >> 8) & 1) == 0);
    VerifyPlaybackMatches(9, 0);

    /* Clips 13 and 21 each playback from their own generated animation. */
    sssvnx_test_reset_animation_state();
    sssvnx_test_reset_host_state();
    sssvnx_test_reset_banks();
    Select(13, 0);
    func_80397840_7A8EF0();
    VerifyPlaybackMatches(13, 0);
    sssvnx_test_reset_animation_state();
    sssvnx_test_reset_host_state();
    sssvnx_test_reset_banks();
    Select(21, 0);
    func_80397840_7A8EF0();
    VerifyPlaybackMatches(21, 0);

    /* Synthetic signed extremes and negative leading field: fixed 10-track
       playback must apply bone 0 and clear nine NULL count-0 tracks. */
    sssvnx_test_reset_animation_state();
    sssvnx_test_reset_host_state();
    sssvnx_test_reset_banks();
    void* saved_anim = sssvnx_test_clip_anim(0);
    sssvnx_test_install_extreme_anim(0);
    CHECK(sssvnx_test_anim_leading(0) == -2);
    Select(0, 0);
    func_80397840_7A8EF0();
    CHECK(AnimTrackCount(0, 0) == 1);
    CHECK(Kf(0, 0, 0, 0) == -32768);
    CHECK(Kf(0, 0, 0, 1) == 32767);
    CHECK(Kf(0, 0, 0, 2) == 16384);
    CHECK(Kf(0, 0, 0, 3) == -32768);
    CHECK(Kf(0, 0, 0, 4) == 32767);
    CHECK(Kf(0, 0, 0, 5) == -1);
    CHECK(Kf(0, 0, 0, 6) == 65535);
    CHECK(Near(sssvnx_test_pose_target_rot(0, 0, 0), 90.0f));
    CHECK(Near(sssvnx_test_pose_target_rot(0, 0, 1), 180.0f));
    CHECK(Near(sssvnx_test_pose_target_rot(0, 0, 2),
               -((float)32767 * 180.0f / 32768.0f)));
    CHECK(Near(sssvnx_test_pose_target_pos(0, 0, 0), -32768.0f));
    CHECK(Near(sssvnx_test_pose_target_pos(0, 0, 1), -32767.0f));
    CHECK(Near(sssvnx_test_pose_target_pos(0, 0, 2), 1.0f));
    CHECK(Near(sssvnx_test_pose_duration(0, 0), 65535.0f));
    for (int track = 1; track < 10; ++track) {
        CHECK(AnimTrackCount(0, track) == 0);
        CHECK(((sssvnx_test_slot_mask(0) >> track) & 1) == 0);
    }
    sssvnx_test_set_clip_anim(0, saved_anim);
    CHECK(sssvnx_test_clip_anim(0) == saved_anim);
}

void TestRigModelviewBalance() {
    struct RigCase {
        int idx;
        int pose_bank;
        int pushes;
        int pops;
        int display_lists;
        const char* label;
    };
    const RigCase cases[] = {
        { 4, 2, 4, 4, 3, "variant-4 DMA rig balance" },
        { 1, 0, 6, 6, 10, "rig variant 1 balance" },
        { 3, 1, 6, 6, 10, "rig variant 3 balance with color block" },
        { 0, 0, 6, 6, 10, "rig variant 0 balance" },
        { 4, 1, 7, 7, 10, "variant-4 DMA rig with non-DMA pose balance" },
    };
    const int capacity = sssvnx_test_rig_capacity();
    CHECK(capacity >= 256);
    for (int i = 0; i < (int)(sizeof(cases) / sizeof(cases[0])); ++i) {
        const RigCase& c = cases[i];
        sssvnx_test_rig_begin();
        const int emitted = sssvnx_test_rig_emit(c.idx, c.pose_bank);
        CHECK(emitted > 0 && emitted < capacity);
        CHECK(sssvnx_test_rig_matrix_push_count() == c.pushes);
        CHECK(sssvnx_test_rig_matrix_pop_count() == c.pops);
        CHECK(sssvnx_test_rig_display_list_count() == c.display_lists);
        CHECK(sssvnx_test_rig_matrix_push_count() ==
              sssvnx_test_rig_matrix_pop_count());
        CHECK(sssvnx_test_rig_modelview_used() <= 64);
        if (sssvnx_test_rig_matrix_push_count() !=
            sssvnx_test_rig_matrix_pop_count()) {
            std::printf("DETAIL %s pushes=%d pops=%d\n", c.label,
                        sssvnx_test_rig_matrix_push_count(),
                        sssvnx_test_rig_matrix_pop_count());
        }
    }
    /* Asymmetric multi-rig frame sequence: two consecutive calls must each
       return to the entry depth (4+4 then 6+6 pushes/pops). */
    sssvnx_test_rig_begin();
    CHECK(sssvnx_test_rig_emit(4, 2) > 0);
    const int first_pushes = sssvnx_test_rig_matrix_push_count();
    const int first_pops = sssvnx_test_rig_matrix_pop_count();
    CHECK(first_pushes == 4);
    CHECK(first_pops == 4);
    sssvnx_test_rig_begin();
    CHECK(sssvnx_test_rig_emit(1, 0) > 0);
    CHECK(sssvnx_test_rig_matrix_push_count() == 6);
    CHECK(sssvnx_test_rig_matrix_pop_count() == 6);
}

}  // namespace

int main() {
    TestTableAndData();
    TestSelection();
    TestPlayback();
    TestRigModelviewBalance();
    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
