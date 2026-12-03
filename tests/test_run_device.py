"""Regression checks for falsely successful emulator evidence, without a device."""

from pathlib import Path
import sys
import tempfile
import unittest
import zipfile


sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import run_device as device


MARKER = "BEGIN run_id=test-run"


def line(message, pid=200, tag="ExecApp"):
    return f"12-02 12:00:00.123 {pid:5} {pid:5} I {tag:<8}: {message}\n"


def startup(pid=200, mode="wrapped", omit=()):
    messages = [line(f"event=native_entry pid={pid} seq=42 mode={mode}", pid)]
    messages.extend(line("event=" + milestone
                         + (" type=android.graphics.Rect status=ok"
                            if milestone == "generated_codec_roundtrip" else ""), pid)
                    for milestone in device.REQUIRED_MILESTONES[1:] if milestone not in omit)
    return "".join(messages)


def run_log(body):
    return line(MARKER, pid=50, tag="ExecAppTest") + body


class NativeAbiTests(unittest.TestCase):
    def test_abis_require_both_native_images_inside_apk(self):
        with tempfile.TemporaryDirectory() as temporary:
            apk = Path(temporary) / "misleading-arm64-name.apk"
            with zipfile.ZipFile(apk, "w") as archive:
                archive.writestr("lib/x86_64/libnative_app.so", b"test")
                archive.writestr("lib/x86_64/libbootstrap.so", b"test")
                archive.writestr("lib/arm64-v8a/libbootstrap.so", b"incomplete")
                archive.writestr("assets/lib/arm64-v8a/libnative_app.so", b"not a native entry")
            self.assertEqual(device.apk_native_abis(apk), {"x86_64"})

    def test_native_bridge_abi_is_not_an_exec_match(self):
        with self.assertRaisesRegex(ValueError, "Native-bridge"):
            device.select_native_abi({"arm64-v8a"}, "x86_64,arm64-v8a", "x86_64")

    def test_each_supported_native_architecture(self):
        self.assertEqual(device.select_native_abi({"x86_64"}, "x86_64", "x86_64"), "x86_64")
        self.assertEqual(device.select_native_abi({"arm64-v8a"}, "arm64-v8a,armeabi-v7a", "aarch64"),
                         "arm64-v8a")


