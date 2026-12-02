#!/usr/bin/env python3
"""Verify the selected Binder source slice and its explicit exclusions."""
from __future__ import annotations

import hashlib
import json
from pathlib import Path, PurePosixPath


def main() -> int:
    # Do not resolve through Bazel's declared runfiles into the checkout.
    root = Path(__file__).absolute().parent
    manifest = json.loads((root / "UPSTREAM.json").read_text())
    records = manifest["files"] + manifest["adaptations"]
    failures = []
    seen = set()
    for record in records:
        relative = PurePosixPath(record["path"])
        if relative.is_absolute() or ".." in relative.parts or str(relative) in seen:
            failures.append(f"invalid or duplicate source path: {relative}")
            continue
        seen.add(str(relative))
        path = root / relative
        if not path.is_file():
            failures.append(f"missing source: {relative}")
        elif hashlib.sha256(path.read_bytes()).hexdigest() != record["sha256"]:
            failures.append(f"source hash differs: {relative}")
    excluded_files = set(manifest["selection"]["excluded_filenames"])
    excluded_dirs = set(manifest["selection"]["excluded_directories"])
    for path in (root / "upstream").rglob("*"):
        relative = path.relative_to(root)
        if path.is_file() and (path.name in excluded_files or excluded_dirs.intersection(relative.parts)):
            failures.append(f"excluded upstream input present: {relative}")
    for failure in failures:
        print(failure)
    if not failures:
        print(f"Verified {len(records)} selected AOSP Binder/import adaptation files")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
