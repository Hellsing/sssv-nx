#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "sssvnx_mods.h"

#define BTN_START 0x1000u
#define BTN_B 0x4000u
#define BTN_A 0x8000u

static int g_checks;
static int g_failures;

static void check(int cond, const char* what) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        printf("FAIL: %s\n", what);
    }
}

static SssvModsSnapshot defaults(void) {
    SssvModsSnapshot s;
    memset(&s, 0, sizeof(s));
    s.title_buttons = SSSV_MODS_TITLE_PLUS_ONLY;
    s.startup_skip = SSSV_MODS_SKIP_ORIGINAL;
    s.animal_detail = SSSV_MODS_DETAIL_ORIGINAL;
    s.fast_forward_rate = SSSV_MODS_FF_OFF;
    s.fast_forward_mode = SSSV_MODS_FF_MODE_HELD;
    s.fast_forward_binding = SSSV_MODS_FF_BIND_NONE;
    s.hd_world = SSSV_MODS_HD_OFF;
    s.hd_interface = SSSV_MODS_HD_OFF;
    s.hd_text = SSSV_MODS_HD_OFF;
    return s;
}

static void test_snapshot_validation(void) {
    SssvModsSnapshot s = defaults();
    SssvModsSnapshot out;
    sssv_native_mods_set_snapshot(&s);
    sssv_native_mods_get_snapshot(&out);
    check(out.title_buttons == SSSV_MODS_TITLE_PLUS_ONLY, "default title buttons");
    check(out.startup_skip == SSSV_MODS_SKIP_ORIGINAL, "default startup skip");
    check(out.animal_detail == SSSV_MODS_DETAIL_ORIGINAL, "default detail");
    check(out.fast_forward_rate == SSSV_MODS_FF_OFF, "default ff off");
    check(out.fast_forward_mode == SSSV_MODS_FF_MODE_HELD, "default ff mode held");
    check(out.fast_forward_binding == SSSV_MODS_FF_BIND_NONE, "default binding unbound");
    check(out.hd_world == SSSV_MODS_HD_OFF && out.hd_interface == SSSV_MODS_HD_OFF &&
              out.hd_text == SSSV_MODS_HD_OFF,
          "default HD categories stock/off");
    check(sssv_native_mods_fast_forward_speed() == 1, "default speed 1x");

    s.title_buttons = 99;
    s.startup_skip = 99;
    s.skip_cutscene = 1;
    s.animal_detail = 99;
    s.fast_forward_rate = 16;
    s.fast_forward_mode = 9;
    s.fast_forward_binding = 9;
    s.hd_world = 99;
    s.hd_interface = 7;
    s.hd_text = 0xFF;
    sssv_native_mods_set_snapshot(&s);
    sssv_native_mods_get_snapshot(&out);
    check(out.title_buttons == SSSV_MODS_DEFAULT_TITLE_BUTTONS, "invalid title uses enhanced default");
    check(out.startup_skip == SSSV_MODS_DEFAULT_SKIP_STARTUP, "invalid skip uses enhanced default");
    check(out.skip_cutscene == 0, "unverified skip cutscene stays off");
    check(out.animal_detail == SSSV_MODS_DEFAULT_ANIMAL_DETAIL, "invalid detail uses enhanced default");
    check(out.fast_forward_rate == SSSV_MODS_DEFAULT_FAST_FORWARD_RATE,
          "invalid ff rate uses enhanced default");
    check(out.fast_forward_mode == SSSV_MODS_DEFAULT_FAST_FORWARD_MODE,
          "invalid ff mode uses enhanced default");
    check(out.fast_forward_binding == SSSV_MODS_DEFAULT_FAST_FORWARD_BINDING,
          "invalid binding uses enhanced default");
    check(out.hd_world == SSSV_MODS_DEFAULT_HD &&
              out.hd_interface == SSSV_MODS_DEFAULT_HD &&
              out.hd_text == SSSV_MODS_DEFAULT_HD,
          "invalid HD values use enhanced defaults");

    s = defaults();
    s.title_buttons = SSSV_MODS_TITLE_PLUS_A_B;
    s.startup_skip = SSSV_MODS_SKIP_PLUS_A;
    s.animal_detail = SSSV_MODS_DETAIL_EXTENDED;
    s.fast_forward_rate = SSSV_MODS_FF_4X;
    s.fast_forward_mode = SSSV_MODS_FF_MODE_TOGGLE;
    s.fast_forward_binding = SSSV_MODS_FF_BIND_MINUS;
    s.hd_world = SSSV_MODS_HD_ON;
    s.hd_interface = SSSV_MODS_HD_ON;
    s.hd_text = SSSV_MODS_HD_ON;
    sssv_native_mods_set_snapshot(&s);
    sssv_native_mods_get_snapshot(&out);
    check(out.title_buttons == SSSV_MODS_TITLE_PLUS_A_B, "title mode roundtrip");
    check(out.startup_skip == SSSV_MODS_SKIP_PLUS_A, "skip mode roundtrip");
    check(out.animal_detail == SSSV_MODS_DETAIL_EXTENDED, "detail roundtrip");
    check(out.fast_forward_rate == SSSV_MODS_FF_4X, "ff rate roundtrip");
    check(out.fast_forward_mode == SSSV_MODS_FF_MODE_TOGGLE, "ff mode roundtrip");
    check(out.fast_forward_binding == SSSV_MODS_FF_BIND_MINUS, "binding roundtrip");
    check(out.hd_world == SSSV_MODS_HD_ON && out.hd_interface == SSSV_MODS_HD_ON &&
              out.hd_text == SSSV_MODS_HD_ON,
          "HD category roundtrip");

    /* Each HD category toggles independently and Off restores stock. */
    s.hd_world = SSSV_MODS_HD_OFF;
    sssv_native_mods_set_snapshot(&s);
    sssv_native_mods_get_snapshot(&out);
    check(out.hd_world == SSSV_MODS_HD_OFF && out.hd_interface == SSSV_MODS_HD_ON &&
              out.hd_text == SSSV_MODS_HD_ON,
          "HD world toggle independent of interface/text");
    s.hd_interface = SSSV_MODS_HD_OFF;
    s.hd_text = SSSV_MODS_HD_OFF;
    sssv_native_mods_set_snapshot(&s);
    sssv_native_mods_get_snapshot(&out);
    check(out.hd_world == SSSV_MODS_HD_OFF && out.hd_interface == SSSV_MODS_HD_OFF &&
              out.hd_text == SSSV_MODS_HD_OFF,
          "all HD categories return to stock");

    /* NULL resets every field to the enhanced fresh/reset defaults. */
    s.hd_world = SSSV_MODS_HD_OFF;
    s.hd_interface = SSSV_MODS_HD_OFF;
    s.hd_text = SSSV_MODS_HD_OFF;
    sssv_native_mods_set_snapshot(&s);
    sssv_native_mods_set_snapshot(NULL);
    sssv_native_mods_get_snapshot(&out);
    check(out.title_buttons == SSSV_MODS_DEFAULT_TITLE_BUTTONS &&
              out.startup_skip == SSSV_MODS_DEFAULT_SKIP_STARTUP &&
              out.animal_detail == SSSV_MODS_DEFAULT_ANIMAL_DETAIL &&
              out.fast_forward_rate == SSSV_MODS_DEFAULT_FAST_FORWARD_RATE &&
              out.fast_forward_mode == SSSV_MODS_DEFAULT_FAST_FORWARD_MODE &&
              out.fast_forward_binding == SSSV_MODS_DEFAULT_FAST_FORWARD_BINDING &&
              out.hd_world == SSSV_MODS_DEFAULT_HD &&
              out.hd_interface == SSSV_MODS_DEFAULT_HD &&
              out.hd_text == SSSV_MODS_DEFAULT_HD,
          "NULL snapshot reset restores enhanced defaults");
}