class MilestoneEvidenceTests(unittest.TestCase):
    def test_resumed_message_alone_cannot_pass(self):
        report = device.analyze_logs(run_log(line("event=native_entry pid=200 seq=42 mode=wrapped")
                                             + line("event=native_resumed")), MARKER)
        self.assertFalse(device.successful(report))

    def test_all_startup_events_are_required_and_are_not_pixel_proof(self):
        complete = device.analyze_logs(run_log(startup()), MARKER)
        self.assertTrue(device.successful(complete))
        self.assertFalse(complete["screen_pixels_verified"])
        for missing in device.REQUIRED_MILESTONES[1:]:
            with self.subTest(missing=missing):
                report = device.analyze_logs(run_log(startup(omit={missing})), MARKER)
                self.assertFalse(device.successful(report))

    def test_event_prefixes_or_wrong_tags_cannot_satisfy_milestones(self):
        logs = run_log(startup(omit={"frame_submitted"})
                       + line("event=frame_submitted_failed")
                       + line("bad_event=frame_submitted")
                       + line("event=frame_submitted", tag="OtherApp"))
        report = device.analyze_logs(logs, MARKER)
        self.assertFalse(report["milestones"]["frame_submitted"])
        self.assertFalse(device.successful(report))

    def test_generated_codec_requires_a_successful_postexec_rect_round_trip(self):
        prefix = "event=generated_codec_roundtrip"
        for message, pid, tag in (
            (prefix, 200, "ExecApp"),
            (prefix + " type=android.graphics.Rect status=failed", 200, "ExecApp"),
            (prefix + " type=android.graphics.Other status=ok", 200, "ExecApp"),
            (prefix + " type=android.graphics.Rect status=ok", 999, "ExecApp"),
            (prefix + " type=android.graphics.Rect status=ok", 200, "ExecAppBootstrap"),
        ):
            with self.subTest(message=message, pid=pid, tag=tag):
                logs = run_log(startup(omit={"generated_codec_roundtrip"}) + line(message, pid, tag))
                report = device.analyze_logs(logs, MARKER)
                self.assertFalse(report["milestones"]["generated_codec_roundtrip"])
                self.assertFalse(device.successful(report))
        report = device.analyze_logs(run_log(
            startup() + line(prefix + " type=android.graphics.Rect status=failed")), MARKER)
        self.assertFalse(device.successful(report))

    def test_prior_run_in_same_second_cannot_satisfy_current_run(self):
        logs = startup() + run_log(line("event=native_entry pid=300 seq=43 mode=wrapped", pid=300))
        report = device.analyze_logs(logs, MARKER)
        self.assertEqual(report["native_pid"], 300)
        self.assertFalse(report["milestones"]["native_resumed"])
        self.assertFalse(device.successful(report))

    def test_missing_marker_is_not_accepted(self):
        report = device.analyze_logs(startup(), MARKER)
        self.assertFalse(report["run_marker_observed"])
        self.assertFalse(device.successful(report))

    def test_unrelated_pid_cannot_complete_selected_native_process(self):
        logs = run_log(startup(omit={"window_added"}) + line("event=window_added", pid=999))
        report = device.analyze_logs(logs, MARKER)
        self.assertFalse(report["milestones"]["window_added"])
        self.assertFalse(device.successful(report))

    def test_native_entry_payload_pid_must_match_logger_pid(self):
        logs = run_log(startup().replace("pid=200", "pid=999"))
        report = device.analyze_logs(logs, MARKER)
        self.assertIsNone(report["native_pid"])
        self.assertFalse(device.successful(report))

    def test_automatic_restart_cannot_hide_a_failed_process(self):
        logs = run_log(startup(pid=100) + line("event=fatal reason=test", pid=100) + startup(pid=200))
        report = device.analyze_logs(logs, MARKER)
        self.assertEqual(report["native_entry_count"], 2)
        self.assertFalse(device.successful(report))

    def test_handoff_requires_matching_pid_and_start_sequence(self):
        for bootstrap_pid, sequence, expected in ((200, 42, True), (999, 42, False), (200, 99, False)):
            with self.subTest(pid=bootstrap_pid, sequence=sequence):
                logs = run_log(line(f"EXEC_BEGIN pid={bootstrap_pid} startSeq={sequence}",
                                    pid=bootstrap_pid, tag="ExecAppBootstrap") + startup(mode="handoff"))
                report = device.analyze_logs(logs, MARKER)
                self.assertEqual(report["same_pid_and_start_seq_handoff"], expected)
                self.assertEqual(device.successful(report), expected)

    def test_crash_or_anr_after_resume_cannot_pass(self):
        for crash in (line("Fatal signal 11 (SIGSEGV) in tid 200, pid 200", tag="libc"),
                      line("ANR in dev.execapp (dev.execapp/android.app.NativeActivity)",
                           pid=500, tag="ActivityManager"),
                      line("pid: 200, tid: 200, name: execapp-native", pid=600, tag="DEBUG")):
            with self.subTest(crash=crash):
                report = device.analyze_logs(run_log(startup() + crash), MARKER)
                self.assertFalse(device.successful(report))

    def test_input_exercise_requires_pixels_two_toggles_and_accepted_back(self):
        logs = run_log(startup() + line("event=touch_toggle toggled=1")
                       + line("event=touch_toggle toggled=0") + line("event=back_finish accepted=1")
                       + line("event=native_exit code=0"))
        report = device.analyze_logs(logs, MARKER)
        self.assertFalse(device.successful(report, exercise_input=True))
        report["screen_pixels_verified"] = True
        self.assertTrue(device.successful(report, exercise_input=True))
        report["clean_native_exit_observed"] = False
        self.assertFalse(device.successful(report, exercise_input=True))
        report["clean_native_exit_observed"] = True
        report["back_finish_accepted"] = False
        self.assertFalse(device.successful(report, exercise_input=True))
        report["back_finish_accepted"] = True
        report["touch_toggle_values"] = ["1"]
        self.assertFalse(device.successful(report, exercise_input=True))

    def test_color_proof_requires_a_visible_patch_not_a_few_matching_pixels(self):
        self.assertFalse(device.has_color({"teal": 1, "purple": 0}, "teal"))
        self.assertFalse(device.has_color({"teal": 500, "purple": 1000}, "teal"))
        self.assertTrue(device.has_color({"teal": 10000, "purple": 0}, "teal"))

    def test_sdk_input_requires_distinct_handled_down_events_and_pixel_proof(self):
        completion = line("event=back_finish accepted=1") + line("event=native_exit code=0")
        down = "event=application_input kind=motion action=0 handled=1 seq="
        logs = run_log(startup() + line(down + "1") + line(down + "2") + completion)
        report = device.analyze_logs(logs, MARKER)
        self.assertEqual(report["handled_motion_down_count"], 2)
        self.assertFalse(device.successful(report, exercise_input=True))
        report["screen_pixels_verified"] = True
        self.assertTrue(device.successful(report, exercise_input=True))
        for second in (down + "1", down + "0", down + "bad",
                       down.replace("handled=1", "handled=0") + "2",
                       down.replace("action=0", "action=1") + "2",
                       down.replace("kind=motion", "kind=key") + "2"):
            with self.subTest(second=second):
                report = device.analyze_logs(
                    run_log(startup() + line(down + "1") + line(second) + completion), MARKER)
                report["screen_pixels_verified"] = True
                self.assertFalse(device.successful(report, exercise_input=True))


if __name__ == "__main__":
    unittest.main()
