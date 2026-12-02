#!/usr/bin/env python3
"""Expose a resolved source tree as declared Bazel input files.

Every directory is real and each source file is a symlink. Omitting nested
BUILD files prevents the source project's own Bazel packages from interrupting
the facade's recursive filegroup. No source is fetched or modified.
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path


def expose_source_tree(source: Path, destination: Path, include: list[str] | None = None) -> int:
    source = source.resolve(strict=True)
    destination = destination.resolve(strict=False)
    if not source.is_dir():
        raise ValueError("Source root must be a directory")
    if destination == source or source in destination.parents:
        raise ValueError("Source facade must be outside its source tree")
    if destination.exists():
        raise ValueError("Source facade destination already exists")
    destination.mkdir(parents=True)
    selected = list(source.iterdir())
    if include is not None:
        if not include or len(include) != len(set(include)):
            raise ValueError("Source selections must be nonempty and unique")
        if any(Path(name).name != name or name in {"", ".", ".."} for name in include):
            raise ValueError("Source selections must name top-level files or directories")
        selected = [source / name for name in include]
    count = 0

    def expose_file(child: Path) -> None:
        nonlocal count
        if child.name in {"BUILD", "BUILD.bazel"}:
            return
        if not child.is_file():
            raise ValueError(f"Source contains a missing or non-file entry: {child.relative_to(source)}")
        if child.is_symlink() and not child.resolve(strict=True).is_relative_to(source):
            raise ValueError(f"Source file symlink leaves the source tree: {child.relative_to(source)}")
        target = destination / child.relative_to(source)
        target.parent.mkdir(parents=True, exist_ok=True)
        target.symlink_to(child)
        count += 1

    # The source is a checksum-pinned archive already resolved by Bazel. LLVM's
    # archive contains no directory symlinks. Reject them rather than creating
    # undeclared directory aliases or following a possible recursion cycle.
    for entry in sorted(selected):
        if not entry.is_dir():
            expose_file(entry)
            continue
        if entry.is_symlink():
            raise ValueError(f"Source contains a directory symlink: {entry.relative_to(source)}")
        for directory, subdirectories, files in os.walk(entry, followlinks=False):
            current = Path(directory)
            target = destination / current.relative_to(source)
            target.mkdir(parents=True, exist_ok=True)
            for name in sorted(subdirectories):
                child = current / name
                if child.is_symlink():
                    raise ValueError(f"Source contains a directory symlink: {child.relative_to(source)}")
            subdirectories.sort()
            for name in sorted(files):
                expose_file(current / name)
    return count


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--destination", type=Path, required=True)
    parser.add_argument("--include", action="append", help="Top-level source entry to expose; repeat for each required component")
    arguments = parser.parse_args()
    count = expose_source_tree(arguments.source, arguments.destination, arguments.include)
    print(f"Exposed {count} source files")


if __name__ == "__main__":
    main()