static void test_default_policy(void) {
    SssvModsSnapshot out;
    sssv_native_mods_fast_forward_reset();
    sssv_native_mods_set_snapshot(NULL);
    sssv_native_mods_get_snapshot(&out);
    check(out.title_buttons == SSSV_MODS_TITLE_PLUS_A_B &&
              out.startup_skip == SSSV_MODS_SKIP_PLUS_A &&
              out.animal_detail == SSSV_MODS_DETAIL_EXTENDED &&
              out.fast_forward_rate == SSSV_MODS_FF_2X &&
              out.fast_forward_mode == SSSV_MODS_FF_MODE_TOGGLE &&
              out.fast_forward_binding == SSSV_MODS_FF_BIND_MINUS &&
              out.hd_world == SSSV_MODS_HD_ON &&
              out.hd_interface == SSSV_MODS_HD_ON &&
              out.hd_text == SSSV_MODS_HD_ON,
          "enhanced Mods defaults are enabled on fresh reset");
    check(sssv_native_mods_fast_forward_active() == 0 &&
              sssv_native_mods_fast_forward_speed() == 1,
          "default 2x Toggle fast forward starts inactive at 1x");
    sssv_native_mods_fast_forward_input(0, 0);
    check(sssv_native_mods_fast_forward_speed() == 1, "neutral input stays 1x");
    sssv_native_mods_fast_forward_input(1, 0);
    check(sssv_native_mods_fast_forward_speed() == 2, "Minus edge toggles default 2x on");
    sssv_native_mods_fast_forward_input(1, 0);
    check(sssv_native_mods_fast_forward_speed() == 2, "held Minus keeps Toggle on");
    sssv_native_mods_fast_forward_input(0, 0);
    check(sssv_native_mods_fast_forward_speed() == 2, "releasing Minus keeps Toggle on");
    sssv_native_mods_fast_forward_input(1, 0);
    check(sssv_native_mods_fast_forward_speed() == 1, "second Minus edge toggles off");
    /* Exit-chord cancellation while physical Minus is held must latch and
       prevent the release of ZR from arming fast forward until Minus is
       released and pressed again. */
    sssv_native_mods_fast_forward_input(0, 0);
    sssv_native_mods_fast_forward_input(1, 1);
    check(sssv_native_mods_fast_forward_speed() == 1, "cancel does not toggle on");
    sssv_native_mods_fast_forward_input(1, 0);
    check(sssv_native_mods_fast_forward_speed() == 1,
          "held Minus after cancel stays suppressed");
    sssv_native_mods_fast_forward_input(0, 0);
    sssv_native_mods_fast_forward_input(1, 0);
    check(sssv_native_mods_fast_forward_speed() == 2,
          "fresh Minus edge after release toggles on");
    sssv_native_mods_fast_forward_reset();
}

