#!/usr/bin/env python3
"""Install the no-DEX POC and collect Android 17 runtime and screenshot evidence.

Use --emulator-only to require an emulator and --exercise-input to test two
color-changing touches and Back. No root, run-as, debugger, or policy changes
are used. A log message is never treated as proof of displayed pixels.
"""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import re
import shlex
import subprocess
import sys
import time
import uuid
import zipfile


PACKAGE = "dev.execapp"
COMPONENT = PACKAGE + "/android.app.NativeActivity"
SUPPORTED_ABIS = {"arm64-v8a", "x86_64"}
REQUIRED_MILESTONES = (
    "native_entry", "generated_codec_roundtrip", "attach_returned", "native_bound", "window_added",
    "window_relayout", "frame_submitted", "native_launched", "native_resumed",
)
MILESTONES = REQUIRED_MILESTONES + ("application_input", "touch_toggle", "back_finish", "native_exit")
LOG_LINE = re.compile(
    r"^\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d+\s+"
    r"(?P<pid>\d+)\s+\d+\s+[VDIWEFAS]\s+(?P<tag>[^:]+):\s?(?P<message>.*)$"
)
EVENT = re.compile(r"(?:^|\s)event=([A-Za-z_][A-Za-z_0-9]*)(?=\s|$)")
COLORS = {"teal": (38, 192, 176), "purple": (151, 105, 242)}


def apk_native_abis(apk: Path) -> set[str]:
    """Require both native images, rather than trusting a filename or ABI claim."""
    with zipfile.ZipFile(apk) as archive:
        names = set(archive.namelist())
    return {abi for abi in SUPPORTED_ABIS
            if all(f"lib/{abi}/{name}" in names
                   for name in ("libbootstrap.so", "libnative_app.so"))}


def select_native_abi(apk_abis: set[str], device_abis: str, kernel_arch: str) -> str:
    # Native-bridge ABIs can appear in abilist but cannot make execve translate an
    # incompatible ELF. Match the kernel's architecture as well as Android's ABI.
    native = {"aarch64": "arm64-v8a", "arm64": "arm64-v8a",
              "x86_64": "x86_64"}.get(kernel_arch.strip())
    reported = set(device_abis.strip().split(","))
    if native not in apk_abis or native not in reported:
        raise ValueError(f"No native exec ABI match: APK={sorted(apk_abis)}, "
                         f"device={device_abis!r}, kernel={kernel_arch!r}. "
                         "Native-bridge translation is not an execve test.")
    return native


def field(message: str, name: str) -> str | None:
    match = re.search(r"(?:^|\s)" + re.escape(name) + r"=([^\s]+)", message)
    return match.group(1) if match else None


