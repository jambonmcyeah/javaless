#!/usr/bin/env python3
"""Verify the exact versioned AIDL input closure without an Android SDK."""

import hashlib
import json
from pathlib import Path, PurePosixPath


def main() -> int:
    root = Path(__file__).absolute().parent
    manifest = json.loads((root / "UPSTREAM.json").read_text())
    expected = {}
    for record in manifest["files"]:
        path = PurePosixPath(record["path"])
        if path.is_absolute() or ".." in path.parts or str(path) in expected:
            raise ValueError("Invalid or duplicate AIDL source path")
        expected[str(path)] = record
    actual = {str(path.relative_to(root)) for path in (root / "aidl").rglob("*.aidl")}
    if actual != set(expected):
        raise ValueError("AIDL source closure differs from the pinned manifest")
    for name, record in expected.items():
        content = (root / name).read_bytes()
        if len(content) != record["bytes"] or hashlib.sha256(content).hexdigest() != record["sha256"]:
            raise ValueError("AIDL source hash differs: " + name)
    print(f"Verified {len(expected)} exact Android 17 service AIDL inputs")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
