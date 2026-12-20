"""Host-only N07 audio contract and boundary probe tests (session 43).

The default native route keeps the game AL synthesis layer disabled; session
54 adds checks for the strictly opt-in SSSVNX_NATIVE_AUDIO candidate. These
tests pin the disabled boundary and exercise an original, read-only probe that
records the reuse-first audio inventory: the existing libultraship PCM bridge,
the missing CPU-side AL executor/RSP aspMain microcode, the MIPS big-endian
archive and SGI proprietary headers, the 32000 Hz game / 44100 Hz SDL
sample-rate mismatch, and the opt-in native-audio infrastructure. No game or
SDK audio code is executed by these tests.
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
            "native/audio_al_csplayer.c": (
                "void alCSPNew(ALCSPlayer *p, ALSeqpConfig *c) {}\n"
            ),
        }
        stubs = ("void alSeqpStop(ALSeqPlayer* p) {}\n"
                 "void* alHeapDBAlloc(u8* f, s32 l, ALHeap* h, s32 n, s32 s) {}\n")
        report = self.probe.analyze_symbol_boundary(game, stubs)
        self.assertTrue(report["ok"] is False)
        self.assertIn("alAudioFrame", report["missing"])
        self.assertIn("alCSPNew", report["game_defined"])
        self.assertEqual(report["sources"],
                         ["core/audiomgr.c", "native/audio_al_csplayer.c"])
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

    def _native_audio_inputs(self):
        def read(rel):
            return (REPO / rel).read_text(encoding="utf-8")
        return {
            "stage_text": read("switch/native/tools/stage_game_sources.py"),
            "cmake_text": read("switch/native/CMakeLists.txt"),
            "bridge_text": read("switch/native/src/audio_bridge.cpp"),
            "ai_text": read("switch/native/src/audio_ai.c"),
            "extra_text": read("switch/native/src/libultra_native_extra.c"),
            "compat_text": read("switch/native/src/libultra_compat.c"),
            "lus_platform": read("switch/native/src/lus_platform.cpp"),
            "game_glue": read("switch/native/src/game_glue.cpp"),
            "build_ps1": read("switch/native/tools/build_native.ps1"),
        }

    def test_native_audio_enabled_infrastructure_detected(self):
        report = self.probe.analyze_native_audio_enabled(
            **self._native_audio_inputs())
        self.assertTrue(report["ok"], report)
        self.assertTrue(report["opt_in_default_off"])
        self.assertEqual(report["requested_output_rate_hz"], 32000)
        self.assertEqual(report["requested_channels"], 2)
        self.assertEqual(report["requested_format"], "s16-stereo-interleaved")
        # A harmless comment mentioning the forbidden filename must not trip
        # the source-list gate (comments are stripped before scanning).
        inputs = self._native_audio_inputs()
        inputs["cmake_text"] = inputs["cmake_text"].replace(
            "        src/audio_al_core.c\n",
            "        # note: proprietary csplayer.c is excluded\n"
            "        src/audio_al_core.c\n")
        comment_report = self.probe.analyze_native_audio_enabled(**inputs)
        self.assertTrue(comment_report["ok"], comment_report)

    def test_native_audio_enabled_negative_controls(self):
        cases = [
            ("cmake_option_default_off",
             "cmake_text",
             'stays the fallback)" OFF)',
             'stays the fallback)" ON)'),
            ("stage_disabled_preserved",
             "stage_text",
             "SSSV_NATIVE audio=disabled reason=n07-deferred",
             "SSSV_NATIVE audio=removed"),
            ("stage_audiomgr_transform",
             "stage_text",
             'patch_staged_text("core/audiomgr.c", '
             'transform_audio_native_audiomgr)',
             'patch_staged_text("core/audiomgr.c", None)'),
            ("cmake_audio_define",
             "cmake_text",
             "SSSVNX_NATIVE_AUDIO=1",
             "SSSVNX_NATIVE_AUDIO_DISABLED=1"),
            ("cmake_proprietary_absent",
             "cmake_text",
             "        src/audio_al_csplayer.c\n",
             "        src/audio_al_csplayer.c\n"
             "        ${SSSVNX_SSSV_SRC}/src.us/libultra/audio/csplayer.c\n"),
            ("cmake_proprietary_absent",
             "cmake_text",
             '    "${SSSVNX_SSSV_SRC}/src.us/core/audiomgr.c"\n)',
             '    "${SSSVNX_SSSV_SRC}/src.us/core/audiomgr.c"\n'
             '    "${SSSVNX_SSSV_SRC}/src.us/libultra/audio/csplayer.c"\n)'),
            ("cmake_runtime_sources",
             "cmake_text",
             "        src/audio_al_core.c\n",
             "        src/audio_al_core_moved.c\n"),
            ("cmake_bridge_source",
             "cmake_text",
             "    target_sources(sssvnx-native PRIVATE src/audio_bridge.cpp)",
             "    target_sources(sssvnx-native PRIVATE src/audio_bridge_moved.cpp)"),
            ("cmake_sdk_ai_rename",
             "cmake_text",
             "osAiSetNextBuffer=lus_osAiSetNextBuffer",
             "osAiSetNextBuffer=lus_removed"),
            ("cmake_stubs_excluded_when_audio",
             "cmake_text",
             "            src/audio_task.c\n        )\n    else()",
             "            src/audio_task.c\n        )\n    endif()\n    if(FALSE)"),
            ("bridge_uses_existing_sdk_pcm",
             "bridge_text",
             "AudioPlayerPlayFrame",
             "AudioPlayerRemoved"),
            ("bridge_queue_gate_and_ai_hooks",
             "bridge_text",
             "buffered_before >= 6000",
             "buffered_before >= 0"),
            ("lus_32000hz_stereo_settings",
             "lus_platform",
             "settings.SampleRate = 32000",
             "settings.SampleRate = 44100"),
            ("game_glue_wired",
             "game_glue",
             "sssv_audio_failed()",
             "sssv_audio_checked()"),
            ("scheduler_audio_routing",
             "compat_text",
             "sssv_native_audio_route",
             "sssv_native_audio_route_removed"),
            ("extra_osAiSetFrequency_guarded",
             "extra_text",
             "#if !defined(SSSVNX_NATIVE_AUDIO)",
             "#if 1"),
            ("build_script_flag",
             "build_ps1",
             "[switch]$NativeAudio",
             "[switch]$NoAudioFlag"),
        ]
        for check, key, old, new in cases:
            with self.subTest(check=check):
                inputs = self._native_audio_inputs()
                self.assertIn(old, inputs[key])
                inputs[key] = inputs[key].replace(old, new)
                report = self.probe.analyze_native_audio_enabled(**inputs)
                self.assertFalse(report["checks"][check], report)
                self.assertFalse(report["ok"])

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
        self.assertIn("alCSPNew", report["stubs"]["fatal"])
        self.assertEqual(report["symbols"]["sources"], ["core/audiomgr.c"])
        self.assertTrue(report["native_audio_enabled"]["ok"],
                        report["native_audio_enabled"])
        self.assertTrue(report["native_audio_enabled"]["opt_in_default_off"])
        self.assertEqual(
            report["native_audio_enabled"]["requested_output_rate_hz"], 32000)


if __name__ == "__main__":
    unittest.main()
