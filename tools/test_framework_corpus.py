#!/usr/bin/env python3
"""Compile/map framework readers on the host with installed LLVM and LIEF.

Example:
  python3 tools/test_framework_corpus.py --llvm-config /usr/bin/llvm-config-17 \
    --lief-prefix /path/to/lief --framework nothing=/path/to/framework.jar \
    --framework pixel=/path/to/other/framework.jar --output evidence/corpus.json

This extracts ZIP entries with Python's standard library; LIEF parses DEX.
Real Parcel execution, a device writer oracle, and Android device compatibility
are not established by this source/code-generation check.
"""

from __future__ import annotations

import argparse
from dataclasses import asdict, dataclass
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shlex
import shutil
import stat
import subprocess
import sys
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parents[1]
BACKEND = ROOT / "src/platform/android17"
DEFAULT_MANIFEST = ROOT / "tests/frameworks/manifest.json"
DEX_NAME = re.compile(r"classes(?P<index>[1-9][0-9]*)?\.dex\Z")
SOURCES = [BACKEND / name for name in (
    "bootstrap/lief_catalog.cpp", "bootstrap/parcel_compiler.cpp",
    "bootstrap/parcel_lief_compiler.cpp", "bootstrap/parcel_native_compiler.cpp",
    "common/parcel_program.cpp", "common/parcel_wire.cpp", "common/framework_layouts.cpp",
    "common/native_parcel.cpp", "common/native_parcel_reader.cpp",
)] + [ROOT / "tests/parcel_compiler_framework_smoke.cpp"]


@dataclass(frozen=True)
class Limits:
    jar_bytes: int = 256 * 1024 * 1024
    archive_entries: int = 8192
    dex_count: int = 32
    dex_bytes: int = 64 * 1024 * 1024
    total_dex_bytes: int = 512 * 1024 * 1024


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def parse_framework(value: str) -> tuple[str, Path]:
    label, separator, filename = value.partition("=")
    if not separator or not label or not filename or any(ord(c) < 32 for c in label):
        raise argparse.ArgumentTypeError("framework must be a nonempty LABEL=/path/to/framework.jar")
    return label, Path(filename).expanduser().absolute()


def load_manifest(path: Path) -> list[tuple[str, Path, dict]]:
    """Resolve pinned repository fixtures without allowing paths outside their root."""
    path = path.expanduser().resolve(strict=True)
    manifest = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(manifest, dict) or manifest.get("schema_version") != 1 or \
            not isinstance(manifest.get("fixtures"), list):
        raise ValueError("unsupported framework corpus manifest schema")
    result = []
    for entry in manifest["fixtures"]:
        if not isinstance(entry, dict) or not isinstance(entry.get("path"), str):
            raise ValueError("manifest fixture requires a relative path")
        relative = Path(entry["path"])
        resolved = (path.parent / relative).resolve()
        if relative.is_absolute() or ".." in relative.parts or not resolved.is_relative_to(path.parent):
            raise ValueError("manifest fixture path leaves the corpus directory")
        label = entry.get("label")
        if not isinstance(label, str) or not label or "=" in label:
            raise ValueError("manifest fixture requires a nonempty label without equals signs")
        if not isinstance(entry.get("bytes"), int) or entry["bytes"] < 0 or \
                not isinstance(entry.get("sha256"), str) or \
                not re.fullmatch(r"[0-9a-f]{64}", entry["sha256"]) or entry.get("api_level") != 37:
            raise ValueError("manifest fixture requires a byte size, SHA256 and API level 37")
        result.append((label, resolved, entry))
    if not result:
        raise ValueError("framework corpus manifest contains no fixtures")
    return result


