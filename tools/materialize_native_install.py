#!/usr/bin/env python3
"""Close a cached LLVM installation over its declared, pinned source headers.

CMake preserves symlinks from the source facade during header installation.
Reconstruct those headers using their relative names in the explicitly declared
source include tree, never by following an old workspace path from the install.
The unchanged build manifest must verify the finished regular-file installation.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import shutil
import sys

from native_link_inputs import (declared_members, expect, installed_tree, json_object,
                                link_inputs, read_declared_inputs, sha256)


def relative_path(path: Path, root: Path) -> Path:
    logical = path if not path.is_absolute() else path.relative_to(root)
    if logical == Path(".") or ".." in logical.parts:
        raise ValueError("native materialization paths must stay within the action execution root")
    return logical


def materialize(input_prefix: Path, output_prefix: Path, *, source_include_root: Path,
                source_manifest: Path, lock_file: Path, declared_inputs: list[str],
                declared_source_inputs: list[str], abi: str, api: int,
                ndk_revision: str, exec_root: Path | None = None) -> dict:
    root = (exec_root or Path.cwd()).absolute()
    source_logical = relative_path(source_include_root, root)
    input_logical = relative_path(input_prefix, root)
    output_logical = relative_path(output_prefix, root)
    if input_logical.is_relative_to(output_logical) or output_logical.is_relative_to(input_logical):
        raise ValueError("materialization input and output trees must be separate")
    if source_logical.is_relative_to(output_logical) or output_logical.is_relative_to(source_logical):
        raise ValueError("materialization must not overwrite its source tree")
    output = root / output_logical
    if output.is_symlink() or (output.exists() and (not output.is_dir() or any(output.iterdir()))):
        raise ValueError("materialization output must be a new or empty directory")

    lock = json_object(lock_file)
    expect(lock, {"schema_version": 1, "name": "LLVM", "module": "llvm-project"}, "LLVM lock")
    source = json_object(source_manifest)
    expect(source, {"schema_version": 1, **{key: lock[key] for key in (
        "module", "module_version", "llvm_version", "archive_integrity")}}, "LLVM source")

    public_headers = declared_members(source_logical, declared_source_inputs)
    tree = installed_tree(root / input_logical, input_logical, "llvm-build.json", declared_inputs)
    raw_manifest = tree.member("llvm-build.json")
    manifest = json_object(raw_manifest)
    expect(manifest, {"schema_version": 1, "name": "LLVM",
                      "lock_sha256": sha256(lock_file), "include_directory": "include"}, "LLVM")

    output.mkdir(parents=True, exist_ok=True)
    reconstructed = 0
    for relative in sorted(tree.declared_files):
        path = Path(relative)
        header = path.relative_to("include").as_posix() if path.is_relative_to("include") else None
        try:
            # Generated installed headers can share a relative name with a
            # Bazel source overlay. Preserve the actual installed bytes first.
            original = tree.member(relative)
        except ValueError:
            if header not in public_headers or not (tree.prefix / relative).is_symlink():
                raise
            # This exact relative source File is a declared action input. A
            # stale absolute link in the old cached installation is irrelevant.
            original = root / source_logical / header
            if not original.is_file():
                raise ValueError(f"missing declared LLVM source header: {header}")
            reconstructed += 1
        destination = output / path
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(original, destination)

    # Validate both the original recorded header digest and every archive, plus
    # the exact ABI/API/NDK/source lock. No rewritten manifest can hide a mismatch.
    _, verified = link_inputs(output_logical, kind="llvm", abi=abi, api=api,
                              ndk_revision=ndk_revision, lock_file=lock_file, exec_root=root)
    return {
        "schema_version": 1,
        "source_manifest_sha256": sha256(source_manifest),
        "lock_sha256": sha256(lock_file),
        "installation_manifest_sha256": verified["manifest_sha256"],
        "target": verified["target"],
        "reconstructed_source_headers": reconstructed,
        "installed_files": len(tree.declared_files),
        "regular_files_only": True,
        "original_manifest_preserved": sha256(raw_manifest) == verified["manifest_sha256"],
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input-prefix", type=Path, required=True)
    parser.add_argument("--output-prefix", type=Path, required=True)
    parser.add_argument("--source-include-root", type=Path, required=True)
    parser.add_argument("--source-manifest", type=Path, required=True)
    parser.add_argument("--lock-file", type=Path, required=True)
    parser.add_argument("--declared-inputs", type=Path, required=True)
    parser.add_argument("--declared-source-inputs", type=Path, required=True)
    parser.add_argument("--abi", choices=("arm64-v8a", "x86_64"), required=True)
    parser.add_argument("--api", type=int, default=37)
    parser.add_argument("--ndk-revision", required=True)
    parser.add_argument("--verification", type=Path, required=True)
    arguments = parser.parse_args()
    try:
        report = materialize(
            arguments.input_prefix, arguments.output_prefix,
            source_include_root=arguments.source_include_root,
            source_manifest=arguments.source_manifest, lock_file=arguments.lock_file,
            declared_inputs=read_declared_inputs(arguments.declared_inputs),
            declared_source_inputs=read_declared_inputs(arguments.declared_source_inputs),
            abi=arguments.abi, api=arguments.api, ndk_revision=arguments.ndk_revision)
        arguments.verification.parent.mkdir(parents=True, exist_ok=True)
        arguments.verification.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        print(f"Materialized and verified {report['installed_files']} LLVM installation files")
        return 0
    except (OSError, ValueError, KeyError) as error:
        print(f"native install materialization: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
