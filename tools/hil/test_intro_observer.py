"""Console-free tests for the Session 47 intro-only observer profile."""

from __future__ import annotations

import contextlib
import hashlib
import io
import json
import re
import tempfile
import unittest
from argparse import Namespace
from pathlib import Path
from unittest import mock

import hil_switch as hil
import observe_production as op
import production_run as pr

RUN_ID = "nxlink-20261217-s47-intro-test"


def scene(frame, seq=None, src=1, state=0, overlay_state=1, ctrl=1,
          tcnt=0, pwin=0, pdrawn=0, spin=0, nidx=0, timer=0, level=0,
          overlay_id=0, sprogress=0, input_mode=0, attract=0, camui=0,
          menu0=0, init=0, c0426=0, ready=0, pad=0, g00c=0, g020=0,
          pending=0):
    if seq is None:
        seq = frame - 1
    return (f"SSSV_NATIVE_SCENE_PRESENTED frame={frame} seq={seq} src={src} "
            f"state={state} overlay_state={overlay_state} ctrl={ctrl} "
            f"tcnt={tcnt} pwin={pwin} pdrawn={pdrawn} spin={spin} "
            f"nidx={nidx} timer={timer} level={level} overlay_id={overlay_id} "
            f"progress={sprogress} input_mode={input_mode} attract={attract} "
            f"camui={camui} menu0={menu0} init={init} c0426={c0426} "
            f"ready={ready} pad={pad} g00c={g00c} g020={g020} pending={pending}")


def intro(frame, seq=None, level=36, animals=8, objects=7, particles=0,
          pid=61, pstate=2, pmove=1, pcan=0, progress=24, tick=0,
          fade=0, fid=0, fstep=0, ftime=0, camid=0, cmode=0, carea=0,
          ccell=0, camx=0, camy=0, camz=0, cmask=0, xlu=0, xludl=0,
          p35=0, poth=0, pidm0=0, pidm1=0, pidm2=0, pidm3=0,
          p35r=0, p35g=0, p35b=0, p35o=0, p35envbad=0):
    if seq is None:
        seq = frame - 1
    return (f"SSSV_NATIVE_INTRO_PRESENTED frame={frame} seq={seq} "
            f"level={level} animals={animals} objects={objects} "
            f"particles={particles} pid={pid} pstate={pstate} "
            f"pmove={pmove} pcan={pcan} progress={progress} tick={tick} "
            f"fade={fade} fid={fid} fstep={fstep} ftime={ftime} "
            f"camid={camid} cmode={cmode} carea={carea} ccell={ccell} "
            f"camx={camx} camy={camy} camz={camz} "
            f"cmask={cmask} xlu={xlu} xludl={xludl} "
            f"p35={p35} poth={poth} "
            f"pidm0={pidm0} pidm1={pidm1} pidm2={pidm2} pidm3={pidm3} "
            f"p35r={p35r} p35g={p35g} p35b={p35b} p35o={p35o} "
            f"p35envbad={p35envbad}")


def presented(frame, seq=None):
    if seq is None:
        seq = frame - 1
    return (f"SSSV_NATIVE_GFX_SPRITE_PRESENTED frame={frame} seq={seq} "
            "draws=1 rects=38 arena_peak=784")


def live_text(*lines, run_id=RUN_ID):
    return "\n".join(("RUN_ID=" + run_id, *lines)) + "\n"


def overlay2_scene(frame, level=36):
    return scene(frame, src=2, state=0, overlay_state=2, ctrl=0,
                 level=level, overlay_id=0, sprogress=24, attract=10)


def title_scene(frame, tcnt=0):
    pwin = 1 if tcnt < 1800 else 0
    pdrawn = 1 if pwin else 0
    return scene(frame, src=1, state=3, overlay_state=1, ctrl=1, tcnt=tcnt,
                 pwin=pwin, pdrawn=pdrawn, ready=1)