def extract_dex(jar: Path, destination: Path, evidence: dict, limits: Limits = Limits()) -> list[Path]:
    """Extract only validated root DEX names, never archive-controlled paths."""
    size = jar.stat().st_size
    if size > limits.jar_bytes:
        raise ValueError(f"JAR exceeds {limits.jar_bytes} byte limit")
    evidence["jar"] = {"path": str(jar), "bytes": size, "sha256": sha256(jar)}
    evidence["dex"] = []
    with zipfile.ZipFile(jar) as archive:
        members = archive.infolist()
        if len(members) > limits.archive_entries:
            raise ValueError(f"archive exceeds {limits.archive_entries} entry limit")
        dex = []
        names: set[str] = set()
        total = 0
        for entry in members:
            match = DEX_NAME.fullmatch(entry.filename)
            if not match:
                continue  # Nested, absolute and traversal names are never extracted.
            number = int(match["index"] or "1")
            if entry.filename == "classes1.dex":
                raise ValueError("ambiguous classes1.dex; primary DEX must be classes.dex")
            if entry.filename in names:
                raise ValueError(f"duplicate DEX entry: {entry.filename}")
            names.add(entry.filename)
            mode = entry.external_attr >> 16
            if entry.is_dir() or stat.S_ISLNK(mode) or (stat.S_IFMT(mode) not in (0, stat.S_IFREG)):
                raise ValueError(f"DEX entry is not a regular file: {entry.filename}")
            if entry.flag_bits & 1 or entry.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
                raise ValueError(f"unsupported encrypted/compressed DEX entry: {entry.filename}")
            total += entry.file_size
            if entry.file_size > limits.dex_bytes or total > limits.total_dex_bytes:
                raise ValueError("DEX uncompressed size limit exceeded")
            dex.append((number, entry))
        if not dex or "classes.dex" not in names:
            raise ValueError("framework archive contains no root classes.dex")
        if len(dex) > limits.dex_count:
            raise ValueError(f"framework exceeds {limits.dex_count} DEX entry limit")
        destination.mkdir(parents=True, exist_ok=True)
        paths = []
        for _, entry in sorted(dex, key=lambda item: item[0]):
            output = destination / entry.filename
            digest, actual_size = hashlib.sha256(), 0
            with archive.open(entry) as source, output.open("xb") as target:
                while block := source.read(256 * 1024):
                    actual_size += len(block)
                    if actual_size > min(entry.file_size, limits.dex_bytes):
                        raise ValueError(f"DEX streamed size limit exceeded: {entry.filename}")
                    digest.update(block)
                    target.write(block)
            if actual_size != entry.file_size:
                raise ValueError(f"DEX length mismatch: {entry.filename}")
            evidence["dex"].append({"entry": entry.filename, "bytes": actual_size,
                                     "sha256": digest.hexdigest()})
            paths.append(output)
    return paths


def capture(command: list[str], timeout: float) -> str:
    return subprocess.check_output(command, text=True, stderr=subprocess.STDOUT, timeout=timeout).strip()