def analyze_logs(logs: str, marker: str | None = None) -> dict:
    all_records = []
    records = []
    marker_seen = marker is None
    for line in logs.splitlines():
        match = LOG_LINE.match(line)
        if not match:
            continue
        record = match.groupdict()
        record["pid"] = int(record["pid"])
        record["tag"] = record["tag"].strip()
        record["line"] = line
        if record["tag"] == "ExecAppTest" and record["message"] == marker:
            all_records.clear()
            records.clear()
            marker_seen = True
            continue
        if marker_seen:
            all_records.append(record)
        if marker_seen and record["tag"] in {"ExecApp", "ExecAppBootstrap"}:
            event = EVENT.search(record["message"])
            record["event"] = event.group(1) if event else None
            records.append(record)
    entries = [record for record in records
               if record["tag"] == "ExecApp" and record["event"] == "native_entry"
               and field(record["message"], "pid") == str(record["pid"])]
    entry = entries[-1] if entries else None
    native_pid = entry["pid"] if entry else None
    scoped = [record for record in records if record["pid"] == native_pid]
    # Milestones before this native entry cannot belong to the replacement image.
    runtime = scoped[scoped.index(entry):] if entry else []
    events = [record["event"] for record in runtime if record["tag"] == "ExecApp"]
    errors = [record["line"] for record in (scoped if entry else records)
              if record["event"] == "fatal"
              or (record["event"] and record["event"].endswith("_failed"))
              or (record["event"] == "generated_codec_roundtrip"
                  and field(record["message"], "status") != "ok")
              or "BOOTSTRAP_FAILED:" in record["message"]]
    for record in all_records:
        message = record["message"]
        native_crash = native_pid is not None and record["pid"] == native_pid and any(
            text in message for text in ("Fatal signal ", "FATAL EXCEPTION", "CANNOT LINK EXECUTABLE"))
        linker_failure = "CANNOT LINK EXECUTABLE" in message and "libnative_app.so" in message
        anr = bool(re.search(r"\bANR in " + re.escape(PACKAGE) + r"(?:\s|$|\()", message))
        tombstone = (record["tag"] == "DEBUG" and native_pid is not None
                     and re.search(r"\bpid: " + str(native_pid) + r",", message))
        if native_crash or linker_failure or anr or tombstone:
            errors.append(record["line"])
    if not marker_seen:
        errors.append("The unique run marker is missing from logcat; run isolation cannot be verified.")
    if len(entries) > 1:
        errors.append("Multiple native entries in this run; refusing to combine restarted processes.")
    before = [record for record in scoped if record["message"].startswith("EXEC_BEGIN ")]
    handoff = bool(entry and field(entry["message"], "mode") == "handoff" and any(
        field(record["message"], "pid") == str(native_pid)
        and field(record["message"], "startSeq") == field(entry["message"], "seq")
        for record in before))
    touches = [field(record["message"], "toggled") for record in runtime
               if record["tag"] == "ExecApp" and record["event"] == "touch_toggle"]
    handled_motion_down = {field(record["message"], "seq") for record in runtime
                           if record["tag"] == "ExecApp" and record["event"] == "application_input"
                           and field(record["message"], "kind") == "motion"
                           and field(record["message"], "action") == "0"
                           and field(record["message"], "handled") == "1"
                           and re.fullmatch(r"[1-9][0-9]*", field(record["message"], "seq") or "")}
    accepted_back = any(record["event"] == "back_finish"
                        and field(record["message"], "accepted") == "1" for record in runtime)
    clean_exit = any(record["event"] == "native_exit"
                     and field(record["message"], "code") == "0" for record in runtime)
    milestones = {name: name in events for name in MILESTONES}
    milestones["generated_codec_roundtrip"] = any(
        record["tag"] == "ExecApp" and record["event"] == "generated_codec_roundtrip"
        and field(record["message"], "type") == "android.graphics.Rect"
        and field(record["message"], "status") == "ok" for record in runtime)
    return {
        "run_marker_observed": marker_seen,
        "native_pid": native_pid,
        "native_entry_count": len(entries),
        "mode": field(entry["message"], "mode") if entry else None,
        "milestones": milestones,
        "errors": errors,
        "same_pid_and_start_seq_handoff": handoff,
        "rendering_submission_observed": milestones["frame_submitted"],
        "touch_round_trip_observed": bool(touches or handled_motion_down),
        "touch_toggle_values": touches,
        "handled_motion_down_count": len(handled_motion_down),
        "back_finish_accepted": accepted_back,
        "clean_native_exit_observed": clean_exit,
        "screen_pixels_verified": False,
    }


def successful(evidence: dict, exercise_input: bool = False) -> bool:
    if (not evidence.get("run_marker_observed") or not evidence.get("native_pid")
            or evidence.get("native_entry_count") != 1):
        return False
    if evidence.get("errors") or not all(evidence.get("milestones", {}).get(name, False)
                                         for name in REQUIRED_MILESTONES):
        return False
    if evidence.get("mode") == "handoff" and not evidence.get("same_pid_and_start_seq_handoff"):
        return False
    if exercise_input:
        return bool(evidence.get("screen_pixels_verified")
                    and (evidence.get("touch_toggle_values", [])[-2:] == ["1", "0"]
                         or evidence.get("handled_motion_down_count", 0) >= 2)
                    and evidence.get("back_finish_accepted")
                    and evidence.get("clean_native_exit_observed"))
    return True


class Adb:
    def __init__(self, program: str, serial: str | None, timeout: int = 60):
        self.prefix = [program] + (["-s", serial] if serial else [])
        self.timeout = timeout

    def call(self, *command: str, check: bool = True, binary: bool = False) -> str | bytes:
        arguments = list(command)
        if arguments and arguments[0] == "shell":
            arguments = ["shell", " ".join(shlex.quote(part) for part in arguments[1:])]
        result = subprocess.run(self.prefix + arguments, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, timeout=self.timeout)
        if check and result.returncode:
            detail = (result.stdout + result.stderr).decode("utf-8", errors="replace")
            raise RuntimeError("adb " + " ".join(command) + "\n" + detail)
        if binary:
            return result.stdout
        return (result.stdout + result.stderr).decode("utf-8", errors="replace")

    def screenshot(self, destination: Path) -> None:
        data = self.call("exec-out", "screencap", "-p", binary=True)
        if not data.startswith(b"\x89PNG\r\n\x1a\n"):
            raise RuntimeError("screencap did not return a PNG")
        destination.write_bytes(data)


def screenshot_colors(path: Path) -> dict:
    from PIL import Image
    with Image.open(path) as source:
        image = source.convert("RGB")
        histogram = image.getcolors(image.width * image.height)
        counts = {name: sum(count for count, pixel in histogram
                            if all(abs(pixel[i] - color[i]) <= 4 for i in range(3)))
                  for name, color in COLORS.items()}
        return {"width": image.width, "height": image.height, **counts}


