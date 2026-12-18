"""Tests for the opt-in --native-audio staging transforms (Sessions 54-55).

The default staging path keeps original game audio disabled. With
--native-audio the stager keeps the original thread-6 initialise_audio call,
adds the LP64/big-endian sequence-file adaptations required by the native AL
runtime, and inserts bounded read-only SFX request/allocation/rejection/expiry
diagnostic hooks (no game state or playback arguments are changed). These
tests pin the exact anchors and fail-closed drift handling. No ROM or console
data is used.
"""

from __future__ import annotations

import importlib.util
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
PIN = REPO.parent / "sssv-native" / "sssv"


def load_stager():
    spec = importlib.util.spec_from_file_location(
        "stage_game_sources_native_audio_test",
        TOOLS / "stage_game_sources.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


AUDIOMGR_SAMPLE = (
    '#include "sssvnx_address_model.h"\n'
    "void f(void) {\n"
    "    tmp = (D_80286308->seqCount << 3) + 4;\n"
    "    maxSeqArrayLen = (D_80286308->seqCount << 3) + 4;\n"
    "    offset = D_8028630C->seqArray[seqArrayIndex].offset;\n"
    "    dma_read(offset, D_80286314[destIndex], length);\n"
    "}\n"
    "void play_sound_effect(s16 id, s16 arg1, s16 volume, f32 pitch, u8 pan) {\n"
    "    if (id != SFX_INVALID) {\n"
    "        sound.unk0 = D_80154C4C[id];\n"
    "        sound.sndID = id;\n"
    "        sound.sndArrayIndex = arg1;\n"
    "    }\n"
    "}\n"
    "void func_80132F70(s16 id, s16 volume) {\n"
    "    if (id != SFX_INVALID) {\n"
    "        sp50.unk0 = D_80154C4C[id];\n"
    "        sp50.sndID = id;\n"
    "        sp50.unk14 = 0;\n"
    "        sp50.sndPitch = D_801546E8[id];\n"
    "        if (!(sp50.sndPitch > 2.0f)) {\n"
    "            sp50.object = NULL;\n"
    "            func_80132174(sp50, &D_8028631C, &D_80286320);\n"
    "        }\n"
    "    }\n"
    "}\n"
    "void func_801328F8(void) {\n"
    "            sound->sndSlot = alSndpAllocate(D_80286310, inst->soundArray[sound->sndArrayIndex]);\n"
    "            if (sound->sndSlot >= 0) {\n"
    "                alSndpSetVol(D_80286310, volume);\n"
    "                alSndpSetFXMix(D_80286310, D_80155178);\n"
    "                alSndpPlay(D_80286310);\n"
    "                sound->sndState = 9;\n"
    "            }\n"
    "}\n"
    "void func_80132474(void) {\n"
    "            if ((D_80241D0E - snd->unk10) >= 16) {\n"
    "                func_801322EC(snd, &D_8028631C, &D_80286320);\n"
    "                goto start;\n"
    "            }\n"
    "}\n"
    "void func_80132D84(void) {\n"
    "                if (((D_80241D0E - snd->unk20) & 0xFFFF) >= 7) {\n"
    "                    if (alSndpGetState(sndp) == 0) {\n"
    "                        alSndpDeallocate(sndp, snd->sndSlot);\n"
    "                        func_801322EC(snd, &D_8028631C, &D_80286320);\n"
    "                    }\n"
    "                }\n"
    "}\n"
)


class NativeAudioStagingTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stager = load_stager()

    def test_audiomgr_transform_adds_only_native_audio_adaptations(self):
        out = self.stager.transform_audio_native_audiomgr(AUDIOMGR_SAMPLE)
        self.assertIn('#include "sssvnx_audio_hooks.h"\n', out)
        self.assertIn(
            "tmp = (s32)sssvnx_audio_seqfile_size("
            "sssvnx_audio_seqfile_count(_alSeqFileSegmentRomStart));", out)
        self.assertIn(
            "maxSeqArrayLen = (s16)sssvnx_audio_seqfile_dma_bytes("
            "sssvnx_audio_seqfile_count(_alSeqFileSegmentRomStart));", out)
        self.assertIn(
            "offset = (s32)(uintptr_t)D_8028630C->seqArray[seqArrayIndex].offset;",
            out)
        self.assertIn(
            "dma_read(offset, D_80286314[destIndex], length);\n"
            "    sssv_audio_register_sequence(D_80286314[destIndex], (u32)length);\n",
            out)
        # Original allocation / DMA lines must not survive alongside the
        # native replacements.
        self.assertNotIn("D_80286308->seqCount << 3", out)
        self.assertNotIn(
            "offset = D_8028630C->seqArray[seqArrayIndex].offset;", out)
        self.assertIn(
            "sssv_audio_note_sfx_request((s32)id, (s32)volume, pitch, (s32)pan);",
            out)
        self.assertIn(
            "sssv_audio_note_sfx_request((s32)id, (s32)volume, D_801546E8[id], 0x40);",
            out)
        self.assertIn(
            "        if (sp50.sndPitch > 2.0f) {\n"
            '            sssv_audio_note_sfx_rejected((s32)id, "pitch-range");\n'
            "        } else {\n"
            "            sp50.object = NULL;\n",
            out)
        self.assertNotIn("if (!(sp50.sndPitch > 2.0f)) {", out)
        self.assertIn(
            'sssv_audio_note_sfx_rejected((s32)sound->sndID, "sndp-allocate");',
            out)
        self.assertIn(
            "                alSndpPlay(D_80286310);\n"
            "                sssv_audio_note_sfx_allocated((s32)sound->sndID, (s32)volume, sound->sndPitch);\n",
            out)
        self.assertIn(
            "sssv_audio_note_sfx_expired((s32)snd->sndID);", out)
        self.assertIn(
            'sssv_audio_note_sfx_rejected((s32)snd->sndID, "not-started-7ticks");',
            out)
        # Diagnostics must not alter the original playback arguments or guards.
        self.assertIn("alSndpPlay(D_80286310);", out)
        self.assertIn("goto start;", out)
        # Each diagnostic hook is inserted exactly once (play_sound_effect and
        # func_80132F70 both emit one request hook).
        self.assertEqual(out.count("sssv_audio_note_sfx_request("), 2)
        self.assertEqual(out.count("sssv_audio_note_sfx_allocated("), 1)
        self.assertEqual(out.count("sssv_audio_note_sfx_rejected("), 3)
        self.assertEqual(out.count("sssv_audio_note_sfx_expired("), 1)
        self.assertEqual(out.count("if (id != SFX_INVALID) {"), 2)

    def test_audiomgr_transform_fails_closed_on_anchor_drift(self):
        with self.assertRaises(SystemExit):
            self.stager.transform_audio_native_audiomgr("void f(void) {}\n")
        drifted = AUDIOMGR_SAMPLE.replace(
            "    offset = D_8028630C->seqArray[seqArrayIndex].offset;",
            "    offset = 0;")
        with self.assertRaises(SystemExit):
            self.stager.transform_audio_native_audiomgr(drifted)

    def test_audiomgr_transform_rejects_duplicate_semantic_anchors(self):
        duplicated = AUDIOMGR_SAMPLE.replace(
            "    offset = D_8028630C->seqArray[seqArrayIndex].offset;",
            "    offset = D_8028630C->seqArray[seqArrayIndex].offset;\n"
            "    offset = D_8028630C->seqArray[seqArrayIndex].offset;")
        with self.assertRaises(SystemExit):
            self.stager.transform_audio_native_audiomgr(duplicated)

    def test_audio_initialise_statement_modes(self):
        disabled = self.stager.audio_initialise_statement(False)
        self.assertIn("SSSV_NATIVE audio=disabled reason=n07-deferred", disabled)
        self.assertNotIn("audio=enabled", disabled)
        self.assertNotIn("initialise_audio((s32 *)&D_80286328);", disabled)
        enabled = self.stager.audio_initialise_statement(True)
        self.assertIn("initialise_audio((s32 *)&D_80286328);", enabled)
        self.assertIn("SSSV_NATIVE audio=enabled engine=native-2.0i", enabled)
        self.assertNotIn("audio=disabled", enabled)

    def test_stager_wires_native_audio_flag_and_manifest(self):
        text = (TOOLS / "stage_game_sources.py").read_text(encoding="utf-8")
        self.assertIn('parser.add_argument("--native-audio"', text)
        self.assertIn("if args.native_audio:", text)
        self.assertIn(
            'patch_staged_text("core/audiomgr.c", '
            'transform_audio_native_audiomgr)', text)
        self.assertIn('"native_audio": bool(args.native_audio)', text)
        self.assertIn("audio_initialise_statement(args.native_audio)", text)

    def test_pinned_sources_satisfy_audio_transform_anchors(self):
        audiomgr = PIN / "src.us" / "core" / "audiomgr.c"
        thread6 = PIN / "src.us" / "core" / "thread6.c"
        if not audiomgr.is_file() or not thread6.is_file():
            self.skipTest("pinned sssv checkout not present")
        pinned = audiomgr.read_text(encoding="utf-8")
        # The stager adds the native address-model include before this
        # audio-specific pass; mirror that ordering for the pinned check.
        pinned = pinned.replace(
            '#include "simple.h"\n',
            '#include "simple.h"\n#include "sssvnx_address_model.h"\n', 1)
        out = self.stager.transform_audio_native_audiomgr(pinned)
        self.assertIn("sssv_audio_register_sequence(", out)
        self.assertIn(
            "initialise_audio((s32 *)&D_80286328);",
            thread6.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
