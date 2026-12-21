"""Tests for the production read-only scene observation staging/contract.

Pins the compat header API, the exact-anchor staging transforms for
overlay1_6384F0.c / overlay2_6A6500.c / core/thread6.c, the production vs
diagnostic staging separation, and the presentation-only emitter placement in
switch/native/src/gfx_submit.cpp.
"""

from __future__ import annotations

import difflib
import importlib.util
import json
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from pin_reader import sssv_pin

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
TESTS = REPO / "switch" / "native" / "tests"
CMAKE = REPO / "switch" / "native" / "CMakeLists.txt"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = sssv_pin(REPO)
HEADER = COMPAT / "sssvnx_scene_observe.h"


def load_stager():
    spec = importlib.util.spec_from_file_location(
        "stage_game_sources_scene_test", TOOLS / "stage_game_sources.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def run_stage(args, root: Path) -> subprocess.CompletedProcess:
    return subprocess.run(
        [sys.executable, str(TOOLS / "stage_game_sources.py"),
         "--sssv", str(PIN), "--stage", str(root),
         "--pin", PIN_COMMIT, "--repo", str(REPO)] + args,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        text=True, encoding="utf-8", errors="replace")


def assert_insertions_only(testcase, raw: str, staged: str) -> list[str]:
    """Assert the transform never edits or deletes a pinned source line."""
    raw_lines = raw.splitlines()
    staged_lines = staged.splitlines()
    inserted: list[str] = []
    matcher = difflib.SequenceMatcher(
        None, raw_lines, staged_lines, autojunk=False)
    for tag, i1, i2, j1, j2 in matcher.get_opcodes():
        if tag == "equal":
            continue
        testcase.assertEqual(
            tag, "insert",
            f"transform changed source lines {i1}:{i2} -> {j1}:{j2}: "
            f"{raw_lines[i1:i2]!r}")
        inserted.extend(staged_lines[j1:j2])
    return inserted


class SceneObserveContractTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.header = HEADER.read_text(encoding="utf-8") if HEADER.is_file() else ""
        cls.scene_c = (SRC / "scene_observe.c").read_text(encoding="utf-8") \
            if (SRC / "scene_observe.c").is_file() else ""
        cls.gfx_submit = (SRC / "gfx_submit.cpp").read_text(encoding="utf-8")
        cls.gfx_bridge_h = (SRC / "gfx_bridge.h").read_text(encoding="utf-8")
        cls.cmake = CMAKE.read_text(encoding="utf-8")

    def test_header_exposes_read_only_snapshot_api(self):
        self.assertTrue(self.header, "compat header missing")
        for name in ("SssvSceneSnapshot", "SSSV_SCENE_SOURCE_OVERLAY1",
                     "SSSV_SCENE_SOURCE_OVERLAY2",
                     "sssv_native_scene_begin_frame",
                     "sssv_native_scene_observe_overlay1",
                     "sssv_native_scene_observe_overlay2",
                     "sssv_native_scene_lookup",
                     "sssv_native_scene_format_presented",
                     "sssv_native_scene_format_intro_presented",
                     "sssv_native_scene_should_emit",
                     "sssv_native_scene_emit_presented",
                     "sssv_native_scene_reset_emitter"):
            self.assertIn(name, self.header)
        for field in ("scene_state", "overlay_state", "controller_connected",
                      "title_counter", "press_window", "press_drawn",
                      "logo_spin", "newscaster_index", "scene_timer", "level",
                      "overlay_id", "level_progress", "input_mode",
                      "attract_state", "camera_ui_state", "overlay_menu0",
                      "initialisation_state", "c0426", "start_ready", "pad",
                      "guard00c", "guard020", "transition_pending",
                      "objects_used", "particles_active"):
            self.assertIn(field, self.header)

    def test_module_is_linkable_in_production_and_has_no_game_writes(self):
        self.assertTrue(self.scene_c, "scene_observe.c missing")
        self.assertIn("src/scene_observe.c", self.cmake)
        # The module owns only observer state and never calls into game hooks
        # that mutate state.
        for forbidden in ("sssv_run_state_fail", "sssv_diag_record",
                          "sssv_native_gfx_mark_failure",
                          "osSyncPrintf", "socket", "fsdev"):
            self.assertNotIn(forbidden, self.scene_c)
        # Lookup is thread-safe by construction (sequence guard) rather than
        # reading live game globals from the worker/main thread.
        self.assertIn("__atomic", self.scene_c)

    def test_gfx_submit_binds_snapshot_to_job_and_emits_only_after_present(self):
        self.assertIn('#include "sssvnx_scene_observe.h"', self.gfx_submit)
        self.assertIn("SssvSceneSnapshot scene;", self.gfx_bridge_h)
        # Lookup happens on the scheduler worker keyed by the task framebuffer.
        self.assertIn("sssv_native_scene_lookup(task.framebuffer", self.gfx_submit)
        self.assertIn("job.scene = scene;", self.gfx_submit)
        # Emission is inside RenderJob after the successful draw return and
        # presentation counter increments; the failure early-return precedes it
        # and the submission path never emits a presented-scene line.
        render_start = self.gfx_submit.index("int RenderJob(const SssvNativeGfxJob& job) {")
        render_end = self.gfx_submit.index("}  // namespace", render_start)
        submit_start = self.gfx_submit.index(
            'extern "C" int sssv_native_gfx_submit_task(void* task_ptr) {')
        emit = self.gfx_submit.index("sssv_native_scene_emit_presented(", render_start)
        self.assertLess(emit, render_end)
        present = self.gfx_submit.index("++g_game_frames;", render_start)
        self.assertLess(present, emit)
        production_draw = self.gfx_submit.index(
            "window->DrawAndRunGraphicsCommands(", render_start)
        self.assertLess(production_draw, emit)
        reject = self.gfx_submit.index(
            'return Reject("frame-dropped", "draw", 0);', render_start)
        self.assertLess(reject, emit)
        self.assertLess(emit, submit_start)
        self.assertLess(render_start, submit_start)
        # One lookup (worker) and one emit call (presenter) in the source.
        self.assertEqual(self.gfx_submit.count("sssv_native_scene_lookup("), 1)
        lookup = self.gfx_submit.index("sssv_native_scene_lookup(")
        self.assertGreater(lookup, submit_start)
        self.assertLess(lookup, submit_start + 0x4000)
        self.assertEqual(self.gfx_submit.count("sssv_native_scene_emit_presented("), 1)


class SceneObserveTransformTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stager = load_stager()
        if not (PIN / "src.us").is_dir():
            raise unittest.SkipTest("pinned sssv checkout not present")

    def test_overlay1_transform_injects_read_only_observation(self):
        self.assertTrue(hasattr(self.stager, "transform_scene_observe_overlay1"))
        raw = (PIN / "src.us" / "overlay1_6384F0.c").read_text(
            encoding="utf-8", errors="replace")
        staged = self.stager.transform_scene_observe_overlay1(raw)
        self.assertIn('#include "sssvnx_scene_observe.h"', staged)
        self.assertIn("sssv_native_scene_observe_overlay1(", staged)
        self.assertIn("sssvObsPressDrawn = 1u;", staged)
        self.assertIn("sssvObsSpin = 1u;", staged)
        # The saved pre-switch state/timer and exact press-start branch flag
        # are passed; no original game variable is assigned by the transform.
        self.assertIn("sssvObsSceneState = (unsigned int)gIntroSceneState;", staged)
        self.assertIn("sssvObsTitleCounter = (unsigned int)D_80299E1C_63D4BC;", staged)
        self.assertIn("sssvObsPressWindow = (unsigned int)", staged)
        self.assertIn("sssvObsNewscaster = (unsigned int)D_80299FF0_63D690;", staged)
        self.assertIn("sssvObsTimer = (unsigned int)D_80299E08_63D4A8;", staged)
        injected = staged[staged.index("render_title_screen_frame(FrameContext *arg0) {"):
                          staged.index("void render_intro_overlay_frame_63BF88(void) {")]
        # Raw-vs-staged diff: every original line is preserved verbatim and
        # every inserted non-blank line belongs to the observer scaffolding.
        inserted = assert_insertions_only(self, raw, staged)
        self.assertTrue(inserted)
        allowed_exact = {
            '#include "sssvnx_scene_observe.h"',
            "sssvObsSceneState = (unsigned int)gIntroSceneState;",
            "sssvObsTitleCounter = (unsigned int)D_80299E1C_63D4BC;",
            "sssvObsPressWindow = (unsigned int)((gIntroSceneState == 3) &&",
            "(D_80299E1C_63D4BC < 1800));",
            "sssvObsNewscaster = (unsigned int)D_80299FF0_63D690;",
            "sssvObsTimer = (unsigned int)D_80299E08_63D4A8;",
            "sssvObsPressDrawn = 1u;",
            "sssvObsSpin = 1u;",
            "sssvObsGuard00c = (unsigned int)D_8029A00C_63D6AC;",
            "sssvObsGuard020 = (unsigned int)D_8029A020_63D6C0;",
            "sssvObsPad = (unsigned int)(gControllerInput != NULL ? gControllerInput->button : 0);",
            "sssvObsStartReady = (unsigned int)((gIntroSceneState == 3) &&",
            "(D_8029A00C_63D6AC == 0) &&",
            "(D_8029A020_63D6C0 == 0));",
            "sssvObsTransitionPending = (unsigned int)gIntroTransitionPending;",
        }
        for line in (text.strip() for text in inserted):
            if not line:
                continue
            self.assertTrue(
                line in allowed_exact or
                re.fullmatch(r"unsigned int sssvObs[A-Za-z0-9_]+ = 0;", line) or
                line in {
                    "sssv_native_scene_observe_overlay1(",
                    "(const void *)arg0->framebuffer,",
                    "sssvObsSceneState,",
                    "(unsigned int)gOverlayState,",
                    "(unsigned int)(gControllerConnected != 0),",
                    "sssvObsTitleCounter,",
                    "sssvObsPressWindow,",
                    "sssvObsPressDrawn,",
                    "sssvObsSpin,",
                    "sssvObsNewscaster,",
                    "sssvObsTimer,",
                    "sssvObsStartReady,",
                    "sssvObsPad,",
                    "sssvObsGuard00c,",
                    "sssvObsGuard020,",
                    "sssvObsTransitionPending);",
                },
                f"unexpected inserted line: {line!r}")
        # Exact argument order is pinned independently of the transform code.
        self.assertIn(
            "    sssv_native_scene_observe_overlay1(\n"
            "        (const void *)arg0->framebuffer,\n"
            "        sssvObsSceneState,\n"
            "        (unsigned int)gOverlayState,\n"
            "        (unsigned int)(gControllerConnected != 0),\n"
            "        sssvObsTitleCounter,\n"
            "        sssvObsPressWindow,\n"
            "        sssvObsPressDrawn,\n"
            "        sssvObsSpin,\n"
            "        sssvObsNewscaster,\n"
            "        sssvObsTimer,\n"
            "        sssvObsStartReady,\n"
            "        sssvObsPad,\n"
            "        sssvObsGuard00c,\n"
            "        sssvObsGuard020,\n"
            "        sssvObsTransitionPending);\n", staged)
        # Only the observer locals are assigned by injected lines (verified
        # against the known staged observer assignments).
        assignments = set(re.findall(r"(sssvObs[A-Za-z0-9_]+)\s*=", injected))
        self.assertTrue(assignments)
        self.assertTrue(all(name.startswith("sssvObs") for name in assignments))
        # The only new assignments in the raw-vs-staged diff target sssvObs.
        for line in inserted:
            match = re.match(r"\s*([A-Za-z_][A-Za-z0-9_]*)\s*=", line)
            if match:
                self.assertTrue(match.group(1).startswith("sssvObs"), line)
        # Press-start drawn flag is only set inside the exact source branch.
        press = injected.index("sssvObsPressDrawn = 1u;")
        branch = injected.index(
            "if ((D_80299E1C_63D4BC < 1800) && (gControllerConnected != 0)) {")
        self.assertGreater(press, branch)
        self.assertLess(press, injected.index("D_80299E1C_63D4BC += 1;"))

    def test_overlay1_transform_fails_closed_on_drift(self):
        raw = (PIN / "src.us" / "overlay1_6384F0.c").read_text(
            encoding="utf-8", errors="replace")
        anchors = (
            "    gControllerInput = &gControllerPads[D_801D9ED0];\n",
            "        if ((D_80299E1C_63D4BC < 1800) && (gControllerConnected != 0)) {\n",
            "    if (D_8029A020_63D6C0 != 0) {\n",
            "    if ((gControllerInput->button & START_BUTTON) &&\n"
            "        (gIntroSceneState == 3) &&\n"
            "        (D_8029A00C_63D6AC == 0) &&\n"
            "        (D_8029A020_63D6C0 == 0)) {\n",
            '#include "common.h"\n',
            "void render_title_screen_frame(FrameContext *arg0) {\n",
            "#undef D_8029A024_63D6C4\n",
        )
        for anchor in anchors:
            self.assertEqual(raw.count(anchor), 1, anchor)
            drifted = raw.replace(anchor, "DRIFTED_ANCHOR\n", 1)
            with self.assertRaises((SystemExit, ValueError), msg=anchor):
                self.stager.transform_scene_observe_overlay1(drifted)

    def test_overlay2_transform_injects_read_only_entry_observation(self):
        self.assertTrue(hasattr(self.stager, "transform_scene_observe_overlay2"))
        raw = (PIN / "src.us" / "overlay2_6A6500.c").read_text(
            encoding="utf-8", errors="replace")
        staged = self.stager.transform_scene_observe_overlay2(raw)
        self.assertIn('#include "sssvnx_scene_observe.h"', staged)
        self.assertIn("sssv_native_scene_observe_overlay2(", staged)
        call = staged.index("sssv_native_scene_observe_overlay2(")
        self.assertLess(call, staged.index("if (gInitialisationState != 0) {"))
        inserted = assert_insertions_only(self, raw, staged)
        self.assertTrue(inserted)
        inserted = [text.strip() for text in inserted if text.strip()]
        # Only observer locals (sssvObs*) are assigned by inserted lines, plus
        # the exact read-only publisher call arguments.
        for line in inserted:
            match = re.match(r"([A-Za-z_][A-Za-z0-9_]*)\s*=", line)
            if match:
                self.assertTrue(match.group(1).startswith("sssvObs"), line)
        self.assertIn("unsigned int sssvObsMenuFlow = (unsigned int)gOverlayMenuState.unk29;", inserted)
        self.assertIn("int sssvObsMenuScreen = (int)gOverlayMenuState.unk18;", inserted)
        self.assertIn("int sssvObsMenuAnim = (int)gOverlayMenuState.unk1A;", inserted)
        self.assertIn("unsigned int sssvObsMenuSub = (unsigned int)D_803F7DA8.unk2F;", inserted)
        self.assertIn("unsigned int sssvObsMenuChoice = (unsigned int)D_803F7DA8.unk30;", inserted)
        self.assertIn("unsigned int sssvObsBank = (unsigned int)D_803F7DA8.bank;", inserted)
        self.assertIn("int sssvObsCurLevel = (int)D_803F7DA8.currentLevel;", inserted)
        self.assertIn("unsigned int sssvObsLevelReady = (unsigned int)D_803F2D50.ready;", inserted)
        self.assertIn("int sssvObsLoadedLevel = (int)D_80204280;", inserted)
        self.assertIn("unsigned int sssvObsAnimals = (unsigned int)gNumAnimalsInLevel;", inserted)
        self.assertIn("unsigned int sssvObsPlayerOk = 0u;", inserted)
        self.assertIn("int sssvObsPlayerId = (int)gCurrentAnimalId;", inserted)
        self.assertIn(
            "unsigned int sssvObsPad = (unsigned int)(gControllerInput != NULL ? gControllerInput->button : 0);",
            inserted)
        self.assertIn("unsigned int sssvObsGameA = (unsigned int)gAnimalState.curAButton;", inserted)
        self.assertIn("unsigned int sssvObsGameB = (unsigned int)gAnimalState.curBButton;", inserted)
        self.assertIn("unsigned int sssvObsGameLr = (unsigned int)gAnimalState.curLRTrigger;", inserted)
        self.assertIn("int sssvObsStickX = (int)gAnimalState.stickX;", inserted)
        self.assertIn("int sssvObsStickY = (int)gAnimalState.stickY;", inserted)
        self.assertIn("unsigned int sssvObsGameplayTick = (unsigned int)gGameplayTick;", inserted)
        self.assertIn("unsigned int sssvObsTasks = (unsigned int)gTasksCompleted;", inserted)
        self.assertIn("unsigned int sssvObsPowercells = (unsigned int)gGameState.powercells;", inserted)
        self.assertIn("unsigned int sssvObsObjects = (unsigned int)D_801E9EB8.used;", inserted)
        self.assertIn("unsigned int sssvObsParticles = 0u;", inserted)
        self.assertIn("unsigned int sssvObsParticleIndex = 0u;", inserted)
        self.assertIn("extern struct084 D_803D6120;", inserted)
        self.assertIn(
            "if ((gNumAnimalsInLevel > 0) && (gCurrentAnimalIndex >= 0) && (gCurrentAnimalIndex < 50) && (gAnimalState.animals[gCurrentAnimalIndex].animal != NULL)) {",
            inserted)
        self.assertIn(
            "for (sssvObsParticleIndex = 0u; sssvObsParticleIndex < 255u; ++sssvObsParticleIndex) {",
            inserted)
        self.assertIn(
            "if (D_803D6120.particles[sssvObsParticleIndex].unk18 != 0) {",
            inserted)
        self.assertIn("sssvObsParticles++;", inserted)
        self.assertIn("Animal *sssvObsPlayer = gAnimalState.animals[gCurrentAnimalIndex].animal;", inserted)
        self.assertIn("sssvObsPlayerOk = 1u;", inserted)
        self.assertIn("sssvObsPlayerX = (int)sssvObsPlayer->position.xPos.h;", inserted)
        self.assertIn("sssvObsPlayerY = (int)sssvObsPlayer->position.yPos.h;", inserted)
        self.assertIn("sssvObsPlayerZ = (int)sssvObsPlayer->position.zPos.h;", inserted)
        self.assertIn("sssvObsPlayerHeading = (int)sssvObsPlayer->heading;", inserted)
        self.assertIn("sssvObsPlayerHealth = (int)sssvObsPlayer->Info.health;", inserted)
        self.assertIn("sssvObsPlayerMove = (unsigned int)sssvObsPlayer->movementState;", inserted)
        self.assertIn("sssvObsPlayerState = (unsigned int)sssvObsPlayer->state;", inserted)
        self.assertIn("sssvObsPlayerCanMove = (unsigned int)(sssvObsPlayer->unk4A == 0);", inserted)
        # The publisher call carries the existing fields followed by the
        # session-43 menu/gameplay/input fields in exact order.
        for arg in ("sssvObsMenuFlow,", "sssvObsMenuScreen,", "sssvObsMenuAnim,",
                    "sssvObsMenuSub,", "sssvObsMenuChoice,", "sssvObsBank,",
                    "sssvObsCurLevel,", "sssvObsLevelReady,", "sssvObsLoadedLevel,",
                    "sssvObsAnimals,", "sssvObsPlayerOk,", "sssvObsPlayerId,",
                    "sssvObsPlayerX,", "sssvObsPlayerY,", "sssvObsPlayerZ,",
                    "sssvObsPlayerHeading,", "sssvObsPlayerHealth,",
                    "sssvObsPlayerMove,", "sssvObsPlayerState,",
                    "sssvObsPlayerCanMove,", "sssvObsPad,", "sssvObsGameA,",
                    "sssvObsGameB,", "sssvObsGameLr,", "sssvObsGameDpad,",
                    "sssvObsStickX,", "sssvObsStickY,", "sssvObsGameplayTick,",
                    "sssvObsTasks,", "sssvObsPowercells,",
                    "sssvObsObjects,", "sssvObsParticles,",
                    "sssvObsFadeState,", "sssvObsFadeId,",
                    "sssvObsFadeStep,", "sssvObsFadeTimer,",
                    "sssvObsCamId,", "sssvObsCamMode,",
                    "sssvObsCamArea,", "sssvObsCamCell,",
                    "sssvObsCamX,", "sssvObsCamY,", "sssvObsCamZ,",
                    "sssvObsCamMask,", "sssvObsXluEnabled,",
                    "sssvObsXluDl,", "sssvObsParticles35,",
                    "sssvObsParticlesOther,", "sssvObsParticleIds0,",
                    "sssvObsParticleIds1,", "sssvObsParticleIds2,",
                    "sssvObsParticleIds3,", "sssvObsP35Red,",
                    "sssvObsP35Green,", "sssvObsP35Blue,",
                    "sssvObsP35Other,", "sssvObsP35EnvBad);"):
            self.assertIn(arg, staged)
        self.assertIn(
            "unsigned int sssvObsFadeState = (unsigned int)gScreenTransition.unk0;",
            inserted)
        self.assertIn(
            "if (gWorldCellTranslucentEnabled[sssvObsCellX][sssvObsCellZ] == 1) {",
            inserted)
        self.assertIn(
            "if (gWorldCellTranslucentDisplayLists[sssvObsCellX][sssvObsCellZ] != NULL) {",
            inserted)
        self.assertIn(
            "if (D_803D6120.particles[sssvObsParticleIndex].id == 0x23) {",
            inserted)
        # The original game functions are not reassigned by the transform.
        assignments = set(re.findall(r"(sssvObs[A-Za-z0-9_]+)\s*=", "\n".join(inserted)))
        self.assertTrue(assignments)
        self.assertTrue(all(name.startswith("sssvObs") for name in assignments))
        drifted = raw.replace(
            "void func_80294E50_6A6500(void) {\n    s16 width;\n",
            "void func_80294E50_6A6500(void) {\n    s16 width = 0;\n",
            1)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_scene_observe_overlay2(drifted)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_scene_observe_overlay2(staged)
        # Computed observer snippets: camera guard, cell mask shifts, particle
        # ID bitmask ranges and ID35 color/env classification.
        for snippet in (
            "if ((gCameraId >= 0) && (gCameraId < 2)) {",
            "sssvObsCamMode = (int)gCameras[gCameraId].cameraMode;",
            "for (sssvObsCellZ = 0; sssvObsCellZ < 6; ++sssvObsCellZ) {",
            "for (sssvObsCellX = 0; sssvObsCellX < 4; ++sssvObsCellX) {",
            "if ((gCameraVisibilityMask[sssvObsCellZ] & (1u << sssvObsCellX)) != 0u) {",
            "sssvObsCamMask |= 1u << (sssvObsCellZ * 4 + sssvObsCellX);",
            "sssvObsXluEnabled |= 1u << (sssvObsCellZ * 4 + sssvObsCellX);",
            "sssvObsXluDl |= 1u << (sssvObsCellZ * 4 + sssvObsCellX);",
            "if (D_803D6120.particles[sssvObsParticleIndex].id < 32) {",
            "sssvObsParticleIds0 |= 1u << (unsigned int)D_803D6120.particles[sssvObsParticleIndex].id;",
            "sssvObsParticleIds3 |= 1u << ((unsigned int)D_803D6120.particles[sssvObsParticleIndex].id - 96u);",
            "if (D_803D6120.particles[sssvObsParticleIndex].id == 0x23) {",
            "if ((sssvObsColorR >= 24u) && (sssvObsColorG <= 8u) && (sssvObsColorB <= 8u)) {",
            "if (D_803D6120.particles[sssvObsParticleIndex].envColor != D_803D6120.particles[sssvObsParticleIndex].primaryColor) {",
            "sssvObsP35EnvBad++;",
        ):
            self.assertIn(snippet, inserted)
        # Exact publisher call argument order.
        publisher = re.search(
            r"    sssv_native_scene_observe_overlay2\(\n(.*?)\);\n",
            staged, re.S)
        self.assertIsNotNone(publisher)
        args = [line.strip().rstrip(",").rstrip(");")
                for line in publisher.group(1).splitlines()]
        self.assertEqual(args, [
            "(const void *)gFrameContextPtr->framebuffer",
            "(unsigned int)gGameState.level", "(unsigned int)gOverlayState",
            "(unsigned int)D_80152E90", "(unsigned int)gLevelProgress",
            "(unsigned int)gInputMode", "(unsigned int)gAttractModeState",
            "(unsigned int)gCameraUiState",
            "(unsigned int)gOverlayMenuState.unk0",
            "(unsigned int)gInitialisationState",
            "(unsigned int)D_803C0426", "sssvObsMenuFlow",
            "sssvObsMenuScreen", "sssvObsMenuAnim", "sssvObsMenuSub",
            "sssvObsMenuChoice", "sssvObsBank", "sssvObsCurLevel",
            "sssvObsLevelReady", "sssvObsLoadedLevel", "sssvObsAnimals",
            "sssvObsPlayerOk", "sssvObsPlayerId", "sssvObsPlayerX",
            "sssvObsPlayerY", "sssvObsPlayerZ", "sssvObsPlayerHeading",
            "sssvObsPlayerHealth", "sssvObsPlayerMove",
            "sssvObsPlayerState", "sssvObsPlayerCanMove", "sssvObsPad",
            "sssvObsGameA", "sssvObsGameB", "sssvObsGameLr",
            "sssvObsGameDpad", "sssvObsStickX", "sssvObsStickY",
            "sssvObsGameplayTick", "sssvObsTasks", "sssvObsPowercells",
            "sssvObsObjects", "sssvObsParticles", "sssvObsFadeState",
            "sssvObsFadeId", "sssvObsFadeStep", "sssvObsFadeTimer",
            "sssvObsCamId", "sssvObsCamMode", "sssvObsCamArea",
            "sssvObsCamCell", "sssvObsCamX", "sssvObsCamY", "sssvObsCamZ",
            "sssvObsCamMask", "sssvObsXluEnabled", "sssvObsXluDl",
            "sssvObsParticles35", "sssvObsParticlesOther",
            "sssvObsParticleIds0", "sssvObsParticleIds1",
            "sssvObsParticleIds2", "sssvObsParticleIds3", "sssvObsP35Red",
            "sssvObsP35Green", "sssvObsP35Blue", "sssvObsP35Other",
            "sssvObsP35EnvBad",
        ])

    def test_thread7_begin_frame_transform_is_production_and_exact(self):
        self.assertTrue(hasattr(self.stager, "TRANSFORM_THREAD6_BEGIN_FRAME_ANCHOR"))
        raw = (PIN / "src.us" / "core" / "thread6.c").read_text(
            encoding="utf-8", errors="replace")
        self.assertIn(self.stager.TRANSFORM_THREAD6_BEGIN_FRAME_ANCHOR, raw)
        staged = self.stager.transform_thread6_production_scene(raw) \
            if hasattr(self.stager, "transform_thread6_production_scene") else ""
        self.assertTrue(staged, "thread6 production scene transform missing")
        call = "sssv_native_scene_begin_frame((const void *)gFrameContextPtr->framebuffer);"
        self.assertIn(call, staged)
        anchor = staged.index("        gFrameContextPtr = temp_a0;\n")
        after = staged[anchor:]
        self.assertIn(call, after)
        self.assertLess(after.index(call), after.index("if (D_80152E9C == 0) {"))
        inserted = assert_insertions_only(self, raw, staged)
        self.assertEqual(
            [line.strip() for line in inserted if line.strip()],
            ["extern void sssv_native_scene_begin_frame(const void *framebuffer);",
             call])
        pair = "        gFrameContextPtr = temp_a0;\n        if (D_80152E9C == 0) {\n"
        self.assertEqual(raw.count(pair), 1)
        self.assertEqual(raw.count("        gFrameContextPtr = temp_a0;\n"), 1)
        self.assertGreaterEqual(raw.count("        if (D_80152E9C == 0) {\n"), 1)
        for drifted in (
                raw.replace("        gFrameContextPtr = temp_a0;\n",
                            "DRIFTED_ANCHOR\n", 1),
                raw.replace(pair,
                            "        gFrameContextPtr = temp_a0;\n"
                            "        if (D_80152E9C != 0) {\n", 1)):
            with self.assertRaises((SystemExit, ValueError)):
                self.stager.transform_thread6_production_scene(drifted)

    def test_production_and_diagnostic_staging_outputs(self):
        tests_dir = REPO / "out" / "native" / "tests"
        tests_dir.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="scene_stage_", dir=tests_dir) as tmp:
            root = Path(tmp)
            prod = root / "prod"
            proc = run_stage(["--overlay2-linked"], prod)
            self.assertEqual(proc.returncode, 0, proc.stdout)
            self.assertIn("SSSV_NATIVE_STAGE", proc.stdout)
            self.assertTrue((prod / "include" / "sssvnx_scene_observe.h").is_file())
            ov1 = (prod / "src.us" / "overlay1_6384F0.c").read_text(
                encoding="utf-8", errors="replace")
            ov2_path = prod / "src.us" / "overlay2_6A6500.c"
            self.assertTrue(ov2_path.is_file(), "overlay2 production staging missing")
            ov2 = ov2_path.read_text(encoding="utf-8", errors="replace")
            t6 = (prod / "src.us" / "core" / "thread6.c").read_text(
                encoding="utf-8", errors="replace")
            self.assertIn("sssv_native_scene_observe_overlay1(", ov1)
            self.assertIn("sssv_native_scene_observe_overlay2(", ov2)
            self.assertIn("sssv_native_scene_begin_frame(", t6)
            for text in (ov1, ov2, t6):
                self.assertNotIn("SSSV_DIAG_STAGE_GUEST", text)
                self.assertNotIn("sssvnx_guest_diag.h", text)
            manifest = json.loads((prod / "manifest.json").read_text())
            self.assertIn("src.us/overlay2_6A6500.c", manifest["code_files"])
            self.assertIn("src.us/overlay1_6384F0.c", manifest["code_files"])
            self.assertIn("src.us/core/thread6.c", manifest["code_files"])

            diag = root / "diag"
            proc = run_stage(["--overlay2-linked", "--diagnostic"], diag)
            self.assertEqual(proc.returncode, 0, proc.stdout)
            dov1 = (diag / "src.us" / "overlay1_6384F0.c").read_text(
                encoding="utf-8", errors="replace")
            dov2 = (diag / "src.us" / "overlay2_6A6500.c").read_text(
                encoding="utf-8", errors="replace")
            dt6 = (diag / "src.us" / "core" / "thread6.c").read_text(
                encoding="utf-8", errors="replace")
            self.assertIn("sssv_native_scene_observe_overlay1(", dov1)
            self.assertIn("sssv_native_scene_observe_overlay2(", dov2)
            self.assertIn("sssv_native_scene_begin_frame(", dt6)
            self.assertIn("SSSV_DIAG_STAGE_GUEST_FRAME", dov2)
            self.assertIn("SSSV_DIAG_STAGE_GUEST_SYNC", dt6)


if __name__ == "__main__":
    unittest.main()
