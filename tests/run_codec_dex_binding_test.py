#!/usr/bin/env python3
"""Bind semantic records to both pinned Android 17 framework DEX fixtures.

The shared corpus reader verifies exact JAR/DEX hashes before the C++ probe uses
AOSP libdexfile. This establishes DEX field dataflow, not a physical-device IPC
round trip or a Java-generated Parcel oracle.
"""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).absolute().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from test_framework_corpus import extract_dex, load_manifest, verify_archive


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--manifest", type=Path, default=ROOT / "tests/frameworks/manifest.json")
    parser.add_argument("--output", type=Path)
    arguments = parser.parse_args()
    probe = arguments.probe.absolute()
    reports = []
    seen_archives = set()
    for label, archive, expected in load_manifest(arguments.manifest):
        # Legacy snapshot scenarios do not change this direct field-binding test.
        if archive in seen_archives:
            continue
        seen_archives.add(archive)
        report = {"label": label, "scope": "verified DEX semantic field binding"}
        with tempfile.TemporaryDirectory(prefix="codec-dex-", dir=os.environ.get("TEST_TMPDIR")) as scratch:
            inputs = extract_dex(archive, Path(scratch), report)
            verify_archive(report, expected)
            result = subprocess.run([str(probe), *map(str, inputs)], text=True, capture_output=True, timeout=60)
            report.update({"exit_code": result.returncode, "stdout": result.stdout, "stderr": result.stderr})
            print(f"[{label}] {archive} SHA256={report['jar']['sha256']}", flush=True)
            print(result.stdout, end="", flush=True)
            print(result.stderr, end="", file=sys.stderr, flush=True)
            reports.append(report)
    if arguments.output:
        arguments.output.parent.mkdir(parents=True, exist_ok=True)
        arguments.output.write_text(json.dumps({"fixtures": reports}, indent=2) + "\n")
    return 0 if reports and all(report["exit_code"] == 0 for report in reports) else 1


if __name__ == "__main__":
    raise SystemExit(main())