def has_color(counts: dict, expected: str) -> bool:
    other = "purple" if expected == "teal" else "teal"
    return counts.get(expected, 0) > 100 and counts.get(expected, 0) > counts.get(other, 0)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("apk", type=Path)
    parser.add_argument("--serial", help="adb device serial")
    parser.add_argument("--adb", default="adb", help="adb executable or compatible wrapper")
    parser.add_argument("--seconds", type=int, default=25, help="observation/startup limit, 1..1800 seconds")
    parser.add_argument("--input-timeout", type=int, default=15,
                        help="limit for each screenshot transition and Back, 1..120 seconds")
    parser.add_argument("--adb-timeout", type=int, default=60,
                        help="limit for each adb command, 1..300 seconds")
    parser.add_argument("--output", type=Path, default=Path("device-evidence"))
    parser.add_argument("--no-install", action="store_true", help="observe an installed build; APK still required for ABI verification")
    parser.add_argument("--emulator-only", action="store_true", help="require ro.kernel.qemu=1")
    parser.add_argument("--exercise-input", action="store_true", help="verify screenshot colors, two taps, and Back (requires Pillow)")
    args = parser.parse_args()
    if not 1 <= args.seconds <= 1800:
        parser.error("--seconds must be in 1..1800")
    if not 1 <= args.input_timeout <= 120:
        parser.error("--input-timeout must be in 1..120")
    if not 1 <= args.adb_timeout <= 300:
        parser.error("--adb-timeout must be in 1..300")
    if not args.apk.is_file():
        parser.error(f"APK does not exist: {args.apk}")
    args.output.mkdir(parents=True, exist_ok=True)
    # Only replace files owned by this collector, so a failed attempt cannot
    # accidentally deliver an older run's screenshot or log as current evidence.
    for name in ("before.png", "after-touch.png", "restored.png", "after-back.png",
                 "screenshot.png", "logcat.txt", "logcat-full.txt", "launch.txt",
                 "activities.txt", "processes.txt", "package.txt", "window.txt",
                 "input.txt", "result.json"):
        (args.output / name).unlink(missing_ok=True)
    adb = Adb(args.adb, args.serial, args.adb_timeout)
    marker = "BEGIN run_id=" + uuid.uuid4().hex
    evidence = {"observed_at": datetime.now(timezone.utc).isoformat(),
                "apk": str(args.apk.absolute()),
                "apk_sha256": hashlib.sha256(args.apk.read_bytes()).hexdigest(),
                "exercise_input": args.exercise_input,
                "startup_timeout_seconds": args.seconds,
                "input_timeout_seconds": args.input_timeout,
                "adb_timeout_seconds": args.adb_timeout,
                "run_marker": marker, "screen_pixels_verified": False}
    run_errors = []
    diagnostic_errors = []
    screenshots = {}
    since = None
    marker_written = False
    device_ready = False
    logs = ""
    full_logs = ""

    def read_logs() -> str:
        return adb.call("shell", "logcat", "-b", "all", "-d", "-v", "threadtime",
                        "-T", since, "ExecApp:V", "ExecAppBootstrap:V", "ExecAppTest:V", "*:S")

    def capture_color(name: str, expected: str) -> dict:
        deadline = time.monotonic() + args.input_timeout
        while True:
            adb.screenshot(args.output / name)
            counts = screenshot_colors(args.output / name)
            screenshots[name] = counts
            if has_color(counts, expected):
                return counts
            if time.monotonic() >= deadline:
                raise RuntimeError(f"{name}: expected visible {expected} pixels; counts={counts}")
            time.sleep(0.5)

    try:
        adb.call("get-state")
        device_ready = True
        api = adb.call("shell", "getprop", "ro.build.version.sdk").strip()
        if api != "37":
            raise RuntimeError(f"Requires Android 17/API37; device reports {api!r}")
        abis = adb.call("shell", "getprop", "ro.product.cpu.abilist").strip()
        kernel_arch = adb.call("shell", "uname", "-m").strip()
        apk_abis = apk_native_abis(args.apk)
        native_abi = select_native_abi(apk_abis, abis, kernel_arch)
        emulator = adb.call("shell", "getprop", "ro.kernel.qemu").strip() == "1"
        evidence.update({"sdk": api, "abi": abis, "apk_abis": sorted(apk_abis),
                         "native_abi": native_abi, "kernel_arch": kernel_arch,
                         "is_emulator": emulator,
                         "fingerprint": adb.call("shell", "getprop", "ro.build.fingerprint").strip()})
        if args.emulator_only and not emulator:
            raise RuntimeError("--emulator-only requires ro.kernel.qemu=1")
        if args.exercise_input:
            try:
                import PIL.Image  # noqa: F401 - fail before injecting input if proof is unavailable
            except ImportError as error:
                raise RuntimeError("--exercise-input requires Pillow for screenshot pixel verification") from error
        if not args.no_install:
            print(adb.call("install", "-r", str(args.apk.absolute())), end="", flush=True)
        adb.call("shell", "am", "force-stop", PACKAGE)
        since = adb.call("shell", "date", "+%m-%d %H:%M:%S.000").strip()
        # A unique log marker excludes previous launches even within this second.
        adb.call("shell", "log", "-t", "ExecAppTest", marker)
        marker_written = True
        launch = adb.call("shell", "am", "start", "-n", COMPONENT)
        (args.output / "launch.txt").write_text(launch)
        print(launch, end="", flush=True)
        if re.search(r"(?:^|\n)(?:Error|Exception)", launch):
            raise RuntimeError("Activity launch failed; see launch.txt")
        deadline = time.monotonic() + args.seconds
        print(f"Observing one native process for up to {args.seconds}s.", flush=True)
        while True:
            logs = read_logs()
            observation = analyze_logs(logs, marker)
            if observation["errors"]:
                break
            if args.exercise_input and all(observation["milestones"][name] for name in REQUIRED_MILESTONES):
                break
            if time.monotonic() >= deadline:
                break
            time.sleep(1)
        if args.exercise_input:
            if not successful(observation):
                raise RuntimeError("Native startup did not pass all required milestones; input exercise skipped")
            before = capture_color("before.png", "teal")
            (args.output / "screenshot.png").write_bytes((args.output / "before.png").read_bytes())
            x, y = before["width"] // 2, before["height"] // 2
            adb.call("shell", "input", "tap", str(x), str(y))
            capture_color("after-touch.png", "purple")
            adb.call("shell", "input", "tap", str(x), str(y))
            capture_color("restored.png", "teal")
            adb.call("shell", "input", "keyevent", "KEYCODE_BACK")
            back_deadline = time.monotonic() + args.input_timeout
            while time.monotonic() < back_deadline:
                logs = read_logs()
                back = analyze_logs(logs, marker)
                if back["errors"] or back["milestones"]["native_exit"]:
                    break
                time.sleep(0.5)
            adb.screenshot(args.output / "after-back.png")
        else:
            adb.screenshot(args.output / "screenshot.png")
    except (OSError, RuntimeError, ValueError, zipfile.BadZipFile, subprocess.TimeoutExpired) as error:
        run_errors.append(str(error))
    finally:
        if device_ready:
            if since:
                try:
                    full_logs = adb.call("shell", "logcat", "-b", "all", "-d", "-v", "threadtime", "-T", since)
                    (args.output / "logcat-full.txt").write_text(full_logs)
                    logs = "\n".join(line for line in full_logs.splitlines()
                                     if (match := LOG_LINE.match(line))
                                     and match.group("tag").strip() in {"ExecApp", "ExecAppBootstrap", "ExecAppTest"}) + "\n"
                except (OSError, RuntimeError, subprocess.TimeoutExpired) as error:
                    diagnostic_errors.append("logcat: " + str(error))
            for filename, command in (
                ("activities.txt", ("dumpsys", "activity", "activities")),
                ("processes.txt", ("dumpsys", "activity", "processes")),
                ("package.txt", ("dumpsys", "package", PACKAGE)),
                ("window.txt", ("dumpsys", "window")),
                ("input.txt", ("dumpsys", "input")),
            ):
                try:
                    (args.output / filename).write_text(adb.call("shell", *command))
                except (OSError, RuntimeError, subprocess.TimeoutExpired) as error:
                    diagnostic_errors.append(filename + ": " + str(error))
            if not (args.output / "screenshot.png").exists():
                try:
                    adb.screenshot(args.output / "screenshot.png")
                except (OSError, RuntimeError, subprocess.TimeoutExpired) as error:
                    diagnostic_errors.append("screenshot: " + str(error))
    (args.output / "logcat.txt").write_text(logs)
    evidence.update(analyze_logs(full_logs or logs, marker if marker_written else None))
    evidence["errors"].extend(run_errors)
    evidence["diagnostic_errors"] = diagnostic_errors
    evidence["screenshots"] = screenshots
    evidence["screen_pixels_verified"] = bool(args.exercise_input and all(
        has_color(screenshots.get(name, {}), color)
        for name, color in (("before.png", "teal"), ("after-touch.png", "purple"), ("restored.png", "teal"))))
    evidence["success"] = successful(evidence, args.exercise_input)
    (args.output / "result.json").write_text(json.dumps(evidence, indent=2) + "\n")
    print(logs, end="")
    print(json.dumps(evidence, indent=2))
    return 0 if evidence["success"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
