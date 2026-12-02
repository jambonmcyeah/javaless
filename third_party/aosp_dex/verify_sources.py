#!/usr/bin/env python3
"""Verify the selected source slice against its checked-in provenance."""
from __future__ import annotations

import hashlib
import json
from pathlib import Path, PurePosixPath


def main() -> int:
    # Preserve Bazel's declared runfiles tree; resolving this symlink would
    # read the checkout directly during a local test.
    root = Path(__file__).absolute().parent
    manifest = json.loads((root / "UPSTREAM.json").read_text())
    failures = []
    records = manifest["files"] + manifest["adaptations"]
    for record in records:
        relative = PurePosixPath(record["path"])
        if relative.is_absolute() or ".." in relative.parts:
            failures.append(f"invalid source path: {relative}")
            continue
        path = root / relative
        if not path.is_file():
            failures.append(f"missing source: {relative}")
            continue
        actual = hashlib.sha256(path.read_bytes()).hexdigest()
        if actual != record["sha256"]:
            failures.append(f"source hash differs: {relative}")
    for failure in failures:
        print(failure)
    if not failures:
        print(f"Verified {len(records)} selected AOSP/import adaptation files")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