static void intro(uint32_t physical, uint32_t scene, uint32_t hold,
                  uint32_t timer, uint32_t popin, uint32_t logo,
                  uint32_t fresh, uint32_t* buttons, uint32_t* bypass) {
    sssv_native_mods_intro_input(physical, scene, hold, timer, popin, logo,
                                 0u, fresh, buttons, bypass);
}

static void test_title_buttons_and_latch(void) {
    SssvModsSnapshot s = defaults();
    uint32_t buttons = 0, bypass = 0;
    sssv_native_mods_reset_consumed();
    sssv_native_mods_set_snapshot(&s);
    intro(BTN_A, 3, 0, 0, 0, 0, 0, &buttons, &bypass);
    check(buttons == BTN_A, "default title does not map A");
    intro(BTN_B, 3, 0, 0, 0, 0, 0, &buttons, &bypass);
    check(buttons == BTN_B, "default title does not map B");

    s.title_buttons = SSSV_MODS_TITLE_PLUS_A_B;
    sssv_native_mods_set_snapshot(&s);
    intro(BTN_A, 3, 0, 0, 0, 0, 0, &buttons, &bypass);
    check(buttons == BTN_START && bypass == 0, "title A maps to Start");
    check(sssv_native_mods_filter_buttons(0, BTN_A) == 0,
          "consumed title A suppressed while held");
    check(sssv_native_mods_filter_buttons(0, BTN_A) == 0,
          "consumed title A stays suppressed");
    check(sssv_native_mods_filter_buttons(0, 0) == 0,
          "release clears latch");
    check(sssv_native_mods_filter_buttons(0, BTN_A) == BTN_A,
          "fresh title A passes after release");

    intro(BTN_B, 3, 0, 0, 0, 0, 0, &buttons, &bypass);
    check(buttons == BTN_START && bypass == 0, "title B maps to Start");
    check(sssv_native_mods_filter_buttons(0, BTN_B) == 0,
          "consumed title B suppressed while held");
    sssv_native_mods_reset_consumed();

    intro(BTN_A | BTN_START, 3, 0, 0, 0, 0, 0, &buttons, &bypass);
    check(buttons == (BTN_A | BTN_START), "physical Start keeps A untouched");
    intro(BTN_A, 3, 0, 0, 0, 1, 0, &buttons, &bypass);
    check(buttons == BTN_A, "logo guard blocks title A mapping");
    intro(BTN_A, 3, 0, 0, 1, 0, 0, &buttons, &bypass);
    check(buttons == BTN_A, "popin guard blocks title A mapping");
    intro(BTN_A, 2, 0, 900, 0, 0, 0, &buttons, &bypass);
    check(buttons == BTN_A, "A not mapped during newscaster");
    check(sssv_native_mods_filter_buttons(1, BTN_A) == BTN_A,
          "port 1 not affected by port 0 consume");
}

