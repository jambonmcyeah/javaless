#!/usr/bin/env python3
"""Record native Bazel LLVM/LLD archives without configuring or compiling them."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re


def read_json(path: str | Path) -> dict:
    return json.loads(Path(path).read_text(encoding="utf-8"))


def sha256(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def record(plan_path: Path, output: Path) -> None:
    plan = read_json(plan_path)
    lock = read_json(plan["source_lock"])
    source = read_json(plan["source_manifest"])
    host = read_json(plan["host_manifest"])
    toolchain = read_json(plan["toolchain_config"])
    properties = Path(plan["ndk_properties"]).read_text(encoding="utf-8")
    revision = re.search(r"^Pkg\.Revision\s*=\s*(\S+)\s*$", properties, re.MULTILINE)
    if not revision:
        raise ValueError("NDK source.properties does not identify its package revision")
    target = plan["target"]
    if plan.get("schema_version") != 1:
        raise ValueError("Unsupported native LLVM provenance plan")
    expected_backend = {"arm64-v8a": "AArch64", "x86_64": "X86"}.get(target.get("abi"))
    if expected_backend is None or target.get("backend") != expected_backend or target.get("api") != 37:
        raise ValueError("Unsupported native LLVM target")
    if toolchain.get("abi") != target["abi"] or toolchain.get("native_api") != 37:
        raise ValueError("Native LLVM toolchain does not match the APK target")
    for key in ("module_version", "llvm_version", "archive_integrity"):
        if source.get(key) != lock.get(key):
            raise ValueError(f"Native LLVM source does not match the lock: {key}")
    if source.get("target") != expected_backend:
        raise ValueError("Native LLVM overlay has the wrong backend selection")
    if host.get("origin") != "system" or not re.fullmatch(r"17\.\d+\.\d+(?:[-+].*)?", host.get("llvm_version", "")):
        raise ValueError("Native TableGen must come from the declared system LLVM 17 installation")
    if host.get("llvm_version") != host.get("tablegen_version"):
        raise ValueError("Native TableGen version differs from its declared host installation")
    libraries = plan["libraries"]
    if not libraries or len(set(libraries)) != len(libraries):
        raise ValueError("Missing or repeated native LLVM archive inputs")
    hashes = {}
    for name in libraries:
        path = Path(name)
        with path.open("rb") as stream:
            if stream.read(8) != b"!<arch>\n":
                raise ValueError(f"Native LLVM input is not a self-contained static archive: {path}")
        hashes[name] = sha256(path)
    manifest = {
        "schema_version": 1,
        "name": "LLVM",
        "build_system": "bazel_native",
        "module": lock["module"],
        "module_version": lock["module_version"],
        "llvm_version": lock["llvm_version"],
        "source": source,
        "target": {**target, "ndk_revision": revision.group(1)},
        "host_tools": {
            "manifest_sha256": sha256(Path(plan["host_manifest"])),
            "llvm_version": host.get("llvm_version"),
            "tablegen_version": host.get("tablegen_version"),
            "source_build": False,
        },
        "lld": {"version": lock["llvm_version"], "drivers": ["ELF"]},
        "libraries": libraries,
        "library_sha256": hashes,
        "link_flags": plan["link_flags"],
        "per_translation_unit_actions": True,
    }
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plan", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    arguments = parser.parse_args()
    record(arguments.plan, arguments.output)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
