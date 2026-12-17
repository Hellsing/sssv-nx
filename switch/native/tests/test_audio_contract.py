"""Host-only N07 audio contract and boundary probe tests (session 43).

The native route keeps the game AL synthesis layer disabled. These tests pin
that fail-closed boundary and exercise an original, read-only probe that
records the reuse-first audio inventory: the existing libultraship PCM bridge,
the missing CPU-side AL executor/RSP aspMain microcode, the MIPS big-endian
archive and SGI proprietary headers, and the 32000 Hz game / 44100 Hz SDL
sample-rate mismatch. No game or SDK audio code is executed or enabled.
"""

from __future__ import annotations

import importlib.util
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
PROBE_PATH = REPO / "tools" / "m04" / "audio_contract_probe.py"
SSSV_PIN = REPO.parent / "sssv-native" / "sssv"
LUS_PIN = REPO.parent / "sssv-native" / "libultraship-nx-fork"
STAGE = REPO / "switch" / "native" / "tools" / "stage_game_sources.py"
AL_STUBS = REPO / "switch" / "native" / "src" / "al_stubs.c"


def load_probe():
    if not PROBE_PATH.is_file():
        raise ModuleNotFoundError(str(PROBE_PATH))
    spec = importlib.util.spec_from_file_location(
        "audio_contract_probe", PROBE_PATH)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class AudioContractProbeTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.probe = load_probe()

    def test_comment_stripping_ignores_disabled_al_calls(self):
        text = (
            "void live(void) { alSeqpStop(NULL); }\n"
            "/* case X: alSynGetFXRef(seqp->drvr, 0, 0); */\n"
            "// alCSeqGetLoc(seq, &mark);\n"
            "void dead(void) { alCSeqGetLoc(seq, &mark); }\n"
        )
        calls = self.probe.extract_audio_symbols(text)
        self.assertEqual(calls, ["alCSeqGetLoc", "alSeqpStop"])

    def test_symbol_boundary_reports_missing_synth_symbol_as_negative_control(self):
        game = {
            "core/audiomgr.c": (
                "void f(void) { alSeqpStop(NULL); alAudioFrame(a, b, c, d); "
                "alHeapAlloc(hp, 1, 4); }\n"
            ),
            "libultra/audio/csplayer.c": (
                "void alCSPNew(ALCSPlayer *p, ALSeqpConfig *c) {}\n"
            ),
        }
        stubs = ("void alSeqpStop(ALSeqPlayer* p) {}\n"
                 "void* alHeapDBAlloc(u8* f, s32 l, ALHeap* h, s32 n, s32 s) {}\n")
        report = self.probe.analyze_symbol_boundary(game, stubs)
        self.assertTrue(report["ok"] is False)
        self.assertIn("alAudioFrame", report["missing"])
        self.assertIn("alCSPNew", report["game_defined"])
        # alHeapAlloc is a libaudio macro expanding to alHeapDBAlloc.
        self.assertNotIn("alHeapAlloc", report["missing"])
        ok_report = self.probe.analyze_symbol_boundary(
            {"game.c": "void f(void) { alSeqpStop(NULL); }\n"}, stubs)
        self.assertTrue(ok_report["ok"], ok_report)
        self.assertEqual(ok_report["missing"], [])

    def test_proprietary_header_detection_and_negative_control(self):
        sgi = (
            "/*====================================================================\n"
            " * libaudio.h\n"
            " * Copyright 1993, Silicon Graphics, Inc.\n"
            " * This is UNPUBLISHED PROPRIETARY SOURCE CODE of Silicon Graphics\n"
            " */\n"
        )
        mit = "/* SPDX-License-Identifier: MIT */\n"
        self.assertTrue(self.probe.scan_proprietary_header(sgi))
        self.assertFalse(self.probe.scan_proprietary_header(mit))

    def test_mips_be32_elf_detection_negative_controls(self):
        mips_be = (b"\x7fELF\x01\x02\x01" + b"\x00" * 11 +
                   (8).to_bytes(2, "big") + b"\x00" * 40)
        # EI_CLASS=2 (64-bit)
        elf64 = bytearray(mips_be)
        elf64[4] = 2
        # EI_DATA=1 (little-endian)
        le = bytearray(mips_be)
        le[5] = 1
        # e_machine=62 (x86-64)
        other = bytearray(mips_be)
        other[18:20] = (62).to_bytes(2, "big")
        self.assertTrue(self.probe.is_mips_be32_elf(bytes(mips_be)))
        self.assertFalse(self.probe.is_mips_be32_elf(bytes(elf64)))
        self.assertFalse(self.probe.is_mips_be32_elf(bytes(le)))
        self.assertFalse(self.probe.is_mips_be32_elf(bytes(other)))
        self.assertFalse(self.probe.is_mips_be32_elf(b"not an elf"))

    def test_pcm_contract_flags_missing_bridge_and_rate_mismatch(self):
        game = (
            "synConfig.outputRate = osAiSetFrequency(32000);\n"
            "osAiSetNextBuffer(lastInfo->data, lastInfo->frameSamples<<2);\n"
            "samplesLeft = osAiGetLength() >> 2;\n"
        )
        header = "void AudioPlayerPlayFrame(const uint8_t* buf, size_t len);\n"
        bridge = ("void AudioPlayerPlayFrame(const uint8_t* buf, size_t len) {\n"
                  " audio->Play(buf, len);\n}\n")
        player_cpp = "void AudioPlayer::Play(const uint8_t* buf, size_t len) { DoPlay(buf, len); }\n"
        player_h = ("struct AudioSettings { int32_t SampleRate = 44100; "
                    "int32_t SampleLength = 1024; int32_t DesiredBuffered = 2480; "
                    "AudioChannelsSetting ChannelSetting = AudioChannelsSetting::audioStereo; };\n")
        sdl_cpp = ("bool SDLAudioPlayer::DoInit() { want.freq = this->GetSampleRate(); "
                   "want.format = AUDIO_S16SYS; want.channels = mNumChannels; }\n"
                   "void SDLAudioPlayer::DoPlay(const uint8_t* buf, size_t len) { "
                   "if (Buffered() < 6000) { SDL_QueueAudio(mDevice, buf, len); } }\n")
        os_cpp = ("uint32_t osAiGetLength() { // TODO: Implement\n return 0; }\n"
                  "int32_t osAiSetNextBuffer(void* b, size_t l) { // TODO: Implement\n return 0; }\n")
        report = self.probe.analyze_pcm_contract(
            game_text=game, bridge_header=header, bridge_source=bridge,
            player_cpp=player_cpp, player_h=player_h, sdl_cpp=sdl_cpp,
            os_cpp=os_cpp)
        self.assertTrue(report["ok"], report)
        self.assertEqual(report["game_output_rate_hz"], 32000)
        self.assertEqual(report["sdk_default_rate_hz"], 44100)
        self.assertTrue(report["resample_required"])
        self.assertFalse(report["ai_timing_implemented"])
        broken = self.probe.analyze_pcm_contract(
            game_text=game, bridge_header="/* bridge removed */",
            bridge_source="/* bridge removed */", player_cpp=player_cpp,
            player_h=player_h, sdl_cpp=sdl_cpp, os_cpp=os_cpp)
        self.assertFalse(broken["ok"])
        self.assertFalse(broken["bridge_declared"])
        self.assertFalse(broken["bridge_defined"])

    def test_audio_disabled_boundary_is_pinned_in_repo(self):
        stage = STAGE.read_text(encoding="utf-8")
        stubs = AL_STUBS.read_text(encoding="utf-8")
        self.assertIn("initialise_audio((s32 *)&D_80286328);", stage)
        self.assertIn("SSSV_NATIVE audio=disabled reason=n07-deferred", stage)
        self.assertIn("gAudioInitialized == 0", stage)
        for fatal in ("alInit", "alBnkfNew", "alSeqFileNew", "alAudioFrame"):
            self.assertIn(f'AUDIO_UNEXPECTED("{fatal}")', stubs)
        self.assertNotIn("AUDIO_UNEXPECTED(\"alSeqpStop\")", stubs)

    def test_actual_pin_probe_contract(self):
        if not (SSSV_PIN / "src.us" / "core" / "audiomgr.c").is_file():
            self.skipTest("pinned sssv checkout not present")
        if not (LUS_PIN / "src" / "libultraship" / "bridge" / "audiobridge.cpp").is_file():
            self.skipTest("pinned libultraship-nx fork not present")
        report = self.probe.run_probe(REPO, SSSV_PIN, LUS_PIN)
        self.assertTrue(report["ok"], report)
        self.assertTrue(report["audio_disabled"]["initialise_call_removed"])
        self.assertFalse(report["audio_disabled"]["synth_stub_fatal_missing"])
        self.assertTrue(report["licensing"]["libaudio_header_proprietary"])
        self.assertTrue(report["archive"]["all_audio_members_mips_be32"])
        self.assertGreaterEqual(report["archive"]["audio_member_count"], 10)
        self.assertEqual(report["pcm"]["game_output_rate_hz"], 32000)
        self.assertEqual(report["pcm"]["sdk_default_rate_hz"], 44100)
        self.assertTrue(report["pcm"]["resample_required"])
        self.assertTrue(report["pcm"]["bridge_declared"])
        self.assertTrue(report["pcm"]["bridge_defined"])
        self.assertIn("alAudioFrame", report["stubs"]["fatal"])
        self.assertIn("alCSPNew", report["symbols"]["game_defined"])


if __name__ == "__main__":
    unittest.main()
