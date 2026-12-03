#!/usr/bin/env python3
"""Verify selected AOSP AIDL source/adaptation bytes from declared runfiles."""
from __future__ import annotations

import hashlib
import json
from pathlib import Path, PurePosixPath


def main() -> int:
    root = Path(__file__).absolute().parent
    manifest = json.loads((root / "UPSTREAM.json").read_text())
    records = manifest["files"] + manifest["adaptations"]
    failures = []
    for record in records:
        relative = PurePosixPath(record["path"])
        if relative.is_absolute() or ".." in relative.parts:
            failures.append(f"invalid source path: {relative}")
            continue
        path = root / relative
        if not path.is_file():
            failures.append(f"missing source: {relative}")
            continue
        contents = path.read_bytes()
        if hashlib.sha256(contents).hexdigest() != record["sha256"]:
            failures.append(f"source hash differs: {relative}")
        if "bytes" in record and len(contents) != record["bytes"]:
            failures.append(f"source size differs: {relative}")
    for failure in failures:
        print(failure)
    if not failures:
        print(f"Verified {len(records)} selected AOSP AIDL/source adaptation files")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
