"""Regression checks for RT capture and benchmark evidence boundaries."""
import importlib.util
import io
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from PIL import Image
import numpy as np

ROOT = Path(__file__).resolve().parents[1]


def load(name):
    spec = importlib.util.spec_from_file_location(name, ROOT / "tools/mac" / (name + ".py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


sweep = load("rt_level_sweep")
bench = load("bench_matrix")
clip = load("capture_clip")
switcher = load("test_level_switcher")
verify = load("verify_scene_ready")
depth_decode = load("rt_depth_decode")
color_probe = load("rt_color_probe")


class CaptureEvidenceTests(unittest.TestCase):
    def test_color_probe_reports_disk_guard_without_traceback(self):
        args = ["rt_color_probe.py", "--binary", "/tmp/game", "--overlay", "/tmp/overlay", "--output", "/tmp"]
        with mock.patch.object(sys, "argv", args), \
             mock.patch.object(color_probe, "run_probe", side_effect=RuntimeError("root volume is below the 550 MiB start guard")), \
             mock.patch("sys.stdout", new_callable=io.StringIO) as stdout:
            self.assertEqual(color_probe.main(), 1)
            result = json.loads(stdout.getvalue())
            self.assertFalse(result["valid"])
            self.assertIn("550 MiB", result["reason"])

    def test_color_probe_waits_for_fresh_frames_after_target_open(self):
        package = self.package_open("Pa2_Diner")
        fresh = "[FBWIN] presented 60.00 fps, guest 60.00 fps, fresh 60.00 fps\n"
        stopped = "[FBWIN] presented 0.00 fps, guest 0.00 fps, fresh 0.00 fps\n"
        self.assertFalse(color_probe.level_ready(package, "Pa2_Diner"))
        self.assertFalse(color_probe.level_ready(fresh * 2 + package, "Pa2_Diner"))
        self.assertFalse(color_probe.level_ready(package + fresh, "Pa2_Diner"))
        self.assertFalse(color_probe.level_ready(package + fresh * 2 + stopped, "Pa2_Diner"))
        self.assertFalse(color_probe.level_ready(package + fresh * 2, "Pa2_Courtyard"))
        self.assertTrue(color_probe.level_ready(package + fresh * 2, "Pa2_Diner"))

    def test_color_probe_does_not_move_after_fps_report_goes_stale(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            binary = root / "game"
            binary.write_bytes(b"test binary")
            overlay, output = root / "overlay", root / "output"
            (overlay / "root").mkdir(parents=True)
            (overlay / "data").mkdir()
            output.mkdir()
            state = {"clock": 0.0, "running": True, "appended": False}
            proc = mock.Mock()
            proc.poll.side_effect = lambda: None if state["running"] else -15
            proc.terminate.side_effect = lambda: state.update(running=False)
            proc.wait.return_value = -15
            fps = "[FBWIN] presented 60.00 fps, guest 60.00 fps, fresh 60.00 fps\n"
            def spawn(*_args, **kwargs):
                stream = kwargs["stdout"]
                state["log"] = Path(stream.name)
                self.assertTrue(kwargs["env"]["TMPDIR"].startswith(str(output)))
                stream.write(("[WARP] scene ready -> Pa2_Diner\n" + self.package_open("Pa2_Diner") + fps * 2).encode())
                stream.flush()
                return proc
            def advance(seconds):
                state["clock"] += seconds
                if not state["appended"]:
                    with state["log"].open("a") as stream:
                        stream.write(fps)
                    state["appended"] = True
            with mock.patch.object(color_probe.shutil, "disk_usage", return_value=mock.Mock(free=2**40)), \
                 mock.patch.object(color_probe.tempfile, "gettempdir", return_value=str(root)), \
                 mock.patch.object(color_probe.subprocess, "run", return_value=mock.Mock(returncode=1)), \
                 mock.patch.object(color_probe.subprocess, "Popen", side_effect=spawn), \
                 mock.patch.object(color_probe.time, "monotonic", side_effect=lambda: state["clock"]), \
                 mock.patch.object(color_probe.time, "sleep", side_effect=advance):
                result = color_probe.run_probe(binary, overlay, output, "Pa2_Diner", 40)
            self.assertFalse(result["valid"])
            self.assertEqual(result["reason"], "no new fresh-frame report before movement")
            self.assertEqual((Path(result["log"]).parent / "pad").read_text(), "")

    def test_color_probe_requires_new_healthy_history_after_settling(self):
        event = "[RT COLOR HISTORY] scanout_no=100 events=37 scanout=801c0000\n"
        positive = "[FBWIN] presented 60.00 fps, guest 60.00 fps, fresh 60.00 fps\n"
        stopped = "[FBWIN] presented 0.00 fps, guest 0.00 fps, fresh 0.00 fps\n"
        old_log = event * 30 + positive * 2
        after_settling = ""
        self.assertFalse(color_probe.trace_window_ready(after_settling))
        self.assertFalse(color_probe.trace_window_ready(after_settling + stopped * 2))
        self.assertFalse(color_probe.trace_window_ready(event * 19 + positive * 2))
        self.assertFalse(color_probe.trace_window_ready(event * 20 + positive + stopped))
        self.assertTrue(color_probe.trace_window_ready(event * 20 + positive * 2))
        self.assertFalse(color_probe.trace_window_ready((old_log + after_settling)[len(old_log):]))

    def test_color_probe_snapshot_waits_for_every_readable_image(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            image = Image.new("RGB", (2, 2), "white")
            for suffix in (".bmp", "_rt_off.bmp", "_rt_on.bmp", "_rt_reference.bmp"):
                image.save(path / ("snap_000" + suffix))
            self.assertFalse(color_probe.snapshot_complete(path, "000"))
            for suffix in ("_mask.pgm", "_static_mask.pgm"):
                Image.new("L", (2, 2), 128).save(path / ("snap_000" + suffix))
            self.assertTrue(color_probe.snapshot_complete(path, "000"))
            (path / "snap_000_rt_reference.bmp").write_bytes(b"BM")
            self.assertFalse(color_probe.snapshot_complete(path, "000"))

    def test_color_probe_rejects_unverified_snapshot_provenance(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            log = path / "run.log"
            log.write_text("test log")
            helper = mock.Mock()
            helper.frame_stats.side_effect = lambda *_args, **_kwargs: [{"frame": 0, "mask_valid": True}]
            def reject(rows, *_args, **_kwargs):
                rows[0]["mask_provenance_error"] = "producer mismatch"
            helper.annotate_mask_provenance.side_effect = reject
            with mock.patch.dict(sys.modules, {"rt_level_sweep": helper}):
                self.assertIsNone(color_probe.snapshot_provenance(path, log, "000"))
                helper.annotate_mask_provenance.side_effect = None
                self.assertIsNotNone(color_probe.snapshot_provenance(path, log, "000"))

    def test_color_probe_watchdog_needs_a_new_dump(self):
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory) / "run.log"
            log.write_text("[WATCHDOG] snapshot requested old\n")
            proc = mock.Mock()
            proc.poll.return_value = None
            trigger = mock.Mock()
            def emit_dump():
                with log.open("a") as stream:
                    stream.write("[WATCHDOG] snapshot requested new\n")
            trigger.touch.side_effect = emit_dump
            with mock.patch.object(color_probe.time, "sleep"):
                self.assertTrue(color_probe.request_watchdog(log, trigger, proc))
            trigger.touch.assert_called_once()

    @staticmethod
    def package_open(level):
        return f"  [FILE] D:\\Content\\XDF\\{level}_Server.XDF (disp 1 opts 0x48 from 0x0041E3A2) -> 0x00000000\n"

    def test_package_open_requires_exact_target_success_and_open_disposition(self):
        good = self.package_open("Pa2_Diner")
        self.assertIsNotNone(sweep.server_package_open_end(good, "pa2_diner"))
        for text in ("", self.package_open("Pa2_DinerExtra"),
                     good.replace("0x00000000", "0xC000000F"),
                     good.replace("disp 1", "disp 5"),
                     good.replace("_Server.XDF", "_Precache.XDF")):
            self.assertIsNone(sweep.server_package_open_end(text, "Pa2_Diner"))

    def test_present_latency_reports_command_averages_not_gpu_frame_total(self):
        prefix = ("[METAL PRESENT] latency: publish->commit avg=1.00ms max=2.00ms | "
                  "nextDrawable avg=3.00ms max=4.00ms | ")
        current = (prefix + "scene_cmd_avg=2.00ms scene_cmds=240 "
                   "present_cmd_avg=1.00ms present_cmds=120 | skipped_stale=5\n")
        old = (prefix + "gpu_scene=2.00ms gpu_present=1.00ms gpu_total=3.00ms | skipped_stale=7\n")
        empty = (prefix + "scene_cmd_avg=0.00ms scene_cmds=0 "
                 "present_cmd_avg=0.00ms present_cmds=0 | skipped_stale=9\n")
        records = bench.parse_present_latency(current + old + empty)
        self.assertEqual(len(records), 3)
        self.assertEqual(records[0]["scene_commands"], 240)
        self.assertEqual(records[0]["present_commands"], 120)
        self.assertEqual(records[1]["scene"], 2.0)
        self.assertIsNone(records[1]["scene_commands"])
        self.assertIsNone(records[2]["scene"])
        self.assertNotIn("gpu_total", records[0])

    def test_session_does_not_accept_fresh_frames_without_target_open(self):
        with tempfile.TemporaryDirectory() as directory:
            run = Path(directory)
            binary = run / "game"
            binary.write_bytes(b"test binary")
            state = {"clock": 0.0, "running": True}
            def overlay(parent, _level):
                root = parent / "root"
                root.mkdir()
                return root
            def spawn(*_args, **_kwargs):
                (run / "run.log").write_text(
                    "[WARP] scene ready -> Pa2_Diner\n" + self.package_open("Pa2_Hangar") +
                    "[FBWIN] presented 60 fps, guest 60 fps, fresh 60 fps\n" * 2)
                return process
            def sleep(seconds):
                state["clock"] += seconds
            process = mock.Mock()
            process.poll.side_effect = lambda: None if state["running"] else -15
            process.send_signal.side_effect = lambda _sig: state.update(running=False)
            process.wait.return_value = -15
            with mock.patch.object(sweep.tempfile, "mkdtemp", return_value=str(run)), \
                 mock.patch.object(sweep, "other_instance", return_value=False), \
                 mock.patch.object(sweep.wh, "BIN", binary), \
                 mock.patch.object(sweep.wh, "prepare_overlay", side_effect=overlay), \
                 mock.patch.object(sweep.cap, "clone_saves"), \
                 mock.patch.object(sweep.subprocess, "Popen", side_effect=spawn), \
                 mock.patch.object(sweep.time, "monotonic", side_effect=lambda: state["clock"]), \
                 mock.patch.object(sweep.time, "sleep", side_effect=sleep):
                records = list(sweep.capture_session(["Pa2_Diner"], 1))
            self.assertTrue(records[0]["active_map_seen"])
            self.assertFalse(records[0]["server_package_opened"])
            self.assertFalse(records[0]["capture_ready"])
            self.assertFalse(list((run / "snaps").iterdir()))

    def setUp(self):
        # Mock capture runs must never contend with a real capture's lock.
        self.lock_directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.lock_directory.cleanup)
        patcher = mock.patch.object(sweep.tempfile, "gettempdir",
                                    return_value=self.lock_directory.name)
        patcher.start()
        self.addCleanup(patcher.stop)

    def test_capture_lock_rejects_overlap_and_releases_on_generator_close(self):
        with tempfile.TemporaryDirectory() as directory, \
             mock.patch.object(sweep.tempfile, "gettempdir", return_value=directory):
            @sweep.exclusive_session
            def example():
                yield "running"
            session = example()
            self.assertEqual(next(session), "running")
            lock_path = Path(directory) / f"efbb-rt-capture-{os.getuid()}.lock"
            child = subprocess.run([sys.executable, "-c",
                "import fcntl,sys; f=open(sys.argv[1], 'r+'); "
                "fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)", str(lock_path)],
                capture_output=True, text=True)
            self.assertNotEqual(child.returncode, 0)
            self.assertIn("BlockingIOError", child.stderr)
            with self.assertRaisesRegex(RuntimeError, "capture lock"):
                with sweep.capture_lock():
                    pass
            session.close()
            with sweep.capture_lock():
                pass

    def test_depth_mask_roundtrips_exact_float_bits(self):
        with tempfile.TemporaryDirectory() as directory:
            expected = np.array([[0.0, 0.995, 1.0], [0.25, 0.5, 0.75]], dtype="<f4")
            encoded = expected.view(np.uint8).reshape(2, 12)
            path = Path(directory) / "depth.pgm"
            Image.fromarray(encoded, mode="L").save(path)
            np.testing.assert_array_equal(depth_decode.decode_depth_mask(path), expected)
            self.assertAlmostEqual(depth_decode.describe_depth(expected)["exact_one_pct"], 100.0 / 6)

    def test_trace_diagnostic_is_explicitly_enabled(self):
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "1"}):
            env = sweep.env_for(Path("/tmp/root"), Path("/tmp/data"), Path("/tmp/snaps"))
            self.assertEqual(env["RECOMP_RT_TRACE_DIAG"], "1")
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "0"}):
            env = sweep.env_for(Path("/tmp/root"), Path("/tmp/data"), Path("/tmp/snaps"))
            self.assertNotIn("RECOMP_RT_TRACE_DIAG", env)
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "3"}):
            env = sweep.env_for(Path("/tmp/root"), Path("/tmp/data"), Path("/tmp/snaps"))
            self.assertEqual(env["RECOMP_RT_TRACE_DIAG"], "3")
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "2"}):
            env = sweep.env_for(Path("/tmp/root"), Path("/tmp/data"), Path("/tmp/snaps"))
            self.assertEqual(env["RECOMP_RT_TRACE_DIAG"], "2")
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "4"}):
            env = sweep.env_for(Path("/tmp/root"), Path("/tmp/data"), Path("/tmp/snaps"))
            self.assertEqual(env["RECOMP_RT_TRACE_DIAG"], "4")
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "5"}):
            env = sweep.env_for(Path("/tmp/root"), Path("/tmp/data"), Path("/tmp/snaps"))
            self.assertEqual(env["RECOMP_RT_TRACE_DIAG"], "5")
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "6"}):
            env = sweep.env_for(Path("/tmp/root"), Path("/tmp/data"), Path("/tmp/snaps"))
            self.assertEqual(env["RECOMP_RT_TRACE_DIAG"], "6")
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "7"}):
            env = sweep.env_for(Path("/tmp/root"), Path("/tmp/data"), Path("/tmp/snaps"))
            self.assertEqual(env["RECOMP_RT_TRACE_DIAG"], "7")
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "8"}):
            env = sweep.env_for(Path("/tmp/root"), Path("/tmp/data"), Path("/tmp/snaps"))
            self.assertEqual(env["RECOMP_RT_TRACE_DIAG"], "8")
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "9"}):
            env = sweep.env_for(Path("/tmp/root"), Path("/tmp/data"), Path("/tmp/snaps"))
            self.assertEqual(env["RECOMP_RT_TRACE_DIAG"], "9")

    def test_report_excludes_legacy_results_and_preserves_existing_output(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            panels = root / "panels"
            panels.mkdir()
            Image.new("RGB", (100, 20), "white").save(panels / "Pa2_Courtyard-ab.jpg")
            best = {"delta_mean": 1.0, "changed_pct": 1.0, "occluded_pct": 1.0}
            rows = [{"level": "Pa2_Courtyard", "loaded": True, "capture_ready": True,
                     "capture_valid": True, "fps": [58, 60], "best": best},
                    {"level": "Pa3_RecArea", "loaded": True, "fps": 60, "best": best}]
            data = root / "results.json"
            data.write_text(json.dumps(rows))
            report = root / "report.md"
            showcase = root / "showcase.jpg"
            cmd = [sys.executable, str(ROOT / "tools/mac/rt_level_report.py"),
                   "--data", str(data), "--panels", str(panels),
                   "--out", str(report), "--showcase", str(showcase)]
            first = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(first.returncode, 0, first.stderr)
            self.assertIn("1 with a usable entry-view A/B pair", report.read_text())
            self.assertIn("unverified legacy", report.read_text())
            self.assertIn("review frames for overlays and cutscenes", report.read_text())
            self.assertTrue(showcase.is_file())
            before = report.read_bytes()
            second = subprocess.run(cmd, capture_output=True, text=True)
            self.assertNotEqual(second.returncode, 0)
            self.assertEqual(report.read_bytes(), before)

    def test_session_exit_after_active_marker_is_not_loaded(self):
        with tempfile.TemporaryDirectory() as directory:
            run = Path(directory)
            binary = run / "game"
            binary.write_bytes(b"test binary")
            def overlay(parent, _level):
                root = parent / "root"
                root.mkdir()
                (root / "hotkeys").write_text("")
                return root
            process = mock.Mock()
            process.poll.side_effect = [None, 1, 1]
            def spawn(*_args, **_kwargs):
                with (run / "run.log").open("ab") as log:
                    log.write(b"[WARP] scene ready -> Pa2_Courtyard\n")
                return process
            with mock.patch.object(sweep.tempfile, "mkdtemp", return_value=str(run)), \
                 mock.patch.object(sweep, "other_instance", return_value=False), \
                 mock.patch.object(sweep.wh, "BIN", binary), \
                 mock.patch.object(sweep.wh, "prepare_overlay", side_effect=overlay), \
                 mock.patch.object(sweep.cap, "clone_saves"), \
                 mock.patch.object(sweep.subprocess, "Popen", side_effect=spawn):
                records = list(sweep.capture_session(["Pa2_Courtyard"], 1))
            self.assertTrue(records[0]["active_map_seen"])
            self.assertFalse(records[0]["loaded"])
            self.assertFalse(records[0]["capture_ready"])

    def test_single_capture_rejects_map_round_trip_before_snapshot(self):
        for transition_during in ("readiness", "settling"):
            with self.subTest(transition_during=transition_during), tempfile.TemporaryDirectory() as directory:
                run = Path(directory)
                binary = run / "game"
                binary.write_bytes(b"test binary")
                state = {"clock": 0.0, "running": True, "injected": False}
                proc = mock.Mock()
                proc.poll.side_effect = lambda: None if state["running"] else -15
                proc.send_signal.side_effect = lambda _sig: state.update(running=False)
                proc.wait.return_value = -15
                def overlay(parent, _level):
                    root = parent / "root"
                    root.mkdir()
                    return root
                def spawn(*_args, **_kwargs):
                    (run / "run.log").write_text("[WARP] scene ready -> Pa2_Diner\n")
                    return proc
                def sleep(seconds):
                    state["clock"] += seconds
                    if state["injected"]:
                        return
                    if transition_during == "settling" and seconds != 5.0:
                        with (run / "run.log").open("a") as out:
                            out.write(self.package_open("Pa2_Diner"))
                            out.write("[FBWIN] presented 60 fps, guest 60 fps, fresh 60 fps\n" * 2)
                        return
                    with (run / "run.log").open("a") as out:
                        out.write("[WARP] scene ready -> Pa2_Hangar\n[WARP] scene ready -> Pa2_Diner\n")
                        out.write(self.package_open("Pa2_Diner"))
                        out.write("[FBWIN] presented 60 fps, guest 60 fps, fresh 60 fps\n" * 2)
                    state["injected"] = True
                with mock.patch.object(sweep.tempfile, "mkdtemp", return_value=str(run)), \
                     mock.patch.object(sweep, "other_instance", return_value=False), \
                     mock.patch.object(sweep.wh, "BIN", binary), \
                     mock.patch.object(sweep.wh, "prepare_overlay", side_effect=overlay), \
                     mock.patch.object(sweep.cap, "clone_saves"), \
                     mock.patch.object(sweep.subprocess, "Popen", side_effect=spawn), \
                     mock.patch.object(sweep, "pulse_snapshot") as snapshot, \
                     mock.patch.object(sweep.time, "monotonic", side_effect=lambda: state["clock"]), \
                     mock.patch.object(sweep.time, "sleep", side_effect=sleep):
                    record = sweep.capture("Pa2_Diner", 1)
                self.assertFalse(record["loaded"])
                self.assertFalse(record["capture_ready"])
                self.assertIn("scene changed", record["note"])
                snapshot.assert_not_called()

    def test_direct_session_refuses_to_start_over_an_existing_game(self):
        with mock.patch.object(sweep, "other_instance", return_value=True), \
             mock.patch.object(sweep.tempfile, "mkdtemp", side_effect=AssertionError("created run")):
            with self.assertRaisesRegex(RuntimeError, "another game instance"):
                list(sweep.capture_session(["Pa3_CorpOffice"], 10))

    def test_capture_requires_new_fresh_frame_after_images(self):
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory) / "run.log"
            log.write_text("[FBWIN] presented 60 fps, guest 60 fps, fresh 60 fps\n")
            proc = mock.Mock()
            proc.poll.return_value = None
            for subsequent, expected in (("0", False), ("60", True)):
                record = {"loaded": True, "capture_ready": True}
                def sleep(_seconds):
                    with log.open("a") as out:
                        out.write(f"[FBWIN] presented {subsequent} fps, guest {subsequent} fps, fresh {subsequent} fps\n")
                with mock.patch.object(sweep.time, "sleep", side_effect=sleep):
                    sweep.confirm_fresh_after_capture(record, log, proc)
                self.assertEqual(record["capture_ready"], expected)
                self.assertEqual(record["loaded"], expected)

    def test_capture_rejects_missing_new_fps_report(self):
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory) / "run.log"
            log.write_text("[FBWIN] presented 60 fps, guest 60 fps, fresh 60 fps\n")
            proc = mock.Mock()
            proc.poll.return_value = None
            record = {"loaded": True, "capture_ready": True}
            clock = iter((0.0, 0.0, 5.0))
            with mock.patch.object(sweep.time, "monotonic", side_effect=lambda: next(clock)), \
                 mock.patch.object(sweep.time, "sleep"):
                sweep.confirm_fresh_after_capture(record, log, proc)
            self.assertFalse(record["capture_ready"])
            self.assertIn("no fresh frames", record["note"])

    def test_capture_rejects_map_change_during_final_fresh_check(self):
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory) / "run.log"
            log.write_text("")
            proc = mock.Mock()
            proc.poll.return_value = None
            record = {"level": "Pa2_Diner", "loaded": True, "capture_ready": True}
            def sleep(_seconds):
                with log.open("a") as out:
                    out.write("[WARP] scene ready -> Pa2_Hangar\n")
                    out.write("[FBWIN] presented 60 fps, guest 60 fps, fresh 60 fps\n")
            with mock.patch.object(sweep.time, "sleep", side_effect=sleep):
                sweep.confirm_fresh_after_capture(record, log, proc)
            self.assertFalse(record["capture_ready"])
            self.assertIn("scene changed", record["note"])

    def test_capture_rejects_map_change_before_final_fresh_check_even_if_it_returns(self):
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory) / "run.log"
            log.write_text("[WARP] scene ready -> Pa2_Diner\n")
            marker_end = log.stat().st_size
            with log.open("a") as out:
                out.write("[WARP] scene ready -> Pa2_Hangar\n")
                out.write("[WARP] scene ready -> Pa2_Diner\n")
            proc = mock.Mock()
            proc.poll.return_value = None
            record = {"level": "Pa2_Diner", "loaded": True, "capture_ready": True}
            sweep.confirm_fresh_after_capture(record, log, proc, map_since=marker_end)
            self.assertFalse(record["loaded"])
            self.assertFalse(record["capture_ready"])
            self.assertIn("scene changed", record["note"])

    def test_capture_rejects_exit_after_fresh_report(self):
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory) / "run.log"
            log.write_text("")
            proc = mock.Mock()
            proc.poll.side_effect = [None, None, 1]
            record = {"level": "Pa2_Diner", "loaded": True, "capture_ready": True}
            def sleep(_seconds):
                with log.open("a") as out:
                    out.write("[FBWIN] presented 60 fps, guest 60 fps, fresh 60 fps\n")
            with mock.patch.object(sweep.time, "sleep", side_effect=sleep):
                sweep.confirm_fresh_after_capture(record, log, proc)
            self.assertFalse(record["loaded"])
            self.assertFalse(record["capture_ready"])

    def test_session_rejects_stall_after_initial_fresh_frames(self):
        with tempfile.TemporaryDirectory() as directory:
            run = Path(directory)
            binary = run / "game"
            binary.write_bytes(b"test binary")
            state = {"clock": 0.0, "running": True, "logged": False}
            def overlay(parent, _level):
                root = parent / "root"
                root.mkdir()
                (root / "hotkeys").write_text("")
                return root
            def spawn(*_args, **_kwargs):
                (run / "run.log").write_text("[WARP] scene ready -> Pa3_FinalBattle\n" + self.package_open("Pa3_FinalBattle"))
                return process
            def sleep(seconds):
                state["clock"] += seconds
                if not state["logged"]:
                    with (run / "run.log").open("a") as log:
                        log.write("[FBWIN] presented 6.00 fps, guest 6.00 fps, fresh 6.00 fps\n" * 2)
                    state["logged"] = True
            process = mock.Mock()
            process.poll.side_effect = lambda: None if state["running"] else -15
            process.send_signal.side_effect = lambda _sig: state.update(running=False)
            process.wait.return_value = -15
            with mock.patch.object(sweep.tempfile, "mkdtemp", return_value=str(run)), \
                 mock.patch.object(sweep, "other_instance", return_value=False), \
                 mock.patch.object(sweep.wh, "BIN", binary), \
                 mock.patch.object(sweep.wh, "prepare_overlay", side_effect=overlay), \
                 mock.patch.object(sweep.cap, "clone_saves"), \
                 mock.patch.object(sweep.subprocess, "Popen", side_effect=spawn), \
                 mock.patch.object(sweep.time, "monotonic", side_effect=lambda: state["clock"]), \
                 mock.patch.object(sweep.time, "sleep", side_effect=sleep):
                records = list(sweep.capture_session(["Pa3_FinalBattle"], 10))
            self.assertTrue(records[0]["active_map_seen"])
            self.assertFalse(records[0]["capture_ready"])
            self.assertIn("no complete snapshot pair", records[0]["note"])

    def test_pre_capture_input_must_be_acknowledged(self):
        with tempfile.TemporaryDirectory() as directory:
            run = Path(directory)
            binary = run / "game"
            binary.write_bytes(b"test binary")
            state = {"clock": 0.0, "running": True}
            def overlay(parent, _level):
                root = parent / "root"
                root.mkdir()
                (root / "pad").write_text("")
                return root
            def spawn(*_args, **_kwargs):
                (run / "run.log").write_text("[WARP] scene ready -> Pa1_Infirmary\n" + self.package_open("Pa1_Infirmary"))
                return process
            def sleep(seconds):
                state["clock"] += seconds
                with (run / "run.log").open("a") as log:
                    log.write("[FBWIN] presented 60 fps, guest 60 fps, fresh 60 fps\n" * 2)
            process = mock.Mock()
            process.poll.side_effect = lambda: None if state["running"] else -15
            process.send_signal.side_effect = lambda _sig: state.update(running=False)
            process.wait.return_value = -15
            with mock.patch.object(sweep.tempfile, "mkdtemp", return_value=str(run)), \
                 mock.patch.object(sweep, "other_instance", return_value=False), \
                 mock.patch.object(sweep.wh, "BIN", binary), \
                 mock.patch.object(sweep.wh, "prepare_overlay", side_effect=overlay), \
                 mock.patch.object(sweep.cap, "clone_saves"), \
                 mock.patch.object(sweep.subprocess, "Popen", side_effect=spawn), \
                 mock.patch.object(sweep.time, "monotonic", side_effect=lambda: state["clock"]), \
                 mock.patch.object(sweep.time, "sleep", side_effect=sleep):
                records = list(sweep.capture_session(["Pa1_Infirmary"], 10, pre_capture_pad="rleft:900"))
            self.assertFalse(records[0]["capture_ready"])
            self.assertIn("not acknowledged", records[0]["note"])
            self.assertFalse(list((run / "snaps").iterdir()))

    def test_pre_capture_input_rejects_map_change(self):
        with tempfile.TemporaryDirectory() as directory:
            run = Path(directory)
            binary = run / "game"
            binary.write_bytes(b"test binary")
            state = {"clock": 0.0, "running": True}
            def overlay(parent, _level):
                root = parent / "root"
                root.mkdir()
                (root / "pad").write_text("")
                return root
            def spawn(*_args, **_kwargs):
                (run / "run.log").write_text("[WARP] scene ready -> Pa1_Infirmary\n" + self.package_open("Pa1_Infirmary"))
                return process
            def sleep(seconds):
                state["clock"] += seconds
                with (run / "run.log").open("a") as log:
                    log.write("[FBWIN] presented 60 fps, guest 60 fps, fresh 60 fps\n" * 2)
            def press(_path, token):
                with (run / "run.log").open("a") as log:
                    log.write(f'PAD: live "{token}"\n[WARP] scene ready -> Pa2_Diner\n')
            process = mock.Mock()
            process.poll.side_effect = lambda: None if state["running"] else -15
            process.send_signal.side_effect = lambda _sig: state.update(running=False)
            process.wait.return_value = -15
            with mock.patch.object(sweep.tempfile, "mkdtemp", return_value=str(run)), \
                 mock.patch.object(sweep, "other_instance", return_value=False), \
                 mock.patch.object(sweep.wh, "BIN", binary), \
                 mock.patch.object(sweep.wh, "prepare_overlay", side_effect=overlay), \
                 mock.patch.object(sweep.cap, "clone_saves"), \
                 mock.patch.object(sweep.cap, "press", side_effect=press), \
                 mock.patch.object(sweep.subprocess, "Popen", side_effect=spawn), \
                 mock.patch.object(sweep.time, "monotonic", side_effect=lambda: state["clock"]), \
                 mock.patch.object(sweep.time, "sleep", side_effect=sleep):
                records = list(sweep.capture_session(["Pa1_Infirmary"], 10, pre_capture_pad="rleft:900"))
            self.assertFalse(records[0]["capture_ready"])
            self.assertIn("scene changed", records[0]["note"])
            self.assertFalse(list((run / "snaps").iterdir()))

    def test_extra_settling_rejects_map_change_before_capture(self):
        with tempfile.TemporaryDirectory() as directory:
            run = Path(directory)
            binary = run / "game"
            binary.write_bytes(b"test binary")
            state = {"clock": 0.0, "running": True}
            def overlay(parent, _level):
                root = parent / "root"
                root.mkdir()
                return root
            def spawn(*_args, **_kwargs):
                (run / "run.log").write_text("[WARP] scene ready -> Pa1_Infirmary\n" + self.package_open("Pa1_Infirmary"))
                return process
            def sleep(seconds):
                state["clock"] += seconds
                with (run / "run.log").open("a") as log:
                    log.write("[FBWIN] presented 60 fps, guest 60 fps, fresh 60 fps\n" * 2)
                    if seconds == 13:
                        log.write("[WARP] scene ready -> Pa2_Diner\n")
            process = mock.Mock()
            process.poll.side_effect = lambda: None if state["running"] else -15
            process.send_signal.side_effect = lambda _sig: state.update(running=False)
            process.wait.return_value = -15
            with mock.patch.object(sweep.tempfile, "mkdtemp", return_value=str(run)), \
                 mock.patch.object(sweep, "other_instance", return_value=False), \
                 mock.patch.object(sweep.wh, "BIN", binary), \
                 mock.patch.object(sweep.wh, "prepare_overlay", side_effect=overlay), \
                 mock.patch.object(sweep.cap, "clone_saves"), \
                 mock.patch.object(sweep.subprocess, "Popen", side_effect=spawn), \
                 mock.patch.object(sweep.time, "monotonic", side_effect=lambda: state["clock"]), \
                 mock.patch.object(sweep.time, "sleep", side_effect=sleep):
                records = list(sweep.capture_session(["Pa1_Infirmary"], 10, settle_seconds=13))
            self.assertFalse(records[0]["capture_ready"])
            self.assertIn("scene changed during extra settling", records[0]["note"])
            self.assertFalse(list((run / "snaps").iterdir()))

    def test_extra_settling_rejects_invalid_duration(self):
        for seconds in (-1, 61, float("nan"), float("inf")):
            with self.subTest(seconds=seconds), self.assertRaises(ValueError):
                list(sweep.capture_session(["Pa1_Infirmary"], 10, settle_seconds=seconds))

    def test_level_switcher_uses_scene_ready_not_package_open(self):
        text = 'FILE D:\\Content\\XDF\\Pa3_RecArea_Server.XDF\n'
        self.assertEqual(switcher.READY_RE.findall(text), [])
        text += '[WARP] scene ready -> Pa3_RecArea (req 4) frame 900\n'
        self.assertEqual([name for name, _ in switcher.READY_RE.findall(text)],
                         ['Pa3_RecArea'])

    def test_switcher_requires_the_guest_scene_ready_for_the_same_request(self):
        target = "Pa2_Diner"
        request = f"[WARP] map request -> {target} (req 7)\n"
        ready = f"[WARP] scene ready -> {target} (req 7)\n"
        fps = "[FBWIN] presented 60 fps, guest 60 fps, fresh 60 fps\n"
        opened = self.package_open(target)

        # A package open on its own is not a loaded level.
        self.assertEqual(switcher.readiness(opened + fps * 2, target),
                         "waiting for map request")
        # A request without the scene-ready line is not ready either.
        self.assertEqual(switcher.readiness(request + opened + fps * 2, target),
                         "waiting for scene ready")
        # A scene-ready line for a different request id is not this request.
        self.assertEqual(switcher.readiness(request +
                                             "[WARP] scene ready -> Pa2_Diner (req 6)\n",
                                             target),
                         "waiting for scene ready")
        # The matching request id closes it.
        self.assertEqual(switcher.readiness(request + ready, target), "scene ready")
        self.assertEqual(switcher.readiness(request + opened + fps * 2 + ready,
                                             target),
                         "scene ready")
        # A second request supersedes the first one: the ready line for the
        # superseded id must not close the newer request.
        self.assertEqual(switcher.readiness(
            request + ready + "[WARP] map request -> Pa2_Diner (req 8)\n" + ready,
            target),
            "waiting for scene ready")

    def test_switcher_snapshot_trigger_is_removed_when_process_exits(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            process = mock.Mock()
            process.poll.return_value = 1
            trigger = path / "trigger"
            self.assertFalse(switcher.lit(path, set(), 1, trigger, process))
            self.assertFalse(trigger.exists())

    def test_startup_input_does_not_build_a_backlog(self):
        self.assertTrue(sweep.pad_press_consumed("", 0))
        self.assertFalse(sweep.pad_press_consumed("", 1))
        self.assertTrue(sweep.pad_press_consumed('PAD: live "a:500"', 1))

    def test_verify_scene_ready_must_match_the_same_request_id(self):
        target = "Pa2_Diner"
        request = f"[WARP] map request -> {target} (req 7)\n"
        ready = f"[WARP] scene ready -> {target} (req 7) frame 900\n"

        # Nothing to match against before the guest accepts the request.
        self.assertEqual(verify.scene_ready_for(ready, target), (None, None))
        # A request on its own is not a loaded level.
        self.assertEqual(verify.scene_ready_for(request, target), ("7", None))
        # A scene-ready line for a different request id is not this request.
        self.assertEqual(
            verify.scene_ready_for(request + "[WARP] scene ready -> Pa2_Diner (req 6)\n",
                                   target),
            ("7", None))
        # The matching request id closes it.
        self.assertEqual(verify.scene_ready_for(request + ready, target),
                         ("7", ready.strip()))
        # A newer request supersedes the older one, so the older ready line
        # cannot close the newer request.
        self.assertEqual(
            verify.scene_ready_for(request + ready +
                                   "[WARP] map request -> Pa2_Diner (req 8)\n" + ready,
                                   target),
            ("8", None))
        # The guest's own case for the level still matches.
        self.assertEqual(
            verify.scene_ready_for("[WARP] map request -> pa2_diner (req 2)\n" +
                                   "[WARP] scene ready -> Pa2_Diner (req 2)\n",
                                   "Pa2_Diner"),
            ("2", "[WARP] scene ready -> Pa2_Diner (req 2)"))

    def test_verify_classifies_a_transition_that_never_loaded(self):
        self.assertEqual(verify.scene_failure(""), ("no scene ready", ""))
        status, note = verify.scene_failure(
            "[WARP] scene mismatch -> engine=Pa2_Diner requested=Pa1_Infirmary (req 9)\n")
        self.assertEqual(status, "scene mismatch")
        self.assertIn("requested=Pa1_Infirmary", note)
        status, note = verify.scene_failure(
            "[WARP] scene timeout -> Pa1_Infirmary (req 9) frame 9000\n")
        self.assertEqual(status, "scene timeout")
        self.assertIn("Pa1_Infirmary", note)

    def test_verify_needs_two_consecutive_lit_snapshots(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            snaps = root / "snaps"
            snaps.mkdir()
            trigger = root / "trigger"
            process = mock.Mock()
            process.poll.return_value = None
            lit = root / "lit.bmp"
            black = root / "black.bmp"
            lit_image = Image.new("RGB", (32, 32), (30, 30, 30))
            lit_image.paste((210, 210, 210), (0, 0, 16, 32))
            lit_image.save(lit)
            Image.new("RGB", (32, 32), (0, 0, 0)).save(black)
            # Each frame needs its own file name: a snapshot that has been seen
            # is not offered again.
            second = root / "lit2.bmp"
            third = root / "lit3.bmp"
            lit_image.save(second)
            lit_image.save(third)

            def run(queue):
                pending = list(queue)

                def fake_snapshots(_snaps):
                    return [pending.pop(0)] if pending else []

                with mock.patch.object(verify, "snapshots", side_effect=fake_snapshots):
                    return verify.capture_frame(snaps, trigger, process, timeout=1.0)

            # One lit frame is not a settled scene.
            picked, _, stats = run([lit, black])
            self.assertIsNone(picked)
            # A black frame between two lit ones breaks the streak.
            picked, _, stats = run([lit, black, second, third])
            self.assertIsNotNone(picked)
            self.assertGreater(stats["mean"], 5.0)
            self.assertGreater(stats["std"], 2.0)
            self.assertFalse(trigger.exists())

    def test_verify_ignores_a_truncated_snapshot(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            truncated = root / "snap_000.bmp"
            truncated.write_bytes(b"not a bitmap")
            self.assertIsNone(verify.load_complete(truncated))
            empty = root / "snap_001.bmp"
            empty.write_bytes(b"")
            self.assertIsNone(verify.load_complete(empty))

    def _rail_stamp(self, **overrides):
        stamp = {
            "level": "Pa2_Rail",
            "load_refcount": 0,
            "request_id": 3,
            "post_ready_frames": 2,
            "guest_frame": 1948,
            "ready": 1,
            "valid": 1,
        }
        stamp.update(overrides)
        return stamp

    def test_verify_provenance_rejects_the_wrong_level_and_an_open_load(self):
        ok_stamp = self._rail_stamp()
        status, proven = verify.decide_capture(
            collapsed=False, have_frame=True, stamp=ok_stamp, level="pa2_rail",
            mean=130.89, diff=98.13)
        self.assertEqual(status, "captured")
        self.assertTrue(proven)

        status, proven = verify.decide_capture(
            collapsed=False, have_frame=True,
            stamp=self._rail_stamp(level="Pa2_PrisonExit"), level="Pa2_Rail",
            mean=40.0, diff=20.0)
        self.assertEqual(status, "provenance mismatch")
        self.assertFalse(proven)

        status, proven = verify.decide_capture(
            collapsed=False, have_frame=True,
            stamp=self._rail_stamp(load_refcount=2), level="Pa2_Rail",
            mean=40.0, diff=20.0)
        self.assertEqual(status, "load in progress")
        self.assertFalse(proven)

        status, proven = verify.decide_capture(
            collapsed=False, have_frame=True,
            stamp=self._rail_stamp(ready=0), level="Pa2_Rail",
            mean=40.0, diff=20.0)
        self.assertEqual(status, "load in progress")
        self.assertFalse(proven)

        status, proven = verify.decide_capture(
            collapsed=False, have_frame=True,
            stamp=self._rail_stamp(post_ready_frames=0), level="Pa2_Rail",
            mean=40.0, diff=20.0)
        self.assertEqual(status, "no post-ready frame")
        self.assertFalse(proven)

    def test_verify_missing_stamp_is_not_a_pass(self):
        self.assertIsNone(verify.decode_scene_stamp(b""))
        self.assertIsNone(verify.decode_scene_stamp(b"NOPE" + b"\x00" * 68))
        status, proven = verify.decide_capture(
            collapsed=False, have_frame=True, stamp=None, level="Pa2_Rail",
            mean=40.0, diff=20.0)
        self.assertEqual(status, "provenance missing")
        self.assertFalse(proven)
        with tempfile.TemporaryDirectory() as directory:
            bmp = Path(directory) / "snap_003.bmp"
            bmp.write_bytes(b"bmp")
            self.assertIsNone(verify.read_scene_stamp(bmp))
            bmp.with_suffix(".stamp").write_bytes(b"\x00" * 8)
            self.assertIsNone(verify.read_scene_stamp(bmp))

    def test_verify_decodes_the_fixed_scene_stamp(self):
        raw = bytearray(72)
        raw[0:4] = b"SCID"
        raw[4] = 1
        raw[5] = 1
        raw[6] = 1
        raw[12] = 3
        raw[16] = 2
        raw[20] = 0x9C
        raw[21] = 0x07
        raw[28:37] = b"Pa2_Rail\x00"
        stamp = verify.decode_scene_stamp(bytes(raw))
        self.assertEqual(stamp["level"], "Pa2_Rail")
        self.assertEqual(stamp["load_refcount"], 0)
        self.assertEqual(stamp["request_id"], 3)
        self.assertEqual(stamp["post_ready_frames"], 2)
        self.assertEqual(stamp["guest_frame"], 1948)
        self.assertEqual(stamp["ready"], 1)
        self.assertEqual(stamp["valid"], 1)
        raw[28:68] = b"A" * 40
        self.assertIsNone(verify.decode_scene_stamp(bytes(raw)))

    def test_verify_post_ready_zero_fps_fails_and_a_recovery_does_not(self):
        collapsed = (
            "[FBWIN] presented 50.00 fps, guest 50.00 fps, fresh 50.00 fps\n"
            "[FBWIN] presented 0.00 fps, guest 0.00 fps, fresh 0.00 fps\n"
        )
        self.assertTrue(verify.presentation_collapsed(collapsed))
        self.assertFalse(verify.presentation_collapsed(
            collapsed + "[FBWIN] presented 60.00 fps, guest 60.00 fps, fresh 60.00 fps\n"))
        self.assertTrue(verify.presentation_collapsed("[METAL PRESENT] fps=0.00\n"))
        self.assertFalse(verify.presentation_collapsed(
            "[METAL PRESENT] fps=0.00\n[METAL PRESENT] fps=59.88\n"))
        self.assertFalse(verify.presentation_collapsed("still loading\n"))
        # A sample between the two thresholds does not clear a collapse.
        self.assertTrue(verify.presentation_collapsed(
            "[FBWIN] presented 0.00 fps, guest 0.00 fps, fresh 0.00 fps\n"
            "[FBWIN] presented 0.50 fps, guest 0.50 fps, fresh 0.50 fps\n"))

        boot = (
            "[FBWIN] presented 0.00 fps, guest 0.00 fps, fresh 0.00 fps\n"
            "[WARP] scene ready -> Pa2_Rail (req 3) frame 1948\n"
            "[FBWIN] presented 60.00 fps, guest 60.00 fps, fresh 60.00 fps\n"
        )
        ready = "[WARP] scene ready -> Pa2_Rail (req 3) frame 1948"
        self.assertFalse(verify.presentation_collapsed(
            verify.text_after_scene_ready(boot, ready)))

        abbott = (
            "[WARP] scene ready -> I1_Abbott (req 3) frame 1927\n"
            "[ICALL] target 0xBEEF0001 is not code\n"
            "[FBWIN] presented 0.00 fps, guest 0.00 fps, fresh 0.00 fps\n"
        )
        abbott_ready = "[WARP] scene ready -> I1_Abbott (req 3) frame 1927"
        tail = verify.text_after_scene_ready(abbott, abbott_ready)
        self.assertTrue(verify.presentation_collapsed(tail))
        status, proven = verify.decide_capture(
            collapsed=True, have_frame=False, stamp=None, level="I1_Abbott",
            mean=None, diff=None)
        self.assertEqual(status, "presentation collapsed")
        self.assertFalse(proven)

    def test_verify_writes_one_contact_sheet_per_six_levels(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            images = [(f"Level{index}", Image.new("RGB", (32, 32), (index * 8, 40, 60)))
                      for index in range(13)]
            written = verify.build_sheet(images, root / "sheet.jpg")
            self.assertEqual([p.name for p in written],
                             ["sheet-01.jpg", "sheet-02.jpg", "sheet-03.jpg"])
            for path in written:
                self.assertTrue(path.is_file())

    def test_clip_ignores_stale_fps_and_wrong_map(self):
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory) / "run.log"
            fps = "[FBWIN] presented 60.00 fps, guest 60.00 fps, fresh 60.00 fps\n"
            log.write_text(fps * 3 + "[WARP] scene ready -> Pa2_Courtyard\n")
            self.assertEqual(clip.level_fresh_fps(log, "Pa2_Courtyard"), 0)
            with log.open("a") as out:
                out.write(fps * 2)
            self.assertEqual(clip.level_fresh_fps(log, "Pa2_Courtyard"), 60)
            self.assertEqual(clip.level_fresh_fps(log, "Pa3_RecArea"), 0)

    def test_session_waits_for_each_new_map_and_keeps_frames_separate(self):
        with tempfile.TemporaryDirectory() as directory:
            run = Path(directory)
            binary = run / "game"
            binary.write_bytes(b"test binary")
            state = {"clock": 0.0, "running": True, "fresh": False, "frame": 0}
            commands = []

            def overlay(parent, level):
                root = parent / "root"
                root.mkdir()
                (root / "pad").write_text("")
                (root / "hotkeys").write_text("")
                return root

            def append_log(text):
                with (run / "run.log").open("ab") as log:
                    log.write(text.encode())

            def press(path, token):
                commands.append(token)
                if token.startswith("warp:"):
                    append_log("[WARP] scene ready -> " + token[5:] + "\n")
                    append_log(self.package_open(token[5:]))
                    state["fresh"] = False
                elif token == "lup:500":
                    append_log('PAD: live "lup:500"\n')

            def sleep(seconds):
                state["clock"] += seconds
                if not state["fresh"]:
                    append_log("[FBWIN] presented 60.00 fps, guest 60.00 fps, fresh 60.00 fps\n" * 2)
                    state["fresh"] = True
                else:
                    append_log("[FBWIN] presented 60.00 fps, guest 60.00 fps, fresh 60.00 fps\n")
                if (run / "snap.trigger").exists():
                    for _ in range(max(1, int(seconds * 3))):
                        idx = state["frame"]
                        Image.new("RGB", (4, 4), "white").save(run / "snaps" / f"snap_{idx:03d}.bmp")
                        for suffix, color in (("rt_off.bmp", "white"), ("rt_on.bmp", "black")):
                            Image.new("RGB", (4, 4), color).save(run / "snaps" / f"snap_{idx:03d}_{suffix}")
                        Image.new("L", (2, 2), 128).save(run / "snaps" / f"snap_{idx:03d}_mask.pgm")
                        state["frame"] += 1

            process = mock.Mock()
            process.poll.side_effect = lambda: None if state["running"] else -15
            process.send_signal.side_effect = lambda _sig: state.update(running=False)
            process.wait.return_value = -15

            def spawn(*_args, **_kwargs):
                append_log("[WARP] scene ready -> Pa2_Courtyard\n")
                append_log(self.package_open("Pa2_Courtyard"))
                return process

            with mock.patch.object(sweep.tempfile, "mkdtemp", return_value=str(run)), \
                 mock.patch.object(sweep, "other_instance", return_value=False), \
                 mock.patch.object(sweep.wh, "BIN", binary), \
                 mock.patch.object(sweep.wh, "prepare_overlay", side_effect=overlay), \
                 mock.patch.object(sweep.cap, "clone_saves"), \
                 mock.patch.object(sweep.cap, "press", side_effect=press), \
                 mock.patch.object(sweep.subprocess, "Popen", side_effect=spawn) as popen, \
                 mock.patch.object(sweep.time, "monotonic", side_effect=lambda: state["clock"]), \
                 mock.patch.object(sweep.time, "sleep", side_effect=sleep):
                records = list(sweep.capture_session(["Pa2_Courtyard", "Pa3_RecArea"], 10,
                                                     clip_seconds=1, clip_pad="lup:500",
                                                     pre_capture_pad="lup:500"))
            self.assertEqual(popen.call_count, 1)
            self.assertIn("warp:Pa3_RecArea", commands)
            self.assertEqual([r["level"] for r in records], ["Pa2_Courtyard", "Pa3_RecArea"])
            self.assertTrue(all(r["loaded"] and r["capture_ready"] for r in records))
            first = sweep.frame_stats(Path(records[0]["snaps"]))
            second = sweep.frame_stats(Path(records[1]["snaps"]))
            self.assertTrue(first and second)
            self.assertTrue(set(r["frame"] for r in first).isdisjoint(r["frame"] for r in second))
            self.assertTrue(all(len(r["clip_frames"]) >= 2 for r in records))
            self.assertTrue(all(r["clip_input_ack"] for r in records))
            self.assertTrue(all(r["pre_capture_input_ack"] for r in records))
            self.assertEqual(commands.count("lup:500"), 4)

    def test_four_digit_frame_and_corrupt_mask(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            Image.new("RGB", (4, 4), "white").save(path / "snap_1000_rt_off.bmp")
            Image.new("RGB", (4, 4), "black").save(path / "snap_1000_rt_on.bmp")
            (path / "snap_1000_mask.pgm").write_bytes(b"incomplete")
            frames = sweep.frame_stats(path)
            self.assertEqual([frame["frame"] for frame in frames], [1000])
            self.assertEqual(frames[0]["mask_error"], "unreadable mask")
            self.assertNotIn("occluded_pct", frames[0])

    def test_trace_classification_is_not_reported_as_visibility(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            for suffix in ("rt_off", "rt_on"):
                Image.new("RGB", (8, 4), "white").save(path / f"snap_000_{suffix}.bmp")
            mask = Image.new("L", (4, 2))
            mask.putdata([32, 96, 128, 159, 191, 223, 223, 64])
            mask.save(path / "snap_000_mask.pgm")
            normal = sweep.frame_stats(path)[0]
            self.assertEqual(normal["occluded_pct"], 37.5)
            classification = sweep.frame_stats(path, trace_mode=3)[0]
            self.assertNotIn("occluded_pct", classification)
            self.assertEqual(classification["ray_hit_pct"], 25.0)
            self.assertEqual(classification["classification_counts"]["223"], 2)
            depth = sweep.frame_stats(path, trace_mode=2)[0]
            self.assertEqual(depth["mask_kind"], "packed_depth_bytes")
            self.assertNotIn("ray_hit_pct", depth)
            self.assertNotIn("occluded_pct", depth)
            camera = sweep.frame_stats(path, trace_mode=5)[0]
            self.assertEqual(camera["camera_depth_match_pct"], 25.0)
            self.assertNotIn("ray_hit_pct", camera)

    def test_ray_distance_codes_count_nearest_hits_and_ties(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            for suffix in ("rt_off", "rt_on"):
                Image.new("RGB", (8, 4), "white").save(path / f"snap_000_{suffix}.bmp")
            for name, codes in (("mask", [10, 30, 50, 255, 0, 20, 255, 1]),
                                ("static_mask", [20, 20, 50, 20, 20, 255, 255, 0])):
                image = Image.new("L", (4, 2))
                image.putdata(codes)
                image.save(path / f"snap_000_{name}.pgm")
            frame = sweep.frame_stats(path, trace_mode=6)[0]
            self.assertEqual(sweep.frame_stats(path, trace_mode=7)[0], frame)
            self.assertEqual(frame["mask_kind"], "quantized_ray_distance")
            self.assertEqual(frame["distance_both_hit_count"], 3)
            self.assertEqual(frame["distance_primary_nearer_count"], 1)
            self.assertEqual(frame["distance_reference_nearer_count"], 1)
            self.assertEqual(frame["distance_quantized_tie_count"], 1)
            self.assertNotIn("ray_hit_pct", frame)

    def test_mode5_stamp_is_excluded_and_mismatched_reference_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            for suffix in ("rt_off", "rt_on"):
                Image.new("RGB", (16, 4), "white").save(path / f"snap_000_{suffix}.bmp")
            reference = Image.new("RGB", (16, 4), "white")
            reference.putpixel((0, 0), (0, 0, 0))
            reference.save(path / "snap_000_rt_reference.bmp")
            marker = list(b"RT5\x01" + (0x78563412).to_bytes(4, "little"))
            for name, values in (("mask", [223] * 4 + [128] * 4),
                                 ("static_mask", [223] * 2 + [128] * 6)):
                image = Image.new("L", (8, 2))
                image.putdata(marker + values)
                image.save(path / f"snap_000_{name}.pgm")
            frame = sweep.frame_stats(path, trace_mode=5)[0]
            self.assertEqual(frame["mask_frame"], 0x78563412)
            self.assertEqual(frame["reference_mask_frame"], frame["mask_frame"])
            self.assertEqual(frame["classification_counts"], {"128": 4, "223": 4})
            self.assertEqual(frame["camera_depth_match_pct"], 50.0)
            self.assertEqual(frame["geometry_depth_transitions"], {"128->223": 2})
            shadow = sweep.frame_stats(path, trace_mode=4, require_stamp=True)[0]
            self.assertEqual(shadow["mask_frame"], 0x78563412)
            self.assertEqual(shadow["reference_mask_frame"], shadow["mask_frame"])
            self.assertEqual(shadow["geometry_ray_transitions"], {"128->223": 2})
            filtered = sweep.frame_stats(path, trace_mode=0, require_stamp=True)[0]
            self.assertEqual(filtered["mask_frame"], 0x78563412)
            self.assertEqual(filtered["reference_mask_frame"], filtered["mask_frame"])
            self.assertEqual(filtered["geometry_changed_pct"], 25.0)
            self.assertEqual(filtered["alpha_reference_color_changed_pct"], 100.0 / 64.0)
            image = Image.open(path / "snap_000_static_mask.pgm")
            pixels = np.asarray(image).copy()
            pixels[0, 4] ^= 1
            Image.fromarray(pixels).save(path / "snap_000_static_mask.pgm")
            mismatch = sweep.frame_stats(path, trace_mode=5)[0]
            self.assertEqual(mismatch["geometry_mask_error"], "mask producer frames do not match")
            self.assertNotIn("geometry_depth_transitions", mismatch)
            pixels = np.asarray(Image.open(path / "snap_000_mask.pgm")).copy()
            pixels[0, 0] = 223
            Image.fromarray(pixels).save(path / "snap_000_mask.pgm")
            missing = sweep.frame_stats(path, trace_mode=5, require_stamp=True)[0]
            self.assertFalse(missing["mask_valid"])
            self.assertEqual(missing["mask_error"], "required mask producer marker missing")

    def test_mode5_stamp_environment_is_explicit_and_scoped(self):
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "5", "EFBB_RT_DIAG_STAMP": "1"}):
            env = sweep.env_for(Path("/test/root"), Path("/test/data"), Path("/test/snaps"))
            self.assertEqual(env["RECOMP_RT_DIAG_STAMP"], "1")
            self.assertEqual(env["RECOMP_RT_FRAME_DIAG"], "1")
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "6", "EFBB_RT_DIAG_STAMP": "1"}):
            env = sweep.env_for(Path("/test/root"), Path("/test/data"), Path("/test/snaps"))
            self.assertNotIn("RECOMP_RT_DIAG_STAMP", env)

    def test_alpha_ab_environment_requires_mode5(self):
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "5", "EFBB_RT_DIAG_ALPHA_AB": "1"}):
            env = sweep.env_for(Path("/test/root"), Path("/test/data"), Path("/test/snaps"))
            self.assertEqual(env["RECOMP_RT_DIAG_ALPHA_AB"], "1")
            self.assertEqual(env["RECOMP_RT_DIAG_GEOMETRY_AB"], "1")
            self.assertEqual(env["RECOMP_RT_DIAG_STAMP"], "1")
            self.assertEqual(env["RECOMP_RT_FRAME_DIAG"], "1")
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "9", "EFBB_RT_DIAG_ALPHA_AB": "1"}):
            env = sweep.env_for(Path("/test/root"), Path("/test/data"), Path("/test/snaps"))
            self.assertNotIn("RECOMP_RT_DIAG_ALPHA_AB", env)

    def test_alpha_trace_environment_and_provenance_fail_closed(self):
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "5", "EFBB_RT_DIAG_ALPHA_AB": "1",
                                         "EFBB_RT_DIAG_ALPHA_TRACE": "1"}):
            env = sweep.env_for(Path("/test/root"), Path("/test/data"), Path("/test/snaps"))
            self.assertEqual(env["RECOMP_RT_DIAG_ALPHA_SNAPSHOT"], "1")
            self.assertEqual(env["RECOMP_RT_DIAG_ALPHA_TRACE"], "1")
        log = ("[RT FRAME] seq=12 frame=31 alpha_tagged=2 alpha_snapshots=2 alpha_trace=1\n"
               "[RT SNAP] index=0 seq=12 mask_frame=31 ref_frame=31\n")
        good = {"frame": 0, "mask_frame": 31, "reference_mask_frame": 31}
        sweep.annotate_mask_provenance([good], log, require_alpha_tags=True, require_alpha_trace=True)
        self.assertTrue(good["alpha_trace_active"])
        self.assertEqual(good["alpha_snapshots"], 2)
        self.assertTrue(good["mask_matches_published_rt_frame"])
        strict_missing = {"frame": 0, "mask_frame": 31, "reference_mask_frame": 31}
        sweep.annotate_mask_provenance([strict_missing], log, require_alpha_tags=True,
                                       require_alpha_trace=True, require_alpha_overflow=True)
        self.assertEqual(strict_missing["mask_provenance_error"], "alpha material overflow evidence missing")
        for overflow, accepted in ((0, True), (1, False)):
            sample = {"frame": 0, "mask_frame": 31, "reference_mask_frame": 31}
            sample_log = log.replace("alpha_trace=1", f"alpha_trace=1 alpha_overflow={overflow}")
            sweep.annotate_mask_provenance([sample], sample_log, require_alpha_tags=True,
                                           require_alpha_trace=True, require_alpha_overflow=True)
            self.assertEqual("mask_provenance_error" not in sample, accepted)
            self.assertEqual(sample["alpha_overflow"], overflow)
        for bad_log in (log.replace("alpha_trace=1", "alpha_trace=0"),
                        log.replace("alpha_snapshots=2", "alpha_snapshots=0"),
                        log.replace("alpha_tagged=2", "alpha_tagged=3")):
            bad = {"frame": 0, "mask_frame": 31, "reference_mask_frame": 31}
            sweep.annotate_mask_provenance([bad], bad_log, require_alpha_tags=True, require_alpha_trace=True)
            self.assertIn("mask_provenance_error", bad)
        color_log = log.replace("ref_frame=31", "ref_frame=31 color_frame=31")
        matched = {"frame": 0, "mask_frame": 31, "reference_mask_frame": 31}
        sweep.annotate_mask_provenance([matched], color_log, True, True, True)
        self.assertTrue(matched["color_marker_matches_published_frame"])
        for bad_log in (log, color_log.replace("color_frame=31", "color_frame=32")):
            bad = {"frame": 0, "mask_frame": 31, "reference_mask_frame": 31}
            sweep.annotate_mask_provenance([bad], bad_log, True, True, True)
            self.assertIn("mask_provenance_error", bad)
        depth_log = ("[RT DEPTH PROVENANCE] frame=31 source=current writes_since_reset=7 "
                     "latest_depth_match=1 latest_color_target_match=0\n" + color_log)
        evidenced = {"frame": 0, "mask_frame": 31, "reference_mask_frame": 31}
        sweep.annotate_mask_provenance([evidenced], depth_log, True, True, True, True)
        self.assertTrue(evidenced["depth_provenance"]["latest_depth_match"])
        self.assertFalse(evidenced["depth_provenance"]["latest_color_target_match"])
        missing_depth = {"frame": 0, "mask_frame": 31, "reference_mask_frame": 31}
        sweep.annotate_mask_provenance([missing_depth], color_log, True, True, True, True)
        self.assertIn("mask_provenance_error", missing_depth)

    def test_alpha_shadow_environment_is_mode4_only(self):
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "4", "EFBB_RT_DIAG_ALPHA_AB": "1",
                                         "EFBB_RT_DIAG_ALPHA_SHADOW": "1"}):
            env = sweep.env_for(Path("/test/root"), Path("/test/data"), Path("/test/snaps"))
            for key in ("RECOMP_RT_DIAG_ALPHA_SHADOW", "RECOMP_RT_DIAG_ALPHA_SNAPSHOT",
                        "RECOMP_RT_DIAG_GEOMETRY_AB", "RECOMP_RT_DIAG_STAMP", "RECOMP_RT_FRAME_DIAG"):
                self.assertEqual(env[key], "1")
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "3", "EFBB_RT_DIAG_ALPHA_AB": "1",
                                         "EFBB_RT_DIAG_ALPHA_SHADOW": "1"}):
            env = sweep.env_for(Path("/test/root"), Path("/test/data"), Path("/test/snaps"))
            self.assertNotIn("RECOMP_RT_DIAG_ALPHA_SHADOW", env)

    def test_filtered_alpha_environment_is_not_enabled_for_diagnostic_modes(self):
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "0", "EFBB_RT_EXPERIMENTAL_ALPHA_SHADOW": "1"}):
            env = sweep.env_for(Path("/test/root"), Path("/test/data"), Path("/test/snaps"))
            for key in ("RECOMP_RT_EXPERIMENTAL_ALPHA_SHADOW", "RECOMP_RT_DIAG_ALPHA_AB",
                        "RECOMP_RT_DIAG_GEOMETRY_AB", "RECOMP_RT_DIAG_STAMP", "RECOMP_RT_FRAME_DIAG"):
                self.assertEqual(env[key], "1")
        with mock.patch.dict(os.environ, {"EFBB_RT_TRACE_DIAG": "5", "EFBB_RT_EXPERIMENTAL_ALPHA_SHADOW": "1"}):
            env = sweep.env_for(Path("/test/root"), Path("/test/data"), Path("/test/snaps"))
            self.assertNotIn("RECOMP_RT_EXPERIMENTAL_ALPHA_SHADOW", env)

    def test_snapshot_pair_rejects_visible_but_truncated_bitmap(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            for suffix in (".bmp", "_rt_off.bmp", "_rt_on.bmp"):
                Image.new("RGB", (16, 16), "white").save(path / f"snap_000{suffix}")
            on = path / "snap_000_rt_on.bmp"
            complete = on.read_bytes()
            on.write_bytes(complete[:-100])
            self.assertFalse(sweep.snapshot_pair_complete(path, "000"))
            on.write_bytes(complete)
            self.assertTrue(sweep.snapshot_pair_complete(path, "000"))
            self.assertFalse(sweep.snapshot_pair_complete(path, "000", require_reference=True))
            reference = path / "snap_000_rt_reference.bmp"
            reference.write_bytes(complete[:-100])
            self.assertFalse(sweep.snapshot_pair_complete(path, "000", require_reference=True))
            reference.write_bytes(complete)
            self.assertTrue(sweep.snapshot_pair_complete(path, "000", require_reference=True))

    def test_stamped_mask_must_match_its_published_frame(self):
        log = ("[RT FRAME] seq=12 frame=31 instances=1\n"
               "[RT SNAP] index=0 seq=12 mask_frame=31 ref_frame=31\n")
        frame = {"frame": 0, "mask_frame": 31, "reference_mask_frame": 31}
        sweep.annotate_mask_provenance([frame], log)
        self.assertTrue(frame["mask_matches_published_rt_frame"])
        self.assertEqual(frame["published_seq"], 12)
        self.assertNotIn("color_frame", frame)
        mismatch = {"frame": 0, "mask_frame": 32, "reference_mask_frame": 32}
        sweep.annotate_mask_provenance([mismatch], log)
        self.assertIn("mask_provenance_error", mismatch)
        missing = {"frame": 1, "mask_frame": 31}
        sweep.annotate_mask_provenance([missing], log)
        self.assertIn("mask_provenance_error", missing)
        alpha = {"frame": 0, "mask_frame": 31, "reference_mask_frame": 31}
        tagged_log = log.replace("instances=1", "instances=1 alpha_tagged=2")
        sweep.annotate_mask_provenance([alpha], tagged_log, require_alpha_tags=True)
        self.assertEqual(alpha["alpha_tagged_instances"], 2)
        self.assertTrue(alpha["mask_matches_published_rt_frame"])
        no_alpha = {"frame": 0, "mask_frame": 31, "reference_mask_frame": 31}
        sweep.annotate_mask_provenance([no_alpha], log, require_alpha_tags=True)
        self.assertIn("mask_provenance_error", no_alpha)

    def test_identity_diagnostic_is_not_reported_as_shadow_rate(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            for suffix in ("rt_off", "rt_on"):
                Image.new("RGB", (8, 4), "white").save(path / f"snap_000_{suffix}.bmp")
            image = Image.new("L", (4, 2))
            image.putdata([0, 32, 64, 96, 160, 176, 192, 224])
            image.save(path / "snap_000_mask.pgm")
            frame = sweep.frame_stats(path, trace_mode=8)[0]
            self.assertEqual(frame["mask_kind"], "camera_shadow_identity")
            self.assertEqual(frame["same_triangle_count"], 1)
            self.assertEqual(frame["classification_counts"]["176"], 1)
            self.assertNotIn("ray_hit_pct", frame)
            self.assertNotIn("occluded_pct", frame)
            new_shadow = sweep.frame_stats(path, trace_mode=9)[0]
            self.assertEqual(new_shadow["mask_kind"], "new_shadow_hit_identity")
            self.assertEqual(new_shadow["same_triangle_count"], 1)
            self.assertNotIn("ray_hit_pct", new_shadow)
            self.assertNotIn("occluded_pct", new_shadow)

    def test_mask_must_match_half_resolution_of_the_ab_pair(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            for suffix in ("rt_off.bmp", "rt_on.bmp"):
                Image.new("RGB", (5, 3), "white").save(path / f"snap_001_{suffix}")
            mask = path / "snap_001_mask.pgm"
            Image.new("L", (1, 1), 0).save(mask)
            invalid = sweep.frame_stats(path)[0]
            self.assertNotIn("occluded_pct", invalid)
            self.assertIn("mask_error", invalid)
            Image.new("L", (3, 2), 0).save(mask)
            valid = sweep.frame_stats(path)[0]
            self.assertEqual(valid["occluded_pct"], 100.0)

    def test_same_frame_geometry_mask_requires_matching_reference(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            for suffix in ("rt_off.bmp", "rt_on.bmp"):
                Image.new("RGB", (8, 4), "white").save(path / f"snap_001_{suffix}")
            mask = Image.new("L", (4, 2), 255)
            mask.putpixel((0, 0), 0)
            mask.save(path / "snap_001_mask.pgm")
            reference = path / "snap_001_static_mask.pgm"
            Image.new("L", (1, 1), 255).save(reference)
            invalid = sweep.frame_stats(path)[0]
            self.assertNotIn("geometry_changed_pct", invalid)
            self.assertIn("geometry_mask_error", invalid)
            Image.new("L", (4, 2), 255).save(reference)
            valid = sweep.frame_stats(path)[0]
            self.assertEqual(valid["geometry_changed_pct"], 12.5)
            self.assertEqual(valid["geometry_darker_pct"], 12.5)
            self.assertEqual(valid["geometry_lighter_pct"], 0)
            classification = sweep.frame_stats(path, trace_mode=5)[0]
            self.assertNotIn("geometry_changed_pct", classification)
            self.assertEqual(classification["geometry_depth_transitions"], {"255->0": 1})
            ray_classification = sweep.frame_stats(path, trace_mode=4)[0]
            self.assertEqual(ray_classification["geometry_ray_transitions"], {"255->0": 1})
            self.assertNotIn("geometry_depth_transitions", ray_classification)
            self.assertNotIn("occluded_pct", ray_classification)

    def test_bad_and_incomplete_pairs_are_skipped(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            (path / "snap_bad_rt_off.bmp").write_bytes(b"bad")
            (path / "snap_001_rt_off.bmp").write_bytes(b"bad")
            (path / "snap_001_rt_on.bmp").write_bytes(b"bad")
            self.assertEqual(sweep.frame_stats(path), [])


class BenchmarkEvidenceTests(unittest.TestCase):
    def test_blank_view_is_not_accepted(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "frame.bmp"
            Image.new("RGB", (40, 40), "black").save(path)
            self.assertFalse(bench.inspect_view(path)["usable"])
            Image.new("RGB", (40, 40), "white").save(path)
            self.assertTrue(bench.inspect_view(path)["usable"])
            path.write_bytes(b"partial")
            self.assertFalse(bench.inspect_view(path)["usable"])

    def test_readiness_requires_new_fresh_frames_and_current_map(self):
        old = b"[FBWIN] presented 60.00 fps, guest 60.00 fps, fresh 60.00 fps\n" * 3
        active = b"[WARP] scene ready -> Pa2_Courtyard\n"
        raw = old + active
        offset = len(raw)
        self.assertEqual(bench.map_and_fresh(raw, offset, "Pa2_Courtyard"), (True, False))
        raw += old
        self.assertEqual(bench.map_and_fresh(raw, offset, "Pa2_Courtyard"), (True, True))
        raw += b"[WARP] scene ready -> Pa3_FinalBattle\n"
        self.assertEqual(bench.map_and_fresh(raw, offset, "Pa2_Courtyard"), (False, True))

    def test_measurement_detects_stopped_or_missing_fresh_reports(self):
        monitor = bench.FreshFrameMonitor()
        good = b"[FBWIN] presented 60.00 fps, guest 60.00 fps, fresh 60.00 fps\n"
        zero = b"[FBWIN] presented 60.00 fps, guest 0.00 fps, fresh 0.00 fps\n"
        monitor.observe(good * 2, 2.0)
        self.assertEqual(monitor.failure(2.0), "")
        self.assertIn("reports stopped", monitor.failure(7.0))
        monitor.observe(good * 2 + zero * 2, 8.0)
        self.assertIn("fresh frames stopped", monitor.failure(8.0))
        monitor.observe(good * 2 + zero * 2 + good, 9.0)
        self.assertEqual(monitor.failure(9.0), "")
        self.assertIn("insufficient", bench.FreshFrameMonitor().failure(9.0))
        slow = bench.FreshFrameMonitor()
        slow.observe(b"[FBWIN] presented 0.10 fps, guest 0.10 fps, fresh 0.10 fps\n" * 2, 9.0)
        self.assertEqual(slow.failure(9.0), "")

    def test_benchmark_rejects_a_running_process_with_stopped_frames(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            binary = root / "binary"
            binary.write_bytes(b"test binary")
            preset = bench.PRESETS[4]
            run = root / preset["id"]
            log = run / "run.log"
            now = [0.0]
            measuring = [False]
            stopped = [False]
            good = b"[FBWIN] presented 60.00 fps, guest 60.00 fps, fresh 60.00 fps\n"
            frozen = b"[FBWIN] presented 60.00 fps, guest 0.00 fps, fresh 0.00 fps\n"

            def overlay(parent, level):
                target = parent / "root"
                target.mkdir()
                return target

            def sleep(seconds):
                now[0] += seconds
                if (run / "snap.trigger").exists():
                    (run / "snaps" / "snap_000.bmp").touch()
                if log.exists():
                    with log.open("ab") as out:
                        out.write(frozen if measuring[0] else good * 3)

            def popen(*args, **kwargs):
                with log.open("ab") as out:
                    out.write(b"[WARP] scene ready -> Pa2_Courtyard\n[NV2A CFG] rt=0(off)\n")
                proc = mock.Mock()
                proc.pid = 1234
                proc.poll.side_effect = lambda: 0 if stopped[0] else None
                proc.send_signal.side_effect = lambda sig: stopped.__setitem__(0, True)
                return proc

            def sample(pid):
                measuring[0] = True
                return 10.0, 100.0

            with mock.patch.object(bench, "clone_saves"), \
                 mock.patch.object(bench.wh, "prepare_overlay", side_effect=overlay), \
                 mock.patch.object(bench.subprocess, "Popen", side_effect=popen), \
                 mock.patch.object(bench.time, "monotonic", side_effect=lambda: now[0]), \
                 mock.patch.object(bench.time, "sleep", side_effect=sleep), \
                 mock.patch.object(bench, "sample_proc", side_effect=sample), \
                 mock.patch.object(bench, "inspect_view", return_value={"usable": True}):
                result = bench.run_preset(binary, root, preset, 4)
            self.assertTrue(result["active_map_ready"])
            self.assertFalse(result["measurement_valid"])
            self.assertIn("fresh frames stopped", result["failure"])

    def test_existing_preset_is_never_removed(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            old = root / "metal-4k-no-rt"
            old.mkdir()
            (old / "evidence").write_text("keep")
            with self.assertRaises(FileExistsError):
                bench.run_preset(root / "binary", root, bench.PRESETS[4], 3)
            self.assertEqual((old / "evidence").read_text(), "keep")

    def test_early_exit_does_not_become_a_measurement(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            binary = root / "binary"
            binary.write_bytes(b"test binary")

            def overlay(parent, level):
                target = parent / "root"
                target.mkdir()
                (target / "pad").write_text("")
                return target

            process = mock.Mock()
            process.poll.return_value = 1
            with mock.patch.object(bench, "clone_saves"), \
                 mock.patch.object(bench.wh, "prepare_overlay", side_effect=overlay), \
                 mock.patch.object(bench.subprocess, "Popen", return_value=process):
                result = bench.run_preset(binary, root, bench.PRESETS[4], 3)
            self.assertFalse(result["active_map_ready"])
            self.assertFalse(result["measurement_valid"])
            self.assertEqual(result["samples"], 0)
            self.assertIn("not observed", result["failure"])


if __name__ == "__main__":
    unittest.main()