static void test_startup_skip(void) {
    SssvModsSnapshot s = defaults();
    uint32_t buttons = 0, bypass = 0;
    sssv_native_mods_reset_consumed();
    sssv_native_mods_set_snapshot(&s);

    /* Original: physical Start still goes through; no fresh-save bypass. */
    intro(BTN_START, 2, 0, 100, 0, 0, 1, &buttons, &bypass);
    check(buttons == BTN_START && bypass == 0, "original skip no bypass");
    intro(BTN_A, 2, 0, 100, 0, 0, 1, &buttons, &bypass);
    check(buttons == BTN_A && bypass == 0, "original skip does not map A");

    s.startup_skip = SSSV_MODS_SKIP_PLUS;
    sssv_native_mods_set_snapshot(&s);
    intro(BTN_START, 2, 0, 100, 0, 0, 1, &buttons, &bypass);
    check(buttons == BTN_START && bypass == 1, "plus mode allows fresh-save Start skip");
    intro(BTN_START, 1, 0, 100, 0, 0, 1, &buttons, &bypass);
    check(bypass == 1, "plus mode allows logo skip");
    intro(BTN_START, 9, 0, 100, 0, 0, 1, &buttons, &bypass);
    check(bypass == 1, "plus mode allows newsflash skip");
    intro(BTN_START, 0, 0, 260, 0, 0, 1, &buttons, &bypass);
    check(bypass == 1, "plus mode allows state0 after timer guard");
    intro(BTN_START, 0, 0, 259, 0, 0, 1, &buttons, &bypass);
    check(bypass == 0, "state0 pre-260 guard preserved");
    intro(BTN_START, 2, 1, 100, 0, 0, 1, &buttons, &bypass);
    check(bypass == 0, "hold guard preserved");
    intro(BTN_START, 2, 0, 100, 1, 0, 1, &buttons, &bypass);
    check(bypass == 0, "popin guard preserved");
    intro(BTN_START, 3, 0, 100, 0, 0, 1, &buttons, &bypass);
    check(bypass == 0, "title state not treated as startup skip");
    intro(BTN_START, 5, 0, 100, 0, 0, 1, &buttons, &bypass);
    check(bypass == 0, "logo pop-in state not treated as startup skip");
    intro(BTN_START, 10, 0, 100, 0, 0, 1, &buttons, &bypass);
    check(bypass == 0, "fade-out state not treated as startup skip");
    intro(BTN_START, 2, 0, 100, 0, 0, 0, &buttons, &bypass);
    check(bypass == 0, "non-fresh save keeps original branch");
    intro(BTN_A, 2, 0, 100, 0, 0, 1, &buttons, &bypass);
    check(buttons == BTN_A && bypass == 0, "plus mode does not map A");

    s.startup_skip = SSSV_MODS_SKIP_PLUS_A;
    sssv_native_mods_set_snapshot(&s);
    intro(BTN_A, 2, 0, 100, 0, 0, 1, &buttons, &bypass);
    check(buttons == BTN_START && bypass == 1, "plus-or-A maps A to skip");
    check(sssv_native_mods_filter_buttons(0, BTN_A) == 0,
          "consumed skip A suppressed while held");
    sssv_native_mods_reset_consumed();
    intro(BTN_A, 0, 0, 259, 0, 0, 1, &buttons, &bypass);
    check(buttons == BTN_A && bypass == 0, "A skip respects state0 guard");
    intro(BTN_B, 2, 0, 100, 0, 0, 1, &buttons, &bypass);
    check(buttons == BTN_B && bypass == 0, "B never skips startup");
    intro(BTN_A, 2, 0, 100, 0, 0, 0, &buttons, &bypass);
    check(buttons == BTN_A && bypass == 0, "A skip only bypasses fresh branch");
}

static void test_detail_threshold(void) {
    SssvModsSnapshot s = defaults();
    sssv_native_mods_set_snapshot(&s);
    check(sssv_native_mods_lod_threshold(0x31000u, 0u) == 0x31000u,
          "original detail keeps threshold");
    s.animal_detail = SSSV_MODS_DETAIL_EXTENDED;
    sssv_native_mods_set_snapshot(&s);
    check(sssv_native_mods_lod_threshold(0x31000u, 0u) == 0xC4000u,
          "extended detail quadruples squared threshold");
    check(sssv_native_mods_lod_threshold(49u * 4096u, 199u) == 49u * 4096u * 4u,
          "extended detail applies below matrix pressure limit");
    check(sssv_native_mods_lod_threshold(0x31000u, 200u) == 0x31000u,
          "extended detail falls back at matrix pressure limit");
    check(sssv_native_mods_lod_threshold(0x31000u, 250u) == 0x31000u,
          "extended detail falls back at full pool");
    check(sssv_native_mods_lod_threshold(0x40000000u, 0u) == 0x40000000u,
          "threshold overflow guard");
}

