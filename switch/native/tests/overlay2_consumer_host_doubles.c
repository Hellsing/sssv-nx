/*
 * Host-only link doubles for unreferenced functions in overlay2_6DCA10.c.
 * The consumer test calls create_particle_effect and create_particle_effect_2
 * through the real staged file. All other functions in that translation unit
 * remain real but are not called; these inert definitions only satisfy the
 * host linker. They are never linked into production.
 */

#if !defined(_MSC_VER)
#error "overlay2_consumer_host_doubles.c is a host-only MSVC test double"
#endif

extern void abort(void);

unsigned char D_01003A58_3D328[4096];
unsigned char D_01004680_3DF50[4096];
unsigned char D_010047D0_3E0A0[4096];
unsigned char D_01004828_3E0F8[4096];
unsigned char D_01004720_3DFF0[4096];
unsigned char gSineTable256[4096];
unsigned char gMainDL[4096];
unsigned char D_801D9E98[4096];
unsigned char gAnimalState[4096];
unsigned char gDisplayListContext[4096];
unsigned char D_8020428C[4096];
unsigned char D_803C0740[4096];
unsigned char gCurrentAnimalIndex[4096];
unsigned char gWaterPrimRed[4096];
unsigned char gWaterPrimGreen[4096];
unsigned char gWaterPrimBlue[4096];
unsigned char gWaterEnvRed[4096];
unsigned char gWaterEnvGreen[4096];
unsigned char gWaterEnvBlue[4096];
unsigned char gCameras[4096];
unsigned char gCameraId[4096];
unsigned char D_803F2A9C[4096];
unsigned char gGameState[4096];
unsigned char D_803F2D50[4096];
unsigned char D_803A6CC0_7B8370[4096];
unsigned char img_D_01020DB0_5A680_i4__png[4096];
unsigned char img_D_010226D0_5BFA0_i4__png[4096];
unsigned char img_D_01024550_5DE20_i4__png[4096];
unsigned char img_D_01025750_5F020_i4__png[4096];
unsigned char img_D_01026950_60220_i4__png[4096];
unsigned char img_D_01027B50_61420_i4__png[4096];
unsigned char img_D_01028D50_62620_i4__png[4096];
unsigned char img_D_01029550_62E20_i4__png[4096];
unsigned char img_D_01029E10_636E0_i8__png[4096];
unsigned char img_D_0102C210_65AE0_i4__png[4096];
unsigned char img_D_0102C810_660E0_i8__png[4096];
unsigned char img_butterflies_rgba16__png[4096];

uint32_t sssvnx_gfx_token_from_ptr(const void *ptr) { (void)ptr; abort(); return 0; }
void memset_bytes(void) { abort(); }
void do_rumble(void) { abort(); }
void distance_from_player(void) { abort(); }
void play_sound_effect_at_location(void) { abort(); }
void func_80298818_6A9EC8(void) { abort(); }
void func_80298E98_6AA548(void) { abort(); }
void func_8029A568_6ABC18(void) { abort(); }
void draw_particle_billboard_texrect(void) { abort(); }
void func_80343720_754DD0(void) { abort(); }