class FakeIntroClient:
    def __init__(self, outcome="write", on_capture=None):
        self.timeout = 15.0
        self.outcome = outcome
        self.on_capture = on_capture
        self.calls = []
        self.seen_timeouts = []
        self.seen_guards = []

    def save_screenshot(self, run_dir=None, label="screen", force=False,
                        guard_timeout_s=1.5):
        self.calls.append({
            "run_dir": run_dir, "label": label, "force": force,
            "guard_timeout_s": guard_timeout_s,
        })
        self.seen_timeouts.append(self.timeout)
        self.seen_guards.append(guard_timeout_s)
        if self.outcome == "guard":
            raise hil.HilError(
                "refusing screenshot while Sphaira's netloader is active")
        if self.outcome == "error":
            raise hil.HilError("HTTP 503 from /screenshot")
        if self.outcome == "write":
            folder = Path(run_dir)
            folder.mkdir(parents=True, exist_ok=True)
            path = folder / f"{label}-test.jpg"
            data = bytes.fromhex(
                "ffd8ffc000110800f0014003012200021101031101ffd9")
            path.write_bytes(data)
            if self.on_capture is not None:
                self.on_capture(label)
            return {"path": str(path), "bytes": len(data),
                    "sha256": hashlib.sha256(data).hexdigest().upper(),
                    "capturedUtc": "2026-12-17T00:00:00Z"}
        return {"path": str(Path(run_dir) / "unused.jpg"), "bytes": 0,
                "sha256": "", "capturedUtc": "2026-12-17T00:00:00Z"}


def full_intro_lines():
    lines = [
        scene(1, src=1, state=0, attract=0),
        presented(11),
        overlay2_scene(247),
        intro(250),
        intro(310, objects=10, animals=10),
        intro(430, objects=10, animals=10, particles=8),
        intro(580, objects=9, animals=12, particles=4),
        intro(730, objects=10, animals=12, particles=2),
        intro(870, objects=12, animals=12, particles=1, pid=63),
        intro(990, objects=12, animals=12, progress=152, tick=740),
        scene(1024, src=1, state=1, attract=10, ctrl=1),
        scene(1460, src=1, state=2, attract=0, ctrl=1, nidx=1),
        scene(1800, src=1, state=2, nidx=3),
        scene(2200, src=1, state=2, nidx=5),
        scene(2500, src=1, state=2, nidx=7),
        scene(2800, src=1, state=2, nidx=14),
        scene(3000, src=1, state=2, nidx=16),
        scene(3155, src=1, state=9, nidx=18),
        scene(3456, src=1, state=2, nidx=18),
        scene(4039, src=1, state=2, spin=1, nidx=255, timer=45, g020=1),
        scene(4087, src=1, state=5, spin=0, nidx=255),
        title_scene(4149),
    ]
    return lines


