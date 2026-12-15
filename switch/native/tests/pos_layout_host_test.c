/*
 * ROM-free host regression for the fixed-point Pos layout.
 *
 * The pinned mkst/sssv source assumes the N64 big-endian layout where Pos.h
 * aliases the high 16 bits of Pos.w. On the little-endian native target the
 * staging transform overlays Pos.w with an anonymous struct containing
 * u16 fraction followed by s16 h. This test includes the actual staged
 * structs.h and the real staged/pinned spawn_animal, spawn_object,
 * register_entity_collision, update_entity_collision_grid and
 * remove_collision_list bodies. Only unrelated game services (terrain, random,
 * allocation, effect callbacks and libc wrappers) are doubled.
 *
 * build_pos_layout_host_test.py generates consumer.inc from the freshly
 * staged source tree; no ROM bytes or generated assets are needed.
 */

#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include "ultratypes.h"

typedef struct { u64 words[2]; } Vtx, Hilite, Light;
typedef struct { u64 words[8]; } Mtx;
typedef u64 Gfx, Ambient;
typedef struct { u64 words[15]; } Lights7;
typedef struct { u64 words[5]; } uSprite;
typedef struct { u64 words[4]; } LookAt;

#include "structs.h"

#define MIN(a,b) ((a)<(b)?(a):(b))

struct050 gAnimalState;
Objects D_801E9EB8;
s16 gCameraId;

static unsigned g_alloc_index;

static u8 *memset_bytes(u8 *p, u8 v, u32 n) {
    return (u8 *)memset(p, v, (size_t)n);
}

static void bzero_sssv(u8 *p, u32 n) {
    memset(p, 0, (size_t)n);
}

static s32 advance_random_seed_16_steps(void) {
    return 1;
}

static s32 sample_ground_height_at_xz(s16 x, s16 z) {
    (void)x;
    (void)z;
    return 0;
}

static s32 func_80310F58_722608(s16 x, s16 z) {
    (void)x;
    (void)z;
    return 0x40000000;
}

static void func_802B2EA8_6C4558(void) {
}

static s32 load_dynamic_tail(s16 id) {
    (void)id;
    return 0;
}

static void func_802C9BA4_6DB254(Entity *o) {
    (void)o;
}

static void func_803284C4_739B74(void) {
}

static Entity *func_802C9488_6DAB38(void) {
    Entity *obj = &D_801E9EB8.objects[g_alloc_index];
    g_alloc_index = (g_alloc_index + 1u) % 32u;
    obj->unk26C = 0;
    return obj;
}

static void update_entity_collision_spheres(Entity *o) {
    (void)o;
}

#include "consumer.inc"

_Static_assert(sizeof(Pos) == 4, "Pos must remain 4 bytes");
_Static_assert(_Alignof(Pos) == 4, "Pos must have 4-byte alignment");
_Static_assert(sizeof(Position) == 12, "Position must remain 12 bytes");
_Static_assert(offsetof(Pos, w) == 0, "Pos.w must start at offset 0");
_Static_assert(offsetof(Animal, position) == offsetof(Entity, position),
               "Animal/Entity position offsets must match");
_Static_assert(offsetof(Animal, newPosition) == offsetof(Entity, newPosition),
               "Animal/Entity newPosition offsets must match");
_Static_assert(offsetof(Animal, xVelocity) == offsetof(Entity, xVelocity),
               "Animal/Entity xVelocity offsets must match");
_Static_assert(offsetof(Animal, collisionGridCells) ==
                   offsetof(Entity, collisionGridCells),
               "Animal/Entity collision grid offsets must match");