def build_probe(args: argparse.Namespace, directory: Path, report: dict) -> Path:
    config = str(Path(args.llvm_config).expanduser().absolute()) if "/" in args.llvm_config else args.llvm_config

    def llvm(*flags: str) -> str:
        return capture([config, *flags], 30)

    include, libdir = llvm("--includedir"), llvm("--libdir")
    link_flags = shlex.split(llvm("--link-shared", "--ldflags", "--libs", "core", "codegen",
                                 "nativecodegen", "object", "--system-libs"))
    library_paths = shlex.split(llvm("--link-shared", "--libfiles", "core", "codegen",
                                    "nativecodegen", "object"))
    if not library_paths:
        raise ValueError("llvm-config returned no shared LLVM libraries")
    llvm_inputs = []
    for value in dict.fromkeys(library_paths):
        path = Path(value).resolve(strict=True)
        if path.suffix == ".a":
            raise ValueError("system LLVM corpus build requires shared linking")
        llvm_inputs.append({"path": str(path), "sha256": sha256(path)})
    compiler = args.cxx or os.environ.get("CXX") or shutil.which("c++") or shutil.which("clang++")
    if not compiler:
        raise ValueError("a host C++23 compiler is required")
    prefix = args.lief_prefix.expanduser().absolute()
    lief = prefix / "lib/libLIEF.a"
    if not lief.is_file() or not (prefix / "include/LIEF/DEX.hpp").is_file():
        raise ValueError("--lief-prefix must contain include/LIEF/DEX.hpp and lib/libLIEF.a")
    executable = directory / "parcel_compiler_framework_smoke"
    defines = [flag for flag in shlex.split(llvm("--cppflags")) if flag.startswith("-D")]
    command = [compiler, "-std=c++23", "-O1", "-Wall", "-Wextra", "-Werror", "-pedantic",
               "-ffunction-sections", "-fdata-sections", "-DLIEF_STATIC", "-pthread",
               "-I" + str(BACKEND), "-isystem", include, "-isystem", str(prefix / "include"),
               *defines, *(str(path) for path in SOURCES), str(lief), *link_flags,
               "-Wl,--gc-sections", "-Wl,--exclude-libs,ALL", "-Wl,-rpath," + libdir,
               "-o", str(executable)]
    report.update({
        "status": "building", "command": command,
        "compiler": {"command": compiler, "version": capture([compiler, "--version"], 30)},
        "llvm": {"config": config, "version": llvm("--version"), "host_target": llvm("--host-target"),
                 "link_mode": "shared", "link_flags": link_flags, "libraries": llvm_inputs,
                 "header_sha256": sha256(Path(include) / "llvm/Config/llvm-config.h")},
        "lief": {"prefix": str(prefix), "library_sha256": sha256(lief)},
        "sources": [{"path": str(path.relative_to(ROOT)), "sha256": sha256(path)} for path in SOURCES],
    })
    print(f"Building C++23 host probe with LLVM {report['llvm']['version']} (shared)", flush=True)
    completed = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               timeout=args.build_timeout, cwd=ROOT)
    report["diagnostics"] = completed.stdout[-65536:]
    report["return_code"] = completed.returncode
    if completed.returncode:
        raise RuntimeError("host compiler probe build failed; see build.diagnostics")
    report["status"] = "passed"
    report["executable_sha256"] = sha256(executable)
    return executable


