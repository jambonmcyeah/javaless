#!/usr/bin/env python3
"""Compile/load framework reader ELFs with declared system LLVM/LLD and selected AOSP DEX code.

Example:
  python3 tools/test_framework_corpus.py --llvm-config /declared/llvm/bin/llvm-config \
    --aosp-dex-manifest bazel-bin/dex_host-build.json \
    --aosp-binder-manifest bazel-bin/binder_host-build.json --framework nothing=/path/to/framework.jar \
    --framework pixel=/path/to/other/framework.jar --output evidence/corpus.json

This extracts ZIP entries with Python's standard library; AOSP libdexfile parses and verifies DEX.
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

from system_llvm import verify_install as verify_system_llvm
from native_host_inputs import merge_host_inputs


# Preserve Bazel's declared runfiles paths instead of following tool symlinks
# back into a developer checkout.
ROOT = Path(__file__).absolute().parents[1]
DEFAULT_MANIFEST = ROOT / "tests/frameworks/manifest.json"
DEX_NAME = re.compile(r"classes(?P<index>[1-9][0-9]*)?\.dex\Z")
OBJECT_DESCRIPTOR = re.compile(r"(?:L[^;\s\x00-\x1f]+;|\[+(?:L[^;\s\x00-\x1f]+;|[ZBSCIJFD]))\Z")
FIELD_KEY = re.compile(r"L[^;\s\x00-\x1f]+;->[^:\s\x00-\x1f]+:(?P<type>.+)\Z")
SOURCES = [ROOT / name for name in (
    "src/backend/android17/os/bootstrap/dex/dex_catalog.cpp",
    "src/backend/android17/os/bootstrap/parcel/parcel_compiler.cpp",
    "src/backend/android17/os/bootstrap/parcel/parcel_dex_compiler.cpp",
    "src/backend/android17/os/bootstrap/dex/dex_instruction_decoder.cpp",
    "src/backend/android17/os/bootstrap/parcel/parcel_native_compiler.cpp",
    "src/backend/android17/os/bootstrap/native/native_elf_linker.cpp",
    "src/backend/android17/os/parcel/parcel_program.cpp",
    "src/backend/android17/os/parcel/parcel_wire.cpp",
    "src/backend/android17/os/parcel/framework_layouts.cpp",
    "src/backend/android17/os/parcel/readers/owned_parcel_reader.cpp",
    "src/backend/android17/os/parcel/readers/parcel_memory_reader.cpp",
    "src/backend/android17/os/parcel/native_parcel.cpp",
    "src/backend/android17/os/parcel/readers/native_parcel_reader.cpp",
    "src/backend/android17/os/parcel/readers/ndk_parcel_reader.cpp",
    "tests/parcel_compiler_framework_smoke.cpp",
)]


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


def synthetic_profile(value: dict | None = None, name: str = "default-zero") -> dict:
    value = {} if value is None else value
    if not isinstance(value, dict) or set(value) - {"static_fields", "reference_types", "class_loaders"}:
        raise ValueError("synthetic profile contains unsupported assumptions")
    result = {"schema_version": 1, "name": name}
    for key in ("static_fields", "reference_types", "class_loaders"):
        entries = value.get(key, {})
        if not isinstance(entries, dict) or len(entries) > 256 or any(
                not isinstance(field, str) or not field or len(field) > 1024 for field in entries):
            raise ValueError("synthetic profile requires bounded named assumption maps")
        result[key] = dict(entries)
    ranges = {"Z": (0, 1), "B": (-128, 127), "S": (-32768, 32767), "C": (0, 65535),
              "I": (-(1 << 31), (1 << 31) - 1), "J": (-(1 << 63), (1 << 63) - 1)}
    for field, number in result["static_fields"].items():
        match = FIELD_KEY.fullmatch(field)
        bounds = ranges.get(match["type"]) if match else None
        if bounds is None or type(number) is not int or not bounds[0] <= number <= bounds[1]:
            raise ValueError("synthetic static fields must have bounded Java integer values")
    for field, descriptor in result["reference_types"].items():
        match = FIELD_KEY.fullmatch(field)
        if not match or not OBJECT_DESCRIPTOR.fullmatch(match["type"]) or \
                not isinstance(descriptor, str) or not OBJECT_DESCRIPTOR.fullmatch(descriptor):
            raise ValueError("synthetic reference overrides require field and runtime object descriptors")
    for descriptor, loader in result["class_loaders"].items():
        if not OBJECT_DESCRIPTOR.fullmatch(descriptor) or (loader is not None and (
                not isinstance(loader, str) or not loader.startswith("L") or
                not OBJECT_DESCRIPTOR.fullmatch(loader))):
            raise ValueError("synthetic class loaders require an object descriptor and null/loader type")
    return result


def manifest_archive(root: Path, entry: dict) -> Path:
    if not isinstance(entry, dict) or not isinstance(entry.get("path"), str):
        raise ValueError("manifest archive requires a relative path")
    relative = Path(entry["path"])
    resolved = (root / relative).resolve()
    if relative.is_absolute() or ".." in relative.parts or not resolved.is_relative_to(root):
        raise ValueError("manifest fixture path leaves the corpus directory")
    if type(entry.get("bytes")) is not int or entry["bytes"] < 0 or \
            not isinstance(entry.get("sha256"), str) or \
            not re.fullmatch(r"[0-9a-f]{64}", entry["sha256"]) or entry.get("api_level") != 37:
        raise ValueError("manifest fixture requires a byte size, SHA256 and API level 37")
    return resolved


def load_manifest(path: Path) -> list[tuple[str, Path, dict]]:
    """Resolve pinned repository fixtures without allowing paths outside their root."""
    path = path.expanduser().resolve(strict=True)
    manifest = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(manifest, dict) or manifest.get("schema_version") not in (1, 2) or \
            not isinstance(manifest.get("fixtures"), list):
        raise ValueError("unsupported framework corpus manifest schema")
    result = []
    for entry in manifest["fixtures"]:
        resolved = manifest_archive(path.parent, entry)
        label = entry.get("label")
        if not isinstance(label, str) or not label or "=" in label:
            raise ValueError("manifest fixture requires a nonempty label without equals signs")
        companions = entry.get("companions", [])
        if not isinstance(companions, list) or len(companions) > 8:
            raise ValueError("manifest fixture has too many companion archives")
        if manifest["schema_version"] == 1 and (companions or "scenarios" in entry):
            raise ValueError("companion archives and scenarios require corpus manifest schema2")
        decoded = dict(entry)
        decoded["companions"] = []
        seen = {resolved}
        for companion in companions:
            companion_path = manifest_archive(path.parent, companion)
            if companion_path in seen:
                raise ValueError("manifest fixture repeats an archive path")
            seen.add(companion_path)
            decoded["companions"].append({**companion, "_resolved_path": str(companion_path)})
        scenarios = entry.get("scenarios", [{"name": "default-zero"}])
        if not isinstance(scenarios, list) or not 1 <= len(scenarios) <= 16:
            raise ValueError("manifest fixture requires a bounded nonempty scenario list")
        names = set()
        for scenario in scenarios:
            if not isinstance(scenario, dict) or not isinstance(scenario.get("name"), str) or \
                    not re.fullmatch(r"[A-Za-z0-9_.-]{1,128}", scenario["name"]) or scenario["name"] in names:
                raise ValueError("manifest scenarios require unique bounded names")
            names.add(scenario["name"])
            profile = synthetic_profile(scenario.get("profile"), scenario["name"])
            required = scenario.get("required_source_methods", [])
            if not isinstance(required, list) or len(required) > 32 or any(
                    not isinstance(method, str) or not 1 <= len(method) <= 2048 or
                    "->" not in method or "(" not in method for method in required):
                raise ValueError("scenario required source methods must be bounded method identities")
            scenario_label = label if scenario["name"] == "default-zero" else label + "@" + scenario["name"]
            result.append((scenario_label, resolved, {**decoded, "_fixture": label,
                                                     "_profile": profile, "_required_source_methods": required}))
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
    system_prefix = Path(args.system_llvm_prefix or os.environ.get("EXECAPP_SYSTEM_LLVM_PREFIX") or
                         Path(config).absolute().parent.parent).expanduser().absolute()
    if not (system_prefix / "llvm-system.json").is_file():
        raise ValueError("corpus ELF compilation requires a tools/system_llvm.py configured LLVM/LLD prefix")
    manifest = verify_system_llvm(system_prefix)
    if Path(config).absolute() != system_prefix / "bin/llvm-config":
        raise ValueError("--llvm-config must select bin/llvm-config from the declared system LLVM/LLD prefix")
    lld_libraries = [system_prefix / relative for relative in manifest["lld_static_libraries"]]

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
    compiler = args.cxx or os.environ.get("CXX") or shutil.which("clang++-21") or shutil.which("clang++")
    if not compiler:
        raise ValueError("a host C++26 compiler is required")
    from aosp_dex_dependency import host_inputs
    dex = host_inputs(args.aosp_dex_manifest, ROOT)
    binder_dependency = host_inputs(args.aosp_binder_manifest, ROOT)
    dependencies = merge_host_inputs(dex, binder_dependency)
    dependency_includes = [argument for path in dependencies["include_roots"] for argument in ("-isystem", str(path))]
    dependency_defines = ["-D" + value for value in dependencies["defines"]]
    fixture_directory = directory / "native-elf-fixtures"
    fixture_command = [sys.executable, str(ROOT / "tests/build_native_elf_fixtures.py"),
                       "--output", str(fixture_directory), "--compiler", compiler]
    fixture_build = subprocess.run(fixture_command, text=True, stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT, timeout=args.build_timeout, cwd=ROOT)
    report["host_binder_fixture"] = {
        "command": fixture_command, "diagnostics": fixture_build.stdout[-65536:],
        "return_code": fixture_build.returncode, "real_ndk": False,
        "sources": [{"path": name, "sha256": sha256(ROOT / name)} for name in (
            "tests/build_native_elf_fixtures.py", "tests/ndk_stub/binder_library.cpp",
            "tests/ndk_stub/android/binder_parcel.h", "tools/embed_native_link_stub.py")],
    }
    if fixture_build.returncode:
        raise RuntimeError("host Binder ELF fixture build failed; see build.host_binder_fixture")
    binder = fixture_directory / "libbinder_ndk.so"
    embedded = fixture_directory / "embedded_binder_stub.cpp"
    report["host_binder_fixture"].update({"library_sha256": sha256(binder),
                                         "embedded_source_sha256": sha256(embedded)})
    executable = directory / "parcel_compiler_framework_smoke"
    defines = [flag for flag in shlex.split(llvm("--cppflags")) if flag.startswith("-D")]
    command = [compiler, "-std=c++2c", "-O1", "-Wall", "-Wextra", "-Werror", "-pedantic",
               "-ffunction-sections", "-fdata-sections", "-pthread",
               "-I" + str(ROOT / "src"), "-I" + str(ROOT / "include"), "-I" + str(ROOT / "tests/ndk_stub"),
               "-isystem", include, *dependency_includes, *dependency_defines,
               *defines, *(str(path) for path in SOURCES), str(embedded),
               *(str(path) for path in dependencies["libraries"]), *dependencies["link_flags"],
               *(str(path) for path in lld_libraries), *link_flags, *manifest["lld_system_libraries"],
               "-Wl,--no-as-needed", str(binder), "-Wl,--as-needed", "-ldl",
               "-Wl,--gc-sections", "-Wl,--exclude-libs,ALL",
               "-Xlinker", "-rpath", "-Xlinker", libdir,
               "-Xlinker", "-rpath", "-Xlinker", str(fixture_directory),
               "-o", str(executable)]
    report.update({
        "status": "building", "command": command,
        "compiler": {"command": compiler, "version": capture([compiler, "--version"], 30)},
        "llvm": {"config": config, "version": llvm("--version"), "host_target": llvm("--host-target"),
                 "link_mode": "shared", "link_flags": link_flags, "libraries": llvm_inputs,
                 "header_sha256": sha256(Path(include) / "llvm/Config/llvm-config.h"),
                 "system_manifest_sha256": sha256(system_prefix / "llvm-system.json")},
        "lld": {"version": manifest["lld_version"], "drivers": manifest["lld_drivers"],
                "system_libraries": manifest["lld_system_libraries"],
                "libraries": [{"path": str(path), "sha256": sha256(path)} for path in lld_libraries]},
        "aosp_dex": {"manifest_sha256": sha256(args.aosp_dex_manifest), "provenance": dex["manifest"]},
        "aosp_binder": {"manifest_sha256": sha256(args.aosp_binder_manifest),
                        "provenance": binder_dependency["manifest"]},
        "sources": [{"path": str(path.relative_to(ROOT)), "sha256": sha256(path)} for path in SOURCES],
    })
    print(f"Building C++26 host probe with system LLVM/LLD {report['llvm']['version']}", flush=True)
    completed = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               timeout=args.build_timeout, cwd=ROOT)
    report["diagnostics"] = completed.stdout[-65536:]
    report["return_code"] = completed.returncode
    if completed.returncode:
        raise RuntimeError("host compiler probe build failed; see build.diagnostics")
    report["status"] = "passed"
    report["executable_sha256"] = sha256(executable)
    return executable


def verify_archive(evidence: dict, expected: dict) -> None:
    evidence["expected_sha256"] = expected["sha256"]
    evidence["api_level"] = expected["api_level"]
    evidence["origin"] = expected.get("origin", {})
    if evidence["jar"]["sha256"] != expected["sha256"] or evidence["jar"]["bytes"] != expected["bytes"]:
        raise ValueError("framework JAR differs from its pinned manifest hash/size")
    if "dex" in expected and evidence["dex"] != expected["dex"]:
        raise ValueError("framework DEX entries differ from their pinned manifest")
    evidence["manifest_verified"] = True


def inspect_fixture(executable: Path, label: str, jar: Path, directory: Path,
                    timeout: float, llvm_version: str, expected: dict | None = None) -> dict:
    result = {"label": label, "jar": {"path": str(jar)}, "status": "failed"}
    try:
        profile = expected.get("_profile", synthetic_profile()) if expected is not None else synthetic_profile()
        result["synthetic_profile"] = profile
        result["fixture"] = expected.get("_fixture", label) if expected is not None else label
        dex = extract_dex(jar, directory / "primary", result)
        if expected is not None:
            verify_archive(result, expected)
        result["companion_archives"] = []
        for index, companion in enumerate(expected.get("companions", []) if expected else []):
            archive_evidence = {}
            dex += extract_dex(Path(companion["_resolved_path"]), directory / f"companion-{index}", archive_evidence)
            result["companion_archives"].append(archive_evidence)
            verify_archive(archive_evidence, companion)
        if len(dex) > Limits().dex_count or sum(
                entry["bytes"] for archive in [result, *result["companion_archives"]] for entry in archive["dex"]
        ) > Limits().total_dex_bytes:
            raise ValueError("combined framework archives exceed the DEX count/byte limit")
        profile_path = directory / "synthetic-profile.json"
        profile_path.write_text(json.dumps(profile, sort_keys=True) + "\n", encoding="utf-8")
        completed = subprocess.run([str(executable), "--json", "--profile", str(profile_path),
                                    *(str(path) for path in dex)],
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
                "synthetic_static_gate_default", "real_parcel_execution", "device_writer_oracle",
                "android_arm64_device_validation", "framework_method_execution",
            )
        ):
            raise ValueError("native report overstates the host-only evidence")
        if inspection.get("synthetic_static_primitive_default") != 0 or inspection.get("synthetic_profile") != profile:
            raise ValueError("native report differs from the declared synthetic scenario")
        if completed.returncode or inspection.get("status") != "passed":
            raise ValueError("framework reader analysis/codegen/RX mapping failed; see inspection")
        readers = inspection.get("readers", [])
        if len(readers) != 2 or not all(reader.get("native_emitted") and reader.get("rx_mapped")
                                        and reader.get("executed") is False for reader in readers):
            raise ValueError("incomplete or overstated native reader evidence")
        used = inspection.get("synthetic_overrides_used", {})
        for category in ("static_fields", "reference_types", "class_loaders"):
            if used.get(category) != sorted(profile[category]):
                raise ValueError("synthetic scenario did not exercise every declared " + category + " assumption")
        required = expected.get("_required_source_methods", []) if expected else []
        methods = [method for reader in readers for method in reader.get("source_methods", [])]
        missing = [method for method in required if not any(
            isinstance(actual, str) and actual.startswith(method + " [source=") for actual in methods)]
        if missing:
            raise ValueError("scenario did not compile required vendor/helper source methods: " + ", ".join(missing))
        result["required_source_methods_verified"] = required
        result["status"] = "passed"
    except (OSError, ValueError, RuntimeError, zipfile.BadZipFile, subprocess.TimeoutExpired) as error:
        result["error"] = str(error)
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--llvm-config", required=True, help="installed system LLVM config executable")
    parser.add_argument("--system-llvm-prefix", type=Path,
                        help="verified LLVM/LLD declaration; defaults to LLVM_CONFIG's parent prefix")
    parser.add_argument("--aosp-dex-manifest", type=Path, required=True,
                        help="native Bazel host DEX provenance (bazel-bin/dex_host-build.json)")
    binder_manifest_environment = os.environ.get("EXECAPP_BINDER_MANIFEST")
    parser.add_argument("--aosp-binder-manifest", type=Path,
                        default=Path(binder_manifest_environment) if binder_manifest_environment else None,
                        help="native Bazel Binder provenance; defaults to EXECAPP_BINDER_MANIFEST")
    parser.add_argument("--framework", action="append", type=parse_framework, default=[],
                        metavar="LABEL=JAR", help="repeat for each developer-provided framework")
    parser.add_argument("--manifest", type=Path,
                        help="pinned corpus manifest; defaults to tests/frameworks/manifest.json when no --framework is given")
    parser.add_argument("--output", type=Path, required=True, help="JSON evidence report")
    parser.add_argument("--cxx", help="one C++26 compiler executable, without shell flags")
    parser.add_argument("--timeout", type=float, default=120, help="per-framework seconds")
    parser.add_argument("--build-timeout", type=float, default=600, help="host compile seconds")
    args = parser.parse_args(argv)
    if args.aosp_binder_manifest is None:
        parser.error("--aosp-binder-manifest or EXECAPP_BINDER_MANIFEST is required")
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
        "host_only": True, "synthetic_static_gate_default": False,
        "synthetic_static_primitive_default": 0,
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
                if (directory / str(index)).is_dir():
                    shutil.rmtree(directory / str(index))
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
