#!/usr/bin/env python3
"""Verify an Android native install and emit an exec-root-relative link response.

The response uses GNU/Clang driver argument quoting and is passed as @file by
CcInfo. It intentionally contains driver flags such as -Wl,--start-group and
-pthread, not bare linker-only flags. Python performs no native compilation.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import json
from pathlib import Path
import re
import stat
import sys

from build_lief import headers_sha256, load_lock as load_lief_lock, sha256


def response_argument(value: str) -> str:
    """Quote one GNU response token, preserving spaces, quotes and backslashes."""
    if not value or any(ord(character) < 32 or ord(character) == 127 for character in value):
        raise ValueError("response arguments must be nonempty and contain no control characters")
    return '"' + value.replace("\\", "\\\\").replace('"', '\\"') + '"'


@dataclass(frozen=True)
class InstalledTree:
    prefix: Path
    origin: Path
    declared_files: frozenset[str] | None = None

    def member(self, relative: str, *, directory: bool = False) -> Path:
        path = self.prefix / relative
        try:
            resolved = path.resolve(strict=True)
        except (OSError, RuntimeError) as error:
            raise ValueError(f"missing or invalid installed input: {relative}") from error
        if directory or self.declared_files is None:
            inside = resolved.is_relative_to(self.prefix.resolve(strict=True))
        else:
            if relative not in self.declared_files:
                raise ValueError(f"installed input is not a declared tree member: {relative}")
            # A processwrapper sandbox can contain real directory shells whose
            # files are symlinks to the original declared output tree. Require
            # every file to map to its corresponding member of that one tree;
            # an unrelated same-hash file or a mixed origin is still rejected.
            inside = resolved == self.origin / relative
        if not inside:
            raise ValueError(f"installed input escapes its declared tree member: {relative}")
        mode = resolved.stat().st_mode
        if not (stat.S_ISDIR(mode) if directory else stat.S_ISREG(mode)):
            raise ValueError(f"installed input has the wrong file type: {relative}")
        return path


def declared_members(logical: Path, declared_inputs: list[str]) -> frozenset[str]:
    if not declared_inputs or len(declared_inputs) > 100_000:
        raise ValueError("invalid declared native tree input count")
    members = set()
    for value in declared_inputs:
        response_argument(value)
        path = Path(value)
        if path.is_absolute() or ".." in path.parts:
            raise ValueError("declared native input must be an exec-root-relative path")
        try:
            relative = path.relative_to(logical).as_posix()
        except ValueError as error:
            raise ValueError("declared native input is outside its installation tree") from error
        if relative == "." or relative in members:
            raise ValueError("declared native inputs must be unique files")
        members.add(relative)
    return frozenset(members)


def installed_tree(prefix: Path, logical: Path, manifest: str,
                   declared_inputs: list[str] | None) -> InstalledTree:
    if declared_inputs is None:
        return InstalledTree(prefix, prefix.resolve(strict=True))
    members = declared_members(logical, declared_inputs)
    if manifest not in members:
        raise ValueError("native build manifest is not a declared tree member")
    anchor = (prefix / manifest).resolve(strict=True)
    if anchor.name != manifest:
        raise ValueError("native build manifest aliases an unrelated file")
    return InstalledTree(prefix, anchor.parent, members)


def read_declared_inputs(path: Path) -> list[str]:
    if path.stat().st_size > 32 * 1024 * 1024:
        raise ValueError("oversized declared native input list")
    return path.read_text(encoding="utf-8").splitlines()


def json_object(path: Path) -> dict:
    if path.stat().st_size > 1024 * 1024:
        raise ValueError(f"oversized native dependency manifest: {path.name}")
    result = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(result, dict):
        raise ValueError(f"expected a JSON object: {path.name}")
    return result


def expect(actual: dict, expected: dict, description: str) -> None:
    for key, value in expected.items():
        if actual.get(key) != value:
            raise ValueError(f"{description} {key} does not match the pinned Android build")


def verify_headers(tree: InstalledTree, expected_hash: str) -> None:
    directory = tree.member("include", directory=True)
    # Header hashing deliberately uses the same format as the installer. Check
    # aliases first so an undeclared external file cannot satisfy that digest.
    for path in directory.rglob("*"):
        relative = path.relative_to(tree.prefix).as_posix()
        if path.is_dir():
            if path.is_symlink():
                raise ValueError(f"installed header directory alias is unsupported: {relative}")
            tree.member(relative, directory=True)
        else:
            tree.member(relative)
    if headers_sha256(directory) != expected_hash:
        raise ValueError("native installation header checksums changed")


def link_inputs(prefix: Path, *, kind: str, abi: str, api: int, ndk_revision: str,
                lock_file: Path, exec_root: Path | None = None,
                declared_inputs: list[str] | None = None) -> tuple[list[str], dict]:
    if kind not in ("llvm", "lief") or abi not in ("arm64-v8a", "x86_64") or api != 37:
        raise ValueError("link inputs require Android LLVM/LIEF, a supported 64-bit ABI, and API37")
    if not re.fullmatch(r"[0-9]+(?:\.[0-9]+){2}", ndk_revision):
        raise ValueError("an exact NDK revision is required")
    root = (exec_root or Path.cwd()).absolute()
    logical = prefix if not prefix.is_absolute() else prefix.relative_to(root)
    if ".." in logical.parts or logical == Path("."):
        raise ValueError("installation prefix must stay within the action execution root")
    installation = root / logical
    if not installation.is_dir():
        raise ValueError("missing declared native installation directory")
    tree = installed_tree(installation, logical, f"{kind}-build.json", declared_inputs)
    manifest_path = tree.member(f"{kind}-build.json")
    manifest = json_object(manifest_path)
    lock = json_object(lock_file) if kind == "llvm" else load_lief_lock(lock_file)
    target = {"kind": "android", "abi": abi, "api": api,
              "ndk_revision": ndk_revision, "stl": "c++_static"}
    expect(manifest, {"schema_version": 1, "include_directory": "include",
                      "lock_sha256": sha256(lock_file), "target": target}, kind.upper())
    if kind == "llvm":
        expect(lock, {"schema_version": 1, "name": "LLVM", "module": "llvm-project"}, "LLVM lock")
        architecture = "AArch64" if abi == "arm64-v8a" else "X86"
        expect(manifest, {"name": "LLVM", "module_version": lock["module_version"],
                          "llvm_version": lock["llvm_version"], "archive_integrity": lock["archive_integrity"],
                          "native_target": architecture, "debug_information": False,
                          "lld_version": lock["llvm_version"], "lld_drivers": ["ELF"]}, "LLVM")
        libraries = manifest.get("static_libraries")
        checksums = manifest.get("library_sha256")
        if not isinstance(libraries, list) or not libraries or not all(isinstance(p, str) for p in libraries) or \
                len(libraries) != len(set(libraries)) or not isinstance(checksums, dict) or \
                set(libraries) != set(checksums):
            raise ValueError("invalid LLVM static component manifest")
        lld_libraries = {"lib/liblldELF.a", "lib/liblldCommon.a"}
        if not lld_libraries <= set(libraries):
            raise ValueError("LLVM installation is missing the LLD ELF/Common archives")
        if any(relative not in lld_libraries and
               not re.fullmatch(r"lib/libLLVM[A-Za-z0-9_]+\.a", relative) for relative in libraries):
            raise ValueError("invalid LLVM archive path in manifest")
        tree.member("include/lld/Common/Driver.h")
        configuration = tree.member("include/llvm/Config/llvm-config.h").read_text()
        selected = re.search(r"#define\s+LLVM_NATIVE_TARGET\s+LLVMInitialize(\w+)Target\b", configuration)
        if not selected or selected[1] != architecture:
            raise ValueError("LLVM headers select the wrong native target")
        system_flags = manifest.get("system_libraries")
        if not isinstance(system_flags, list) or not all(
            isinstance(flag, str) and (flag == "-pthread" or re.fullmatch(r"-l[A-Za-z0-9_+.-]+", flag))
            for flag in system_flags
        ):
            raise ValueError("unexpected LLVM system library flags")
    else:
        expect(lock, {"schema_version": 1, "name": "LIEF"}, "LIEF lock")
        expect(manifest, {"name": "LIEF", "version": lock["version"], "commit": lock["commit"],
                          "supported_dex_versions": lock["supported_dex_versions"],
                          "static_library": "lib/libLIEF.a"}, "LIEF")
        libraries = ["lib/libLIEF.a"]
        checksums = {libraries[0]: manifest.get("static_library_sha256")}
        system_flags = []
        for relative in ("LIEF/config.h", "LIEF/DEX/Parser.hpp", "LIEF/DEX/instructions.hpp"):
            tree.member("include/" + relative)
    for relative in libraries:
        path = tree.member(relative)
        if not isinstance(checksums[relative], str) or not re.fullmatch(r"[0-9a-f]{64}", checksums[relative]) or \
                sha256(path) != checksums[relative]:
            raise ValueError(f"installed archive checksum changed: {relative}")
    verify_headers(tree, manifest.get("headers_sha256"))
    # Explicit ./ prevents a path beginning with '-' or '@' from becoming a
    # compiler option or a nested response-file directive after tokenization.
    paths = ["./" + (logical / relative).as_posix() for relative in libraries]
    arguments = ["-Wl,--start-group", *paths, "-Wl,--end-group", *system_flags]
    for argument in arguments:
        response_argument(argument)  # Validate before publishing either output.
    evidence = {
        "schema_version": 1, "kind": kind, "target": target,
        "manifest": (logical / manifest_path.name).as_posix(),
        "manifest_sha256": sha256(manifest_path), "lock_sha256": sha256(lock_file),
        "include_directory": (logical / "include").as_posix(),
        "static_libraries": paths, "library_sha256": checksums,
        "system_libraries": system_flags, "arguments": arguments,
        "response_format": "gnu-clang-driver",
    }
    if kind == "llvm":
        evidence.update({"lld_version": manifest["lld_version"], "lld_drivers": manifest["lld_drivers"]})
    return arguments, evidence


def write_outputs(response: Path, verification: Path, arguments: list[str], evidence: dict) -> None:
    if response.absolute() == verification.absolute():
        raise ValueError("response and verification outputs must differ")
    content = "\n".join(response_argument(argument) for argument in arguments) + "\n"
    metadata = json.dumps(evidence, indent=2) + "\n"
    response.parent.mkdir(parents=True, exist_ok=True)
    verification.parent.mkdir(parents=True, exist_ok=True)
    response.write_text(content, encoding="utf-8")
    verification.write_text(metadata, encoding="utf-8")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kind", choices=("llvm", "lief"), required=True)
    parser.add_argument("--prefix", type=Path, required=True)
    parser.add_argument("--abi", choices=("arm64-v8a", "x86_64"), required=True)
    parser.add_argument("--api", type=int, default=37)
    parser.add_argument("--ndk-revision", required=True)
    parser.add_argument("--lock-file", type=Path, required=True)
    parser.add_argument("--response", type=Path, required=True)
    parser.add_argument("--verification", type=Path, required=True)
    parser.add_argument("--declared-inputs", type=Path,
                        help="Bazel-generated parameter file listing expanded TreeArtifact inputs")
    arguments = parser.parse_args()
    try:
        declared_inputs = None
        if arguments.declared_inputs is not None:
            declared_inputs = read_declared_inputs(arguments.declared_inputs)
        flags, evidence = link_inputs(arguments.prefix, kind=arguments.kind, abi=arguments.abi,
                                      api=arguments.api, ndk_revision=arguments.ndk_revision,
                                      lock_file=arguments.lock_file, declared_inputs=declared_inputs)
        write_outputs(arguments.response, arguments.verification, flags, evidence)
        print(f"Verified {arguments.kind.upper()} link inputs for Android {arguments.abi}, API{arguments.api}")
        return 0
    except (OSError, ValueError, KeyError) as error:
        print(f"native link inputs: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