class IntroDetectionTest(unittest.TestCase):
    def test_parse_intro_maps_all_fields_and_rejects_old_or_unbounded(self):
        line = intro(
            870, seq=869, level=36, animals=11, objects=7, particles=10,
            pid=61, pstate=2, pmove=1, pcan=0, progress=24, tick=481,
            fade=2, fid=-1, fstep=3, ftime=4, camid=-2, cmode=145,
            carea=1, ccell=2, camx=2976, camy=384, camz=5024,
            cmask=16773120, xlu=16773120, xludl=10485760, p35=10, poth=42,
            pidm0=2147483656, pidm1=8, pidm2=123456, pidm3=987654,
            p35r=3, p35g=2, p35b=4, p35o=1, p35envbad=1)
        rec = op._parse_intro(line)
        self.assertIsNotNone(rec)
        expected = {
            "frame": 870, "seq": 869, "level": 36, "animals": 11,
            "objects": 7, "particles": 10, "player_id": 61,
            "player_state": 2, "player_move": 1, "player_can_move": 0,
            "progress": 24, "tick": 481, "fade_state": 2, "fade_id": -1,
            "fade_step": 3, "fade_timer": 4, "cam_id": -2, "cam_mode": 145,
            "cam_area": 1, "cam_cell": 2, "cam_x": 2976, "cam_y": 384,
            "cam_z": 5024, "cam_mask": 16773120, "xlu_enabled": 16773120,
            "xlu_dl": 10485760, "particles_id35": 10, "particles_other": 42,
            "particle_ids0": 2147483656, "particle_ids1": 8,
            "particle_ids2": 123456, "particle_ids3": 987654,
            "id35_red": 3, "id35_green": 2, "id35_blue": 4,
            "id35_other_color": 1, "id35_env_mismatch": 1,
        }
        for key, value in expected.items():
            self.assertEqual(rec[key], value, key)
        self.assertEqual(rec["line"], line)
        # Pre-Session-50 12-field lines fail closed (malformed marker).
        old = ("SSSV_NATIVE_INTRO_PRESENTED frame=250 seq=249 level=36 "
               "animals=8 objects=7 particles=0 pid=61 pstate=2 pmove=1 "
               "pcan=0 progress=24 tick=0")
        self.assertIsNone(op._parse_intro(old))
        # Oversized numeric tokens do not reach int() and are rejected.
        huge = line.replace("camx=2976", "camx=" + "9" * 5000, 1)
        self.assertIsNone(op._parse_intro(huge))
        self.assertIsNone(op._parse_intro(line.replace("camx=2976", "camx=NaN", 1)))

    def test_intro_profile_detects_only_source_backed_stages(self):
        stages = op.detect_intro_stages(
            live_text(*full_intro_lines()), RUN_ID)
        self.assertEqual(set(stages), set(op.INTRO_STAGES))
        self.assertEqual(stages["dma_dog"]["dmaOffset"], 60)
        self.assertEqual(stages["dma_dog"]["triggerFrame"], 310)
        self.assertEqual(stages["dma_dog_particles"]["triggerFrame"], 430)
        self.assertEqual(stages["dma_sheep"]["triggerFrame"], 580)
        self.assertEqual(stages["dma_sheep_closeup"]["triggerFrame"], 730)
        self.assertEqual(stages["dma_logo"]["triggerFrame"], 870)
        self.assertEqual(stages["dma_end"]["triggerFrame"], 990)
        self.assertEqual(
            stages["news_thumbnail_space_station"]["scene"]["nidx"], 1)
        self.assertEqual(stages["news_full_president"]["scene"]["nidx"], 16)
        self.assertEqual(stages["logo_spin"]["scene"]["spin"], 1)
        self.assertEqual(stages["logo_pop_in"]["scene"]["state"], 5)
        self.assertEqual(stages["title_screen"]["scene"]["state"], 3)
        self.assertEqual(stages["press_start"]["scene"]["pdrawn"], 1)

    def test_missing_dma_markers_and_wrong_states_fail_closed(self):
        lines = full_intro_lines()
        stages = op.detect_intro_stages(
            live_text(*[x for x in lines if not x.startswith(
                "SSSV_NATIVE_INTRO_PRESENTED")]), RUN_ID)
        for name in op.DMA_STAGES[1:]:
            self.assertNotIn(name, stages)
        self.assertIn("dma_intro_start", stages)
        # Out-of-order / stale / malformed intro records close DMA detection.
        bad = full_intro_lines()
        bad.insert(3, intro(250))  # duplicate frame
        stages = op.detect_intro_stages(live_text(*bad), RUN_ID)
        for name in op.DMA_STAGES[1:]:
            self.assertNotIn(name, stages)
        malformed = full_intro_lines() + ["SSSV_NATIVE_INTRO_PRESENTED broken"]
        stages = op.detect_intro_stages(live_text(*malformed), RUN_ID)
        for name in op.DMA_STAGES[1:]:
            self.assertNotIn(name, stages)
        # Spin frames and wrong nidx do not satisfy news/title stages. Replace
        # the spin/pop-in scene records (do not append duplicate frames, which
        # would only exercise the stale-record gate and make this vacuous).
        base = full_intro_lines()[:-1]
        wrong = []
        for line in base:
            if line.startswith("SSSV_NATIVE_SCENE_PRESENTED frame=4039 "):
                wrong.append(scene(4039, src=1, state=2, spin=1, nidx=1))
            elif line.startswith("SSSV_NATIVE_SCENE_PRESENTED frame=4087 "):
                wrong.append(scene(4087, src=1, state=5, spin=0, nidx=4))
            elif line.startswith("SSSV_NATIVE_SCENE_PRESENTED "):
                # Invalidate every news nidx so only the wrong-spin frame
                # carries nidx=1 and cannot match the news stage.
                wrong.append(re.sub(r"nidx=\d+", "nidx=99", line))
            else:
                wrong.append(line)
        wrong_lines = op._complete_lines(live_text(*wrong))
        start = op._tail_after_run_id(wrong_lines, RUN_ID)
        _, wrong_anomalies, wrong_malformed = op._scene_stream(
            wrong_lines, start)
        self.assertEqual(wrong_anomalies, [])
        self.assertFalse(wrong_malformed)
        stages = op.detect_intro_stages(live_text(*wrong), RUN_ID)
        for name in op.NEWS_STAGES:
            self.assertNotIn(name, stages)
        self.assertIn("logo_spin", stages)
        self.assertNotIn("title_screen", stages)
        self.assertNotIn("press_start", stages)
        # A valid news scene with a wrong nidx cannot impersonate that stage.
        wrong_nidx = [
            line.replace("nidx=1 ", "nidx=2 ")
            if line.startswith("SSSV_NATIVE_SCENE_PRESENTED frame=1460 ")
            else line for line in full_intro_lines()
        ]
        stages = op.detect_intro_stages(live_text(*wrong_nidx), RUN_ID)
        self.assertNotIn("news_thumbnail_space_station", stages)
        self.assertIn("news_full_space_station", stages)


class IntroObserverTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.run_dir = self.root / "run"
        self.run_dir.mkdir()
        self.stdout = self.run_dir / "nxlink.stdout.log"

    def tearDown(self):
        self.tmp.cleanup()

    def observer(self, timeout_s=150):
        return op.IntroObserver(RUN_ID, self.stdout, self.run_dir,
                                timeout_s=timeout_s)

    def test_full_intro_sequence_captures_with_low_latency_guard(self):
        lines = full_intro_lines()
        prefix = ["RUN_ID=" + RUN_ID]
        client = FakeIntroClient()
        observer = self.observer()
        for line in lines:
            prefix.append(line)
            self.stdout.write_text("\n".join(prefix) + "\n",
                                   encoding="utf-8")
            text = "\n".join(prefix) + "\n"
            # Allow one capture per callback call; repeat until no stage fires
            # for the current live prefix.
            for _ in range(len(op.INTRO_STAGES)):
                before = len(client.calls)
                observer(client, text, 1000.0, True)
                if len(client.calls) == before:
                    break
        self.assertEqual([c["label"] for c in client.calls],
                         list(op.INTRO_STAGES))
        self.assertTrue(all(c["guard_timeout_s"] == 0.12
                            for c in client.calls))
        self.assertTrue(all(not c["force"] for c in client.calls))
        self.assertTrue(all(t <= 5.0 for t in client.seen_timeouts))
        # Bounded process completion after title.
        with self.stdout.open("a", encoding="utf-8") as handle:
            handle.write("SSSV_NATIVE_APP_EXIT status=clean\n")
        record = observer.finalize()
        for name in op.INTRO_STAGES:
            self.assertEqual(record["stages"][name]["outcome"], "captured",
                             name)
            self.assertTrue(record["stages"][name]["sceneVerified"], name)
        self.assertTrue(record["introSequenceValid"])
        self.assertTrue(record["finalTitleStateValid"])
        self.assertTrue(record["noInputValid"])
        self.assertTrue(record["noStartOrGameplayValid"])
        self.assertEqual(record["finalTitle"]["state"], 3)

    def test_transition_during_capture_invalidates_stage(self):
        lines = full_intro_lines()
        # Stop at dma_sheep_closeup and transition to overlay-1 during capture.
        idx = next(i for i, line in enumerate(lines)
                   if line.startswith("SSSV_NATIVE_INTRO_PRESENTED frame=730 "))

        def on_capture(label):
            if label == "dma_sheep_closeup":
                with self.stdout.open("a", encoding="utf-8") as handle:
                    handle.write(scene(1024, src=1, state=1, attract=10) + "\n")

        client = FakeIntroClient(on_capture=on_capture)
        observer = self.observer()
        prefix = ["RUN_ID=" + RUN_ID]
        reached = False
        for line in lines[:idx + 1]:
            prefix.append(line)
            text = "\n".join(prefix) + "\n"
            self.stdout.write_text(text, encoding="utf-8")
            for _ in range(len(op.INTRO_STAGES)):
                before = len(client.calls)
                observer(client, text, 1000.0, True)
                if any(c["label"] == "dma_sheep_closeup"
                       for c in client.calls):
                    reached = True
                if len(client.calls) == before or reached:
                    break
            if reached:
                break
        self.assertTrue(reached)
        stage = json.loads((self.run_dir / "observer.json").read_text())[
            "stages"]["dma_sheep_closeup"]
        self.assertEqual(stage["outcome"], "transitioned-during-capture")
        self.assertFalse(stage["sceneVerified"])

    def test_late_or_out_of_order_title_cannot_complete_sequence(self):
        # Skip the title line; final state is still state5 so checks fail.
        lines = full_intro_lines()[:-1]
        prefix = ["RUN_ID=" + RUN_ID] + lines
        self.stdout.write_text("\n".join(prefix) + "\n", encoding="utf-8")
        client = FakeIntroClient()
        observer = self.observer()
        for _ in range(len(op.INTRO_STAGES) + 2):
            before = len(client.calls)
            observer(client, "\n".join(prefix) + "\n", 5000.0, True)
            if len(client.calls) == before:
                break
        record = observer.finalize()
        self.assertFalse(record["finalTitleStateValid"])
        self.assertFalse(record["introSequenceValid"])

    def test_stale_late_dma_log_cannot_capture_past_phases(self):
        lines = full_intro_lines()
        idx = next(i for i, line in enumerate(lines)
                   if line.startswith(
                       "SSSV_NATIVE_INTRO_PRESENTED frame=730 "))
        prefix = ["RUN_ID=" + RUN_ID] + lines[:idx + 1]
        text = "\n".join(prefix) + "\n"
        self.stdout.write_text(text, encoding="utf-8")
        client = FakeIntroClient()
        observer = self.observer()
        # Pre-capture rejections do not call the client, so run a fixed number
        # of observer callbacks rather than stopping on a zero-call iteration.
        for _ in range(len(op.INTRO_STAGES) + 2):
            observer(client, text, 1000.0, True)
        stages = json.loads(
            (self.run_dir / "observer.json").read_text())["stages"]
        for name in ("dma_intro_start", "dma_dog",
                     "dma_dog_particles", "dma_sheep"):
            self.assertEqual(stages[name]["outcome"],
                             "transitioned-before-capture", name)
            self.assertFalse(stages[name]["sceneVerified"], name)
        # The genuinely current closeup phase is still capturable.
        self.assertEqual(stages["dma_sheep_closeup"]["outcome"], "captured")
        self.assertTrue(stages["dma_sheep_closeup"]["sceneVerified"])
        self.assertEqual([c["label"] for c in client.calls],
                         ["dma_sheep_closeup"])

    def test_guard_timeout_is_validated_at_construction(self):
        for bad in (0.0, 0.05, -0.12, 1.6, float("nan")):
            with self.subTest(bad=bad):
                with self.assertRaises((TypeError, ValueError)):
                    op.IntroObserver(RUN_ID, self.stdout, self.run_dir,
                                     guard_timeout_s=bad)
        observer = op.IntroObserver(RUN_ID, self.stdout, self.run_dir,
                                    guard_timeout_s=0.12)
        self.assertEqual(observer.guard_timeout_s, 0.12)

    def test_finalize_fail_closed_on_input_gameplay_and_anomalies(self):
        def finalize_with(lines):
            self.stdout.write_text(live_text(*lines), encoding="utf-8")
            self.run_dir.mkdir(parents=True, exist_ok=True)
            observer = self.observer()
            return observer.finalize()

        base = full_intro_lines()
        with_input = base[:-1] + [
            scene(4149, src=1, state=3, overlay_state=1, ctrl=1, tcnt=0,
                  pwin=1, pdrawn=1, ready=1, pad=1)]
        rec = finalize_with(with_input)
        self.assertTrue(rec["finalTitleStateValid"])
        self.assertFalse(rec["noInputValid"])
        self.assertTrue(rec["noStartOrGameplayValid"])

        gameplay = base + [scene(4200, src=2, level=5)]
        rec = finalize_with(gameplay)
        self.assertFalse(rec["noStartOrGameplayValid"])

        expired = base[:-1] + [title_scene(4149, tcnt=1800)]
        rec = finalize_with(expired)
        self.assertFalse(rec["finalTitleStateValid"])

        anomalous = base + [base[-1]]
        rec = finalize_with(anomalous)
        self.assertFalse(rec["finalTitleStateValid"])
        self.assertFalse(rec["noInputValid"])
        self.assertFalse(rec["noStartOrGameplayValid"])
        self.assertFalse(rec["introSequenceValid"])

    def test_isolated_save_check_requires_matching_save_report(self):
        self.assertFalse(
            pr.isolated_save_report_ok(self.run_dir, "m04-s47-intro-test"))
        log = self.run_dir / "nxlink.stdout.log"
        log.write_text(
            "SSSV_NATIVE_SAVE_REPORT mode=isolated id=m04-other "
            "path=/switch/sssv-game/saves/m04-other/default.sav\n",
            encoding="utf-8")
        self.assertFalse(
            pr.isolated_save_report_ok(self.run_dir, "m04-s47-intro-test"))
        log.write_text(
            "SSSV_NATIVE_SAVE_REPORT mode=isolated id=m04-s47-intro-test "
            "path=/switch/sssv-game/saves/m04-s47-intro-test/default.sav\n",
            encoding="utf-8")
        self.assertTrue(
            pr.isolated_save_report_ok(self.run_dir, "m04-s47-intro-test"))
        # The report accepts the full validated save-id character class.
        log.write_text(
            "SSSV_NATIVE_SAVE_REPORT mode=isolated id=m04-s47-intro.v1 "
            "path=/switch/sssv-game/saves/m04-s47-intro.v1/default.sav\n",
            encoding="utf-8")
        self.assertTrue(
            pr.isolated_save_report_ok(self.run_dir, "m04-s47-intro.v1"))

    def test_intro_profile_requires_save_id_and_bounded_title_window(self):
        good = ("--seconds=110 --stall-seconds=30 "
                "--save-id=m04-s47-intro-test")
        repo = self.root / "repo"
        repo.mkdir()
        (repo / "a.nro").write_bytes(b"x")
        (self.root / "runs").mkdir()
        sha = hashlib.sha256(b"x").hexdigest().upper()
        with mock.patch.object(pr.hil, "REPO_ROOT", repo), \
                mock.patch.object(pr.hil, "RUNS_DIR", self.root / "runs"):
            base = dict(nro="a.nro", expected_sha256=sha,
                        remote="/switch/sssv-game/sssv-nx.nro",
                        args=good, log_path="/switch/sssv-game/native-diag.log",
                        timeout=150, run_id="nxlink-test-intro", profile="intro")
            out = pr.validate_inputs(Namespace(**base))
            self.assertEqual(out["profile"], "intro")
            self.assertEqual(out["save_id"], "m04-s47-intro-test")
            for bad in (
                    dict(args="--seconds=110"),
                    dict(args="--seconds=105 --save-id=m04-s47-intro-test"),
                    dict(args="--seconds=113 --save-id=m04-s47-intro-test"),
                    dict(args="--seconds=110 --save-id=bad"),
                    dict(args="--seconds=110 --save-id=m04-s47-..test")):
                with self.subTest(bad=bad):
                    with self.assertRaises(hil.HilError):
                        pr.validate_inputs(Namespace(**{**base, **bad}))
            # Reusing a save id already recorded by a prior run is rejected.
            prior = self.root / "runs" / "nxlink-prior"
            prior.mkdir()
            (prior / "production-summary.json").write_text(
                json.dumps({"saveId": "m04-s47-intro-test"}),
                encoding="utf-8")
            with self.assertRaises(hil.HilError):
                pr.validate_inputs(Namespace(**base))

    def test_production_profile_default_no_intro_requirements(self):
        self.assertEqual(pr.parse_args([
            "--nro", "a.nro", "--expected-sha256", "0" * 64]).profile,
            "production")
        self.assertEqual(pr.parse_args([
            "--nro", "a.nro", "--expected-sha256", "0" * 64,
            "--profile", "intro"]).profile, "intro")

    def test_main_intro_profile_records_checks_and_no_input_plan(self):
        repo = self.root / "repo"
        repo.mkdir()
        (repo / "artifact.nro").write_bytes(b"fake")
        sha = hashlib.sha256(b"fake").hexdigest().upper()
        runs = self.root / "runs"
        runs.mkdir()
        captured = {}

        class FakeClient:
            timeout = 15.0

            def save_screenshot(self, run_dir=None, label="screen", force=False,
                                guard_timeout_s=1.5):
                return {"path": str(Path(run_dir) / (label + ".jpg"))}

        @contextlib.contextmanager
        def fake_lock(name):
            captured["lock"] = name
            yield

        def fake_run(client, **kwargs):
            captured["kwargs"] = kwargs
            run_dir = Path(kwargs["run_dir"])
            run_dir.mkdir(parents=True, exist_ok=True)
            (run_dir / "nxlink.stdout.log").write_text(
                "RUN_ID=nxlink-s47-intro\n"
                "SSSV_NATIVE_SAVE_REPORT mode=isolated id=m04-s47-intro-test "
                "reads=4 read_fail=4 writes=0 write_fail=0 io_failed=0 "
                "path=/switch/sssv-game/saves/m04-s47-intro-test/default.sav\n",
                encoding="utf-8")
            return {"verdict": "PASS", "failureCategory": None,
                    "inputPlan": [], "inputsApplied": []}

        class FakeObserver:
            def __init__(self, run_id, stdout_path, run_dir, timeout_s=150):
                self.stages = op.INTRO_STAGES
                self.record = {
                    "stages": {
                        name: {"outcome": "captured", "sceneVerified": True,
                               "fired": True, "triggerLineIndex": i}
                        for i, name in enumerate(self.stages)
                    },
                    "finalLogIdentityValid": True,
                    "introSequenceValid": True,
                    "finalTitleStateValid": True,
                    "noInputValid": True,
                    "noStartOrGameplayValid": True,
                }

            def __call__(self, client, text, elapsed_ms, marker_seen):
                return False

            def finalize(self):
                return self.record

        args = ("--seconds=110 --stall-seconds=30 "
                "--save-id=m04-s47-intro-test")
        with mock.patch.object(pr.hil, "REPO_ROOT", repo), \
                mock.patch.object(pr.hil, "RUNS_DIR", runs), \
                mock.patch.object(pr.hil, "SwitchClient", FakeClient), \
                mock.patch.object(pr.hil, "device_lock", fake_lock), \
                mock.patch.object(pr.nxr, "run_nxlink", fake_run), \
                mock.patch.object(pr.obs, "IntroObserver", FakeObserver), \
                contextlib.redirect_stdout(io.StringIO()):
            rc = pr.main([
                "--nro", "artifact.nro", "--expected-sha256", sha,
                "--args", args, "--run-id", "nxlink-s47-intro",
                "--profile", "intro",
            ])
        self.assertEqual(rc, 0)
        self.assertIsNone(captured["kwargs"]["input_plan"])
        self.assertFalse(captured["kwargs"]["post_capture"])
        self.assertFalse(captured["kwargs"]["restore"])
        summary = json.loads(
            (runs / "nxlink-s47-intro" / "production-summary.json").read_text())
        self.assertEqual(summary["profile"], "intro")
        self.assertEqual(summary["saveId"], "m04-s47-intro-test")
        self.assertTrue(all(summary["introChecks"].values()))
        self.assertTrue(summary["observerComplete"])
        self.assertEqual(summary["stagesCaptured"], list(op.INTRO_STAGES))


if __name__ == "__main__":
    unittest.main()
