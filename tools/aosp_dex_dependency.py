#!/usr/bin/env python3
"""Record native AOSP inputs and resolve their verified host-test artifacts."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import platform


def sha256(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def relative_path(value: str) -> Path:
    path = PurePosixPath(value)
    if not value or path.is_absolute() or "\\" in value or any(
            part in ("", ".", "..") for part in value.split("/")):
        raise ValueError("AOSP DEX manifest contains a non-relative path")
    return Path(*path.parts)


def archive_identity(value: str) -> dict[str, str]:
    """Normalize Bazel's one-level external-repository runfiles notation."""
    if value.startswith("../"):
        relative = relative_path(value[3:])
        if len(relative.parts) < 2:
            raise ValueError("AOSP archive has a non-relative path without a repository file")
        return {"repository": relative.parts[0],
                "path": Path(*relative.parts[1:]).as_posix()}
    return {"path": relative_path(value).as_posix()}


def record(plan_path: Path, output: Path) -> None:
    plan = json.loads(plan_path.read_text())
    if plan.get("schema_version") != 1 or plan["target"]["platform"] not in ("host", "android"):
        raise ValueError("Unsupported AOSP DEX provenance plan")
    target = plan["target"]
    if target["architecture"] not in ("aarch64", "x86_64"):
        raise ValueError("Unsupported AOSP DEX architecture")
    if target["platform"] == "android":
        expected = {"aarch64": "arm64-v8a", "x86_64": "x86_64"}[target["architecture"]]
        if target["api"] != 37 or target["abi"] != expected:
            raise ValueError("AOSP DEX Android target must match API 37 and its ABI")
    archives = []
    names = set()
    for item in plan["archives"]:
        identity = archive_identity(item["runfiles_path"])
        name = (identity.get("repository", ""), identity["path"])
        if name in names:
            raise ValueError("Repeated AOSP DEX archive")
        names.add(name)
        path = Path(item["path"])
        with path.open("rb") as stream:
            if stream.read(8) != b"!<arch>\n":
                raise ValueError("AOSP DEX dependency must be a self-contained static archive")
        archives.append({**identity, "sha256": sha256(path)})
    if not archives:
        raise ValueError("No AOSP DEX archives were built")
    sources = {relative_path(name).as_posix(): sha256(Path(path))
               for name, path in plan["source_files"].items()}
    includes = [relative_path(name).as_posix() for name in plan["include_roots"]]
    source_manifest = Path(plan["source_manifest"])
    report = {
        "schema_version": 1, "name": plan.get("name", "AOSP libdexfile subset"),
        "kind": plan.get("kind", "aosp_dex"), "build_system": "bazel_native",
        "scope": plan.get("scope", "bootstrap-only"), "target": target,
        "source": json.loads(source_manifest.read_text()),
        "source_manifest_sha256": sha256(source_manifest),
        "source_file_sha256": sources, "archives": archives,
        "include_roots": includes, "defines": plan["defines"], "link_flags": plan["link_flags"],
    }
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")


def host_inputs(manifest_path: Path, source_root: Path) -> dict:
    """Resolve both bazel-bin and Bazel runfiles layouts without an installer."""
    manifest_path = manifest_path.absolute()
    manifest = json.loads(manifest_path.read_text())
    machine = {"arm64": "aarch64", "AMD64": "x86_64"}.get(platform.machine(), platform.machine())
    if manifest.get("schema_version") != 1 or manifest.get("build_system") != "bazel_native":
        raise ValueError("Expected native Bazel AOSP DEX provenance")
    if manifest["target"]["platform"] != "host" or manifest["target"]["architecture"] != machine:
        raise ValueError("AOSP DEX archive is not built for this host")
    libraries = []
    for item in manifest["archives"]:
        relative = relative_path(item["path"])
        if "repository" in item:
            repository = relative_path(item["repository"])
            if len(repository.parts) != 1:
                raise ValueError("AOSP archive repository must be a single directory")
            # Native build output and declared test runfiles have different,
            # explicit layouts. Neither permits arbitrary parent traversal.
            candidates = [manifest_path.parent / "external" / repository / relative,
                          source_root.parent / repository / relative]
            path = next((candidate for candidate in candidates if candidate.is_file()), candidates[0])
        else:
            path = manifest_path.parent / relative
        if sha256(path) != item["sha256"]:
            raise ValueError("AOSP DEX archive checksum changed: " + str(path))
        libraries.append(path)
    if not libraries:
        raise ValueError("AOSP DEX host manifest has no static archives")
    for name, digest in manifest["source_file_sha256"].items():
        if sha256(source_root / relative_path(name)) != digest:
            raise ValueError("AOSP DEX source/header checksum changed: " + name)
    includes = [source_root / relative_path(name) for name in manifest["include_roots"]]
    return {"manifest": manifest, "libraries": libraries, "include_roots": includes,
            "defines": manifest["defines"], "link_flags": manifest["link_flags"]}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plan", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    arguments = parser.parse_args()
    record(arguments.plan, arguments.output)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