def inspect_fixture(executable: Path, label: str, jar: Path, directory: Path,
                    timeout: float, llvm_version: str, expected: dict | None = None) -> dict:
    result = {"label": label, "jar": {"path": str(jar)}, "status": "failed"}
    try:
        dex = extract_dex(jar, directory, result)
        if expected is not None:
            result["expected_sha256"] = expected["sha256"]
            result["api_level"] = expected["api_level"]
            result["origin"] = expected.get("origin", {})
            if result["jar"]["sha256"] != expected["sha256"] or \
                    result["jar"]["bytes"] != expected["bytes"]:
                raise ValueError("framework JAR differs from its pinned manifest hash/size")
            if "dex" in expected and result["dex"] != expected["dex"]:
                raise ValueError("framework DEX entries differ from their pinned manifest")
            result["manifest_verified"] = True
        completed = subprocess.run([str(executable), "--json", *(str(path) for path in dex)],
                                   text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                   timeout=timeout)
        result["return_code"] = completed.returncode
        result["diagnostics"] = completed.stderr[-65536:]
        try:
            inspection = json.loads(completed.stdout)
        except json.JSONDecodeError as error:
            result["stdout"] = completed.stdout[-65536:]
            raise ValueError("native probe did not produce a JSON report") from error
        result["inspection"] = inspection
        if not isinstance(inspection, dict) or inspection.get("schema_version") != 1:
            raise ValueError("unexpected native probe report schema")
        if inspection.get("llvm_header_version") != llvm_version:
            raise ValueError("LLVM headers and selected llvm-config have different versions")
        if inspection.get("host_only") is not True or any(
            inspection.get(key) is not False for key in (
                "synthetic_static_gate_value", "real_parcel_execution", "device_writer_oracle",
                "android_arm64_device_validation", "framework_method_execution",
            )
        ):
            raise ValueError("native report overstates the host-only evidence")
        if completed.returncode or inspection.get("status") != "passed":
            raise ValueError("framework reader analysis/codegen/RX mapping failed; see inspection")
        readers = inspection.get("readers", [])
        if len(readers) != 2 or not all(reader.get("native_emitted") and reader.get("rx_mapped")
                                        and reader.get("executed") is False for reader in readers):
            raise ValueError("incomplete or overstated native reader evidence")
        result["status"] = "passed"
    except (OSError, ValueError, RuntimeError, zipfile.BadZipFile, subprocess.TimeoutExpired) as error:
        result["error"] = str(error)
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--llvm-config", required=True, help="installed system LLVM config executable")
    parser.add_argument("--lief-prefix", type=Path, required=True, help="host LIEF static install")
    parser.add_argument("--framework", action="append", type=parse_framework, default=[],
                        metavar="LABEL=JAR", help="repeat for each developer-provided framework")
    parser.add_argument("--manifest", type=Path,
                        help="pinned corpus manifest; defaults to tests/frameworks/manifest.json when no --framework is given")
    parser.add_argument("--output", type=Path, required=True, help="JSON evidence report")
    parser.add_argument("--cxx", help="one C++23 compiler executable, without shell flags")
    parser.add_argument("--timeout", type=float, default=120, help="per-framework seconds")
    parser.add_argument("--build-timeout", type=float, default=600, help="host compile seconds")
    args = parser.parse_args(argv)
    manifest = args.manifest or (DEFAULT_MANIFEST if not args.framework else None)
    try:
        fixtures = load_manifest(manifest) if manifest else []
    except (OSError, ValueError) as error:
        parser.error(str(error))
    fixtures.extend((label, jar, None) for label, jar in args.framework)
    labels = [label for label, _, _ in fixtures]
    if len(set(labels)) != len(labels):
        parser.error("framework labels must be unique")
    if any(args.output.resolve() == jar.resolve() for _, jar, _ in fixtures) or \
            (manifest and args.output.resolve() == manifest.resolve()):
        parser.error("report output must not overwrite a framework input")
    if args.timeout <= 0 or args.build_timeout <= 0:
        parser.error("timeouts must be positive")
    report = {
        "schema_version": 1, "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "purpose": "host_framework_source_codegen", "host_machine": platform.machine(),
        "host_only": True, "synthetic_static_gate_value": False,
        "real_parcel_execution": False, "device_writer_oracle": False,
        "android_arm64_device_validation": False, "all_manufacturers_verified": False,
        "limits": asdict(Limits()), "build": {}, "fixtures": [],
    }
    if manifest:
        report["fixture_manifest"] = {"path": str(manifest.resolve()), "sha256": sha256(manifest)}
    status = 2
    try:
        with tempfile.TemporaryDirectory(prefix="javaless-corpus-", dir=os.environ.get("TEST_TMPDIR")) as temporary:
            directory = Path(temporary)
            executable = build_probe(args, directory, report["build"])
            for index, (label, jar, expected) in enumerate(fixtures):
                result = inspect_fixture(executable, label, jar, directory / str(index),
                                         args.timeout, report["build"]["llvm"]["version"], expected)
                report["fixtures"].append(result)
                print(f"{label}: {result['status']} (host emission/RX mapping; no device oracle)", flush=True)
                if result.get("error"):
                    print(f"  {result['error']}", file=sys.stderr)
            status = 0 if all(item["status"] == "passed" for item in report["fixtures"]) else 1
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        report["build"].update({"status": "failed", "error": str(error)})
        for label, jar, _ in fixtures:
            report["fixtures"].append({"label": label, "jar": {"path": str(jar)},
                                       "status": "not_run", "error": "host probe build failed"})
        print(f"corpus setup failed: {error}", file=sys.stderr)
    report["status"] = "passed" if status == 0 else "failed"
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"Report: {args.output.absolute()}", flush=True)
    return status


if __name__ == "__main__":
    raise SystemExit(main())
