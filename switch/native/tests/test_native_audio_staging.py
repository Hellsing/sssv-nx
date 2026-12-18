"""Tests for the opt-in --native-audio staging transforms (Session 54).

The default staging path keeps original game audio disabled. With
--native-audio the stager keeps the original thread-6 initialise_audio call
and adds only the LP64/big-endian sequence-file adaptations required by the
native AL runtime. These tests pin the exact anchors and fail-closed drift
handling. No ROM or console data is used.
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
