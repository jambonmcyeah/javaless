#!/usr/bin/env python3
"""Apply repository-owned Bazel definitions to already resolved LLVM sources.

Source directories are real and source files are symlinks. Replacing a build
file unlinks that facade member first, so no write can modify the BCR cache.
Only the selected backend is enabled; TableGen stays an execution-platform tool.
"""

from __future__ import annotations

import argparse
import base64
import hashlib
import importlib.util
import json
from pathlib import Path, PurePosixPath
import re
import sys


SOURCE_ENTRIES = ("llvm", "lld", "cmake", "third-party", "LICENSE.TXT")


def sha256(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def overlay_path(value: str) -> PurePosixPath:
    path = PurePosixPath(value)
    if not value or path.is_absolute() or any(part in ("", ".", "..") for part in value.split("/")) or "\\" in value:
        raise ValueError("Overlay files must use normalized relative paths")
    return path


def expose_function(path: Path):
    specification = importlib.util.spec_from_file_location("llvm_source_overlay_exposer", path)
    if specification is None or specification.loader is None:
        raise ValueError("Cannot load the declared source exposer")
    module = importlib.util.module_from_spec(specification)
    specification.loader.exec_module(module)
    return module.expose_source_tree


def construct(source: Path, destination: Path, overlay: list[dict], upstream_path: Path,
              lock_path: Path, target: str, expose) -> dict:
    if target not in ("AArch64", "X86"):
        raise ValueError("LLVM source repository must select AArch64 or X86")
    source = source.resolve(strict=True)
    destination = destination.resolve(strict=True)
    if destination == source or source in destination.parents:
        raise ValueError("LLVM overlay destination must be outside the source repository")
    lock = json.loads(lock_path.read_text())
    upstream = json.loads(upstream_path.read_text())
    for key in ("module", "module_version", "llvm_version", "archive_integrity", "archive_url"):
        if upstream.get(key) != lock.get(key):
            raise ValueError("Vendored LLVM overlay " + key + " does not match the source lock")
    archive_sha256 = base64.b64decode(lock["archive_integrity"].removeprefix("sha256-"), validate=True).hex()
    if upstream.get("archive_sha256") != archive_sha256:
        raise ValueError("Vendored LLVM overlay archive checksum differs from the source lock")
    module = (source / "MODULE.bazel").read_text()
    if not re.search(r'\bversion\s*=\s*"' + re.escape(lock["module_version"]) + '"', module):
        raise ValueError("Resolved LLVM source module version differs from the source lock")
    for project in ("llvm", "lld"):
        if not (source / project / "CMakeLists.txt").is_file():
            raise ValueError("Missing pinned LLVM source project: " + project)
    members: dict[str, Path] = {}
    for entry in overlay:
        relative = overlay_path(entry["path"]).as_posix()
        if relative in members:
            raise ValueError("Duplicate vendored LLVM overlay path: " + relative)
        if relative not in upstream["baseline_files"]:
            raise ValueError("Vendored LLVM overlay path has no recorded origin: " + relative)
        path = Path(entry["file"]).resolve(strict=True)
        if not path.is_file():
            raise ValueError("Missing vendored LLVM build definition: " + relative)
        members[relative] = path
    required = {"BUILD.bazel", "llvm/BUILD.bazel", "lld/BUILD.bazel", "llvm/targets.bzl"}
    if not required <= members.keys():
        raise ValueError("Vendored LLVM overlay omits required build definitions")
    for entry in SOURCE_ENTRIES:
        if (destination / entry).exists() or (destination / entry).is_symlink():
            raise ValueError("Refusing to overwrite an existing LLVM source destination: " + entry)

    stage = destination / "_llvm_source_stage"
    count = expose(source, stage, list(SOURCE_ENTRIES))
    for child in sorted(stage.iterdir()):
        child.rename(destination / child.name)
    stage.rmdir()

    hashes = {}
    for relative, source_file in sorted(members.items()):
        output = destination / relative
        output.parent.mkdir(parents=True, exist_ok=True)
        if output.is_symlink() or output.is_file():
            output.unlink()
        elif output.exists():
            raise ValueError("Overlay file collides with a source directory: " + relative)
        output.write_bytes(source_file.read_bytes())
        output.chmod(0o644)
        hashes[relative] = sha256(output)

    backend_file = destination / "llvm/targets.bzl"
    backend_file.write_text('# Generated from the repository target attribute.\nllvm_targets = ["' + target + '"]\n')
    root_build = destination / "BUILD.bazel"
    root_build.write_text(root_build.read_text() +
                         '\nexports_files(["source.json"], visibility = ["//visibility:public"])\n')
    metadata = {
        "schema_version": 1, "module": lock["module"], "module_version": lock["module_version"],
        "llvm_version": lock["llvm_version"], "archive_integrity": lock["archive_integrity"],
        "archive_sha256": archive_sha256, "source_root": ".", "source_entries": list(SOURCE_ENTRIES),
        "build_system": "bazel-native", "native_target": target, "target": target, "lld_drivers": ["ELF"],
        "source_file_count": count, "lock_sha256": sha256(lock_path),
        "overlay_upstream_sha256": sha256(upstream_path), "overlay_files_sha256": hashes,
        "generated_files_sha256": {"llvm/targets.bzl": sha256(backend_file), "BUILD.bazel": sha256(root_build)},
    }
    (destination / "source.json").write_text(json.dumps(metadata, indent=2, sort_keys=True) + "\n")
    return metadata


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--destination", type=Path, required=True)
    parser.add_argument("--overlay-inputs", type=Path, required=True)
    parser.add_argument("--upstream", type=Path, required=True)
    parser.add_argument("--lock", type=Path, required=True)
    parser.add_argument("--target", choices=("AArch64", "X86"), required=True)
    parser.add_argument("--exposer", type=Path, required=True)
    args = parser.parse_args()
    try:
        metadata = construct(args.source, args.destination, json.loads(args.overlay_inputs.read_text()),
                             args.upstream, args.lock, args.target, expose_function(args.exposer))
        print(json.dumps({"native_target": args.target, "source_file_count": metadata["source_file_count"]}))
        return 0
    except (OSError, ValueError, KeyError) as error:
        print("llvm_source_overlay: " + str(error), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