int main(void) {
    int checks = 0;
    int failures = 0;
    Pos p;
    ObjectData defs[247];
#ifdef POS_LAYOUT_ASAN
    const char *mode = "asan";
#else
    const char *mode = "canary";
#endif

#define CHECK(condition, what)            \
    do {                                  \
        ++checks;                         \
        if (!(condition)) {               \
            ++failures;                   \
            printf("FAIL: %s\n", what);   \
        }                                 \
    } while (0)

    memset(&p, 0, sizeof(p));
    memset(&defs, 0, sizeof(defs));
    memset(&gAnimalState, 0, sizeof(gAnimalState));
    memset(&D_801E9EB8, 0, sizeof(D_801E9EB8));
    gCameraId = 0;

    printf("layout sizeof(Pos)=%zu align=%zu sizeof(Position)=%zu "
           "w_offset=%zu h_offset=%zu\n",
           sizeof(Pos), (size_t)_Alignof(Pos), sizeof(Position),
           offsetof(Pos, w), offsetof(Pos, h));
    CHECK(sizeof(Pos) == 4, "Pos size is 4");
    CHECK(_Alignof(Pos) == 4, "Pos alignment is 4");
    CHECK(offsetof(Pos, w) == 0, "Pos.w is at offset 0");
    CHECK(offsetof(Pos, h) == 2, "Pos.h is at the high half (offset 2)");
    CHECK(sizeof(Position) == 12, "Position size is 12");

    p.w = (s32)0x12345678;
    printf("w=0x12345678 -> h=0x%04x (expected 0x1234)\n",
           (unsigned)(u16)p.h);
    CHECK((u16)p.h == 0x1234u, "w=0x12345678 reads h=0x1234");
    p.h = -2;
    printf("h=-2 -> w=0x%08x (expected 0xfffe5678)\n", (unsigned)p.w);
    CHECK((u32)p.w == 0xFFFE5678u, "writing h=-2 yields w=0xfffe5678");
    p.w = -98304;
    CHECK(p.h == -2, "w=-98304 reads h=-2");

    {
        s16 *hp = &p.h;
        s32 *wp = &p.w;
        *wp = (s32)0x12345678;
        CHECK(*hp == 0x1234, "pointer to h sees high half of w");
        *hp = -2;
        CHECK((u32)*wp == 0xFFFE5678u, "pointer to h writes high half of w");
    }

    p.w = (s32)0x0005FFFF;
    p.w += 1;
    CHECK((u32)p.w == 0x00060000u, "fractional carry increments the word");
    CHECK(p.h == 6, "fractional carry increments the high half");
    p.w = (s32)0xFFFBFFFF;
    p.w += 1;
    CHECK((u32)p.w == 0xFFFC0000u, "negative fractional carry increments word");
    CHECK(p.h == -4, "negative fractional carry increments signed high half");

    {
        unsigned reads = 0;
        unsigned writes = 0;
        int i;
        for (i = -32768; i <= 32767; ++i) {
            const u32 high = ((u32)(u16)i) << 16;
            const u16 low = (u16)((u32)(u16)i ^ 0x5A5Au);
            p.w = (s32)(high | low);
            reads += p.h != i;
            p.w = (s32)((high ^ 0xFFFF0000u) | low);
            p.h = (s16)i;
            writes += (u32)p.w != (high | low);
        }
        printf("cases=65536 read_mismatch=%u write_mismatch=%u\n",
               reads, writes);
        CHECK(reads == 0u, "all signed h reads match the high word half");
        CHECK(writes == 0u, "all signed h writes update the high word half");
    }

    D_801E9EB8.unk0 = defs;
    D_801E9EB8.total = 247;
    gAnimalState.unk0[1].objectType = OB_TYPE_ANIMAL_OFFSET + 1;
    gAnimalState.unk0[1].maxHealth = 100;

    {
        const s16 x = 1536;
        const s16 z = 2560;
        const s16 y = 384;
        Animal2 *animal2 = spawn_animal(x, z, y, 0, 50, 1, 0);
        Animal *a = animal2->animal;
        Entity *o;
        printf("animal x,z,y=(%d,%d,%d) w=(0x%08x,0x%08x,0x%08x) "
               "cell=%d\n",
               a->position.xPos.h, a->position.zPos.h,
               a->position.yPos.h, (unsigned)a->position.xPos.w,
               (unsigned)a->position.zPos.w, (unsigned)a->position.yPos.w,
               a->collisionGridCells[0]);
        CHECK(a->position.xPos.h == x, "animal x high half is 1536");
        CHECK(a->position.zPos.h == z, "animal z high half is 2560");
        CHECK(a->position.yPos.h == y, "animal y high half is 384");
        CHECK((u32)a->position.xPos.w == 0x06000000u,
              "animal x word is 0x06000000");
        CHECK((u32)a->position.zPos.w == 0x0A000000u,
              "animal z word is 0x0A000000");
        CHECK((u32)a->position.yPos.w == 0x01800000u,
              "animal y word is 0x01800000");
        CHECK(a->collisionGridCells[0] == 11,
              "animal primary collision cell is 11");
        CHECK(a->collisionGridCells[1] == 0x7FFF &&
                  a->collisionGridCells[2] == 0x7FFF &&
                  a->collisionGridCells[3] == 0x7FFF,
              "animal remaining collision cells are empty");
        CHECK(gCollisionGridHeads[11].next == &a->collisionGridNodes[0] &&
                  a->collisionGridNodes[0].animal == a,
              "animal is linked into collision grid head 11");
        CHECK((u32)a->xVelocity.w == 0u &&
                  (u32)a->zVelocity.w == 0u &&
                  (u32)a->yVelocity.w == 0xFFFFFFFFu,
              "animal velocity words are x=0,z=0,y=-1");
        CHECK(a->yVelocity.h == -1,
              "animal y velocity high half is -1");

        o = spawn_object(1, x, z, y, 0, 0, 0, 0, 0, 2048);
        printf("object x.h=%d x.w=0x%08x new.x.w=0x%08x cell=%d\n",
               o->position.xPos.h, (unsigned)o->position.xPos.w,
               (unsigned)o->newPosition.xPos.w, o->collisionGridCells[0]);
        CHECK(o->position.xPos.h == x, "object x high half is 1536");
        CHECK(o->position.zPos.h == z, "object z high half is 2560");
        CHECK(o->position.yPos.h == y, "object y high half is 384");
        CHECK((u32)o->position.xPos.w == 0x06000000u,
              "object current x word is 0x06000000");
        CHECK((u32)o->newPosition.xPos.w == 0x06000000u,
              "object new x word is 0x06000000");
        CHECK((u32)o->position.xPos.w == (u32)o->newPosition.xPos.w,
              "object current and new x words match");
        CHECK((u32)o->position.zPos.w == 0x0A000000u &&
                  (u32)o->newPosition.zPos.w == 0x0A000000u,
              "object current and new z words are 0x0A000000");
        CHECK((u32)o->position.yPos.w == 0x01800000u &&
                  (u32)o->newPosition.yPos.w == 0x01800000u,
              "object current and new y words are 0x01800000");
        CHECK(o->collisionGridCells[0] == 11,
              "object primary collision cell is 11");
        CHECK(o->collisionGridCells[1] == 0x7FFF &&
                  o->collisionGridCells[2] == 0x7FFF &&
                  o->collisionGridCells[3] == 0x7FFF,
              "object remaining collision cells are empty");
        CHECK(gCollisionGridHeads[11].next == &o->collisionGridNodes[0] &&
                  o->collisionGridNodes[0].animal == (Animal *)o &&
                  o->collisionGridNodes[0].next == &a->collisionGridNodes[0],
              "object is linked ahead of the animal in grid cell 11");

        /* Fractional update within the same cell must preserve the fraction
           and the grid membership while reading the high half for the cell. */
        o->position.xPos.w = (s32)0x06018000;
        CHECK(o->position.xPos.h == 1537,
              "fractional x word reads high half 1537");
        update_entity_collision_grid(o);
        CHECK((u32)o->position.xPos.w == 0x06018000u,
              "fractional x word is preserved by grid update");
        CHECK(o->collisionGridCells[0] == 11,
              "fractional x stays in primary cell 11");
        CHECK(o->collisionGridNodes[0].animal == (Animal *)o,
              "fractional x keeps grid node linkage");

        /* Writing only h must preserve the low fractional half of w. */
        o->position.xPos.w = (s32)0xFFFB5678;
        CHECK(o->position.xPos.h == -5 &&
                  (u32)o->position.xPos.w == 0xFFFB5678u,
              "negative word reads high half and keeps fraction");
        o->position.xPos.h = -2;
        CHECK((u32)o->position.xPos.w == 0xFFFE5678u,
              "h write preserves low fraction 0x5678");

        /* Move to cell 4 (x=4096,z=0) and verify the real grid update removes
           the old cell membership and links the new cells [4,3]. */
        o->position.xPos.w = (s32)(4096 << 16);
        o->position.zPos.w = 0;
        update_entity_collision_grid(o);
        CHECK(o->collisionGridCells[0] == 4 &&
                  o->collisionGridCells[1] == 3 &&
                  o->collisionGridCells[2] == 0x7FFF &&
                  o->collisionGridCells[3] == 0x7FFF,
              "grid update moves object to cells [4,3]");
        CHECK(gCollisionGridHeads[11].next == &a->collisionGridNodes[0] &&
                  gCollisionGridHeads[4].next == &o->collisionGridNodes[0],
              "old grid node removed and new node linked");

        /* Boundary cell 39 (gridX=4, gridZ=7) produces [39,38,34,33]. */
        o->position.xPos.w = (s32)(4096 << 16);
        o->position.zPos.w = (s32)(7168 << 16);
        update_entity_collision_grid(o);
        CHECK(o->collisionGridCells[0] == 39 &&
                  o->collisionGridCells[1] == 38 &&
                  o->collisionGridCells[2] == 34 &&
                  o->collisionGridCells[3] == 33,
              "boundary grid cell 39 expands to [39,38,34,33]");
    }

    {
        const s16 x = -1536;
        const s16 z = -2560;
        const s16 y = -384;
        Animal *a = spawn_animal(-1536, -2560, 384, 0, 50, 1, 0)->animal;
        Entity *o = spawn_object(1, x, z, y,
                                 0x00018000, (s32)0xFFFE8000,
                                 0x00007FFF, 0, 0, 2048);
        printf("negative animal x=%d w=0x%08x cell=%d\n",
               a->position.xPos.h, (unsigned)a->position.xPos.w,
               a->collisionGridCells[0]);
        printf("negative object x=%d z=%d y=%d words=(0x%08x,0x%08x,0x%08x) "
               "vel=(0x%08x,0x%08x,0x%08x)\n",
               o->position.xPos.h, o->position.zPos.h, o->position.yPos.h,
               (unsigned)o->position.xPos.w,
               (unsigned)o->position.zPos.w,
               (unsigned)o->position.yPos.w,
               (unsigned)o->xVelocity.w, (unsigned)o->zVelocity.w,
               (unsigned)o->yVelocity.w);
        CHECK(a->position.xPos.h == -1536 &&
                  a->position.zPos.h == -2560,
              "negative animal high halves preserve negative coordinates");
        CHECK((u32)a->position.xPos.w == 0xFA000000u &&
                  (u32)a->position.zPos.w == 0xF6000000u &&
                  (u32)a->position.yPos.w == 0x01800000u,
              "negative animal words match sign-extended high halves");
        CHECK(a->collisionGridCells[0] == 0x7FFF &&
                  a->collisionGridCells[1] == 0x7FFF &&
                  a->collisionGridCells[2] == 0x7FFF &&
                  a->collisionGridCells[3] == 0x7FFF,
              "negative out-of-grid animal has no collision cells");

        CHECK(o->position.xPos.h == -1536 &&
                  o->position.zPos.h == -2560 &&
                  o->position.yPos.h == -384,
              "negative object high halves preserve coordinates");
        CHECK((u32)o->position.xPos.w == 0xFA000000u,
              "negative object x word is 0xFA000000");
        CHECK((u32)o->position.zPos.w == 0xF6000000u,
              "negative object z word is 0xF6000000");
        CHECK((u32)o->position.yPos.w == 0xFE800000u,
              "negative object y word is 0xFE800000");
        CHECK((u32)o->newPosition.xPos.w == 0xFA000000u &&
                  (u32)o->newPosition.zPos.w == 0xF6000000u &&
                  (u32)o->newPosition.yPos.w == 0xFE800000u,
              "negative object new words match current words");
        CHECK((u32)o->xVelocity.w == 0x00018000u &&
                  (u32)o->zVelocity.w == 0xFFFE8000u &&
                  (u32)o->yVelocity.w == 0x00007FFFu,
              "object velocity words retain signed/fractional bits");
        CHECK(o->xVelocity.h == 1 && o->zVelocity.h == -2 &&
                  o->yVelocity.h == 0,
              "object velocity high halves are 1,-2,0");

        /* Real signed/fractional vector step: -1536 + 1.5 = -1534.5. */
        o->newPosition.xPos.w = o->position.xPos.w + o->xVelocity.w;
        CHECK((u32)o->newPosition.xPos.w == 0xFA018000u,
              "negative position plus fractional velocity yields 0xFA018000");
        CHECK(o->newPosition.xPos.h == -1535,
              "negative position plus velocity high half is -1535");
        CHECK(o->newPosition.zPos.w == 0xF6000000u &&
                  o->newPosition.yPos.w == 0xFE800000u,
              "other new position words remain intact");

        /* Fractional carry through real position/velocity lvalues. */
        o->position.xPos.w = (s32)0x0005FFFF;
        o->xVelocity.w = 1;
        o->newPosition.xPos.w = o->position.xPos.w + o->xVelocity.w;
        CHECK((u32)o->newPosition.xPos.w == 0x00060000u &&
                  o->newPosition.xPos.h == 6,
              "real position/velocity addition carries into high half");

        /* Negative fractional velocity borrow through real entity fields. */
        o->position.xPos.w = (s32)0x00050000;
        o->xVelocity.w = (s32)0xFFFF0001;
        o->newPosition.xPos.w = o->position.xPos.w + o->xVelocity.w;
        CHECK((u32)o->newPosition.xPos.w == 0x00040001u &&
                  o->newPosition.xPos.h == 4,
              "negative fractional velocity borrow yields h=4");

        /* Pointer use of the velocity word lvalue remains valid. */
        {
            s32 *xVelPtr = &o->xVelocity.w;
            *xVelPtr = (s32)0x00028000;
            CHECK((u32)o->xVelocity.w == 0x00028000u &&
                      o->xVelocity.h == 2,
                  "pointer write to velocity word updates high half");
        }
    }

    {
        /* Edge cells 0 and 39 through the real allocator/spawn path. */
        Entity *o0 = spawn_object(1, 0, 0, 0, 0, 0, 0, 0, 0, 2048);
        Entity *o39 = spawn_object(1, 4096, 7168, 0, 0, 0, 0, 0, 0, 2048);
        CHECK(o0->collisionGridCells[0] == 0,
              "origin spawn registers primary cell 0");
        CHECK(o39->collisionGridCells[0] == 39 &&
                  o39->collisionGridCells[1] == 38 &&
                  o39->collisionGridCells[2] == 34 &&
                  o39->collisionGridCells[3] == 33,
              "edge spawn registers cells [39,38,34,33]");
        remove_collision_list(o39);
        CHECK(o39->collisionGridCells[0] == 0x7FFF &&
                  o39->collisionGridCells[1] == 0x7FFF &&
                  o39->collisionGridCells[2] == 0x7FFF &&
                  o39->collisionGridCells[3] == 0x7FFF,
              "remove_collision_list clears all cells");
    }

    {
        /* Guard bytes adjacent to a Pos array in the canary variant; ASan also
           covers any out-of-bounds access in the real spawn/grid functions. */
        struct {
            Pos values[4];
            u8 guard[32];
        } guarded;
        struct {
            Pos values[4];
            u8 guard[32];
        } expected_guard;
        size_t i;
        memset(&guarded, 0, sizeof(guarded));
        memset(&expected_guard, 0, sizeof(expected_guard));
        memset(guarded.guard, 0xA5, sizeof(guarded.guard));
        memset(expected_guard.guard, 0xA5, sizeof(expected_guard.guard));
        for (i = 0; i < 4; ++i) {
            guarded.values[i].w = (s32)((i << 16) | (0xFFFFu - i));
            CHECK(guarded.values[i].h == (s16)i,
                  "guarded Pos array high halves read correctly");
        }
        CHECK(memcmp(guarded.guard, expected_guard.guard,
                     sizeof(guarded.guard)) == 0,
              "canary bytes after Pos array remain intact");
    }

#undef CHECK

    printf("RESULT %s mode=%s checks=%d failures=%d\n",
           failures == 0 ? "PASS" : "FAIL", mode, checks, failures);
    return failures == 0 ? 0 : 1;
}