static void test_fast_forward(void) {
    SssvModsSnapshot s = defaults();
    sssv_native_mods_fast_forward_reset();
    s.fast_forward_rate = SSSV_MODS_FF_2X;
    s.fast_forward_mode = SSSV_MODS_FF_MODE_HELD;
    s.fast_forward_binding = SSSV_MODS_FF_BIND_MINUS;
    sssv_native_mods_set_snapshot(&s);
    check(sssv_native_mods_fast_forward_speed() == 1, "ff off until input");
    sssv_native_mods_fast_forward_input(0, 0);
    check(sssv_native_mods_fast_forward_speed() == 1, "ff idle at 1x");
    sssv_native_mods_fast_forward_input(1, 0);
    check(sssv_native_mods_fast_forward_active() == 1 &&
              sssv_native_mods_fast_forward_speed() == 2,
          "held ff 2x active");
    s.fast_forward_rate = SSSV_MODS_FF_4X;
    sssv_native_mods_set_snapshot(&s);
    check(sssv_native_mods_fast_forward_speed() == 1,
          "rate change immediately returns to 1x");
    sssv_native_mods_fast_forward_input(1, 0);
    check(sssv_native_mods_fast_forward_speed() == 1,
          "held shortcut does not reactivate after rate change");
    sssv_native_mods_fast_forward_input(0, 0);
    sssv_native_mods_fast_forward_input(1, 0);
    check(sssv_native_mods_fast_forward_speed() == 4, "held ff 4x active");
    sssv_native_mods_fast_forward_input(1, 1);
    check(sssv_native_mods_fast_forward_speed() == 1,
          "cancel returns to 1x immediately");
    sssv_native_mods_fast_forward_input(1, 0);
    check(sssv_native_mods_fast_forward_speed() == 1,
          "cancel requires release before reactivation");
    sssv_native_mods_fast_forward_input(0, 0);
    sssv_native_mods_fast_forward_input(1, 0);
    check(sssv_native_mods_fast_forward_speed() == 4, "held ff resumes");

    s.fast_forward_mode = SSSV_MODS_FF_MODE_TOGGLE;
    sssv_native_mods_set_snapshot(&s);
    sssv_native_mods_fast_forward_input(0, 0);
    sssv_native_mods_fast_forward_input(1, 0);
    check(sssv_native_mods_fast_forward_speed() == 4, "toggle press on");
    sssv_native_mods_fast_forward_input(1, 0);
    check(sssv_native_mods_fast_forward_speed() == 4, "toggle held stays on");
    sssv_native_mods_fast_forward_input(0, 0);
    check(sssv_native_mods_fast_forward_speed() == 4, "toggle release stays on");
    sssv_native_mods_fast_forward_input(1, 0);
    check(sssv_native_mods_fast_forward_speed() == 1, "second press toggles off");
    sssv_native_mods_fast_forward_input(1, 1);
    check(sssv_native_mods_fast_forward_speed() == 1, "cancel safe in toggle mode");
    sssv_native_mods_fast_forward_input(1, 0);
    check(sssv_native_mods_fast_forward_speed() == 1,
          "cancel suppresses held toggle shortcut");

    s.fast_forward_rate = SSSV_MODS_FF_OFF;
    sssv_native_mods_set_snapshot(&s);
    sssv_native_mods_fast_forward_input(0, 0);
    sssv_native_mods_fast_forward_input(1, 0);
    check(sssv_native_mods_fast_forward_speed() == 1, "off never activates");

    s.fast_forward_rate = SSSV_MODS_FF_4X;
    s.fast_forward_binding = SSSV_MODS_FF_BIND_NONE;
    sssv_native_mods_set_snapshot(&s);
    sssv_native_mods_fast_forward_input(0, 0);
    sssv_native_mods_fast_forward_input(1, 0);
    check(sssv_native_mods_fast_forward_speed() == 1, "unbound shortcut never activates");
    sssv_native_mods_fast_forward_reset();
    check(sssv_native_mods_fast_forward_speed() == 1, "reset returns to 1x");
}

int main(void) {
    test_snapshot_validation();
    test_default_policy();
    test_title_buttons_and_latch();
    test_startup_skip();
    test_detail_threshold();
    test_fast_forward();
    if (g_failures == 0) {
        printf("RESULT: PASS checks=%d failures=0\n", g_checks);
        return 0;
    }
    printf("RESULT: FAIL checks=%d failures=%d\n", g_checks, g_failures);
    return 1;
}
