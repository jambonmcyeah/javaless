#!/usr/bin/env python3
"""Build the BCR-resolved LLVM dependency inside a declared Bazel action.

Sources are fetched only by Bzlmod repository resolution. This program configures
and compiles local source inputs, installs selected static component libraries,
and records their checksums. Temporary object files are not action outputs.
"""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import platform
import re
import shlex
import shutil
import subprocess
import sys
import tempfile

from build_lief import headers_sha256, run, sha256, target_description
from system_llvm import verify_install as verify_system_llvm


ROOT = Path(__file__).absolute().parents[1]
LOCK_FILE = ROOT / "third_party/llvm.lock.json"


def load_lock(path: Path = LOCK_FILE) -> dict:
    lock = json.loads(path.read_text(encoding="utf-8"))
    if lock.get("schema_version") != 1 or lock.get("module") != "llvm-project":
        raise ValueError("Unsupported LLVM dependency lock")
    return lock


def native_target(target: dict) -> str:
    architecture = target.get("abi", target.get("machine", "")).lower()
    if architecture in ("x86_64", "amd64"):
        return "X86"
    if architecture in ("arm64-v8a", "aarch64", "arm64"):
        return "AArch64"
    raise ValueError(f"Unsupported LLVM native architecture: {architecture}")


def verify_debug_policy(directory: Path) -> None:
    """Check generated compiler commands, including NDK-injected defaults.

    The NDK prepends -g even for Release. An explicit later -g0 keeps temporary
    objects, installed archives, and the Bazel cache within a useful disk size.
    """
    commands = json.loads((directory / "compile_commands.json").read_text())
    if not commands:
        raise ValueError("LLVM configuration did not export compiler commands")
    mode = re.compile(r"-g(?:[0-3]|gdb[0-3]?|line-tables-only|line-directives-only|full)?$")
    for command in commands:
        arguments = command.get("arguments") or shlex.split(command["command"])
        modes = [argument for argument in arguments if mode.fullmatch(argument)]
        if not modes or modes[-1] != "-g0":
            source = command.get("file", "<unknown source>")
            flags = shlex.join(modes) if modes else "<none>"
            raise ValueError(
                "LLVM compiler command does not disable debug information after NDK defaults: "
                f"{source} (debug flags in order: {flags}; expected final -g0)")


def source_metadata(source: Path, manifest: Path, lock: dict) -> dict:
    metadata = json.loads(manifest.read_text(encoding="utf-8"))
    for key in ("module", "module_version", "llvm_version", "archive_integrity"):
        if metadata.get(key) != lock[key]:
            raise ValueError(f"BCR LLVM source {key} does not match the dependency lock")
    if metadata.get("schema_version") != 1 or any(
            not (source / project / "CMakeLists.txt").is_file() for project in ("llvm", "lld")):
        raise ValueError("Missing BCR LLVM source tree; build its repository source inputs first")
    return metadata


def verify_install(prefix: Path, *, ndk: Path | None = None, abi: str | None = None,
                   api: int = 37, lock_path: Path = LOCK_FILE) -> dict:
    prefix = prefix.expanduser().absolute()
    ndk = ndk.expanduser().absolute() if ndk else None
    lock = load_lock(lock_path)
    path = prefix / "llvm-build.json"
    if not path.is_file():
        raise ValueError(f"Missing Bazel-built LLVM installation: {path}")
    manifest = json.loads(path.read_text(encoding="utf-8"))
    expected_target = target_description(ndk, abi, api)
    expected = {"schema_version": 1, "name": "LLVM", "module_version": lock["module_version"],
                "llvm_version": lock["llvm_version"], "archive_integrity": lock["archive_integrity"],
                "lock_sha256": sha256(lock_path), "target": expected_target,
                "native_target": native_target(expected_target), "include_directory": "include",
                "debug_information": False, "lld_version": lock["llvm_version"],
                "lld_drivers": ["ELF"]}
    for key, value in expected.items():
        if manifest.get(key) != value:
            raise ValueError(f"LLVM installation {key} does not match this source/target; rebuild it")
    libraries = manifest.get("static_libraries", [])
    checksums = manifest.get("library_sha256", {})
    if not libraries or len(libraries) != len(set(libraries)) or set(libraries) != set(checksums):
        raise ValueError("Invalid LLVM static component manifest")
    if not {"lib/liblldELF.a", "lib/liblldCommon.a"} <= set(libraries):
        raise ValueError("LLVM installation is missing embedded LLD ELF/Common libraries")
    for relative in libraries:
        if not re.fullmatch(r"lib/lib(?:LLVM[A-Za-z0-9_]+|lldELF|lldCommon)\.a", relative):
            raise ValueError("Invalid installed LLVM component path")
        file = prefix / relative
        if not file.is_file() or sha256(file) != checksums[relative]:
            raise ValueError(f"LLVM component checksum changed: {relative}")
    for flag in manifest.get("system_libraries", []):
        if flag != "-pthread" and not re.fullmatch(r"-l[A-Za-z0-9_+.-]+", flag):
            raise ValueError(f"Unexpected LLVM system library flag: {flag}")
    if headers_sha256(prefix / "include") != manifest.get("headers_sha256"):
        raise ValueError("LLVM public/header checksums changed")
    if not (prefix / "include/lld/Common/Driver.h").is_file():
        raise ValueError("LLVM installation is missing the embedded LLD public interface")
    version_header = (prefix / "include/lld/Common/Version.inc").read_text()
    if not re.search(r'#define\s+LLD_VERSION_STRING\s+"' + re.escape(lock["llvm_version"]) + r'"',
                     version_header):
        raise ValueError("Installed LLD headers do not match the pinned source version")
    configuration = (prefix / "include/llvm/Config/llvm-config.h").read_text()
    selected = re.search(r"#define\s+LLVM_NATIVE_TARGET\s+LLVMInitialize(\w+)Target\b", configuration)
    if not selected or selected.group(1) != manifest["native_target"]:
        raise ValueError("LLVM InitializeNativeTarget headers select the wrong architecture")
    if expected_target["kind"] == "host":
        for relative in ("bin/llvm-config", "bin/llvm-tblgen"):
            file = prefix / relative
            if not file.is_file() or sha256(file) != manifest.get("tool_sha256", {}).get(relative):
                raise ValueError(f"LLVM host tool checksum changed: {relative}")
    return manifest


def android_configuration(path: Path | None) -> tuple[Path | None, str | None, int]:
    if path is None:
        return None, None, 37
    config = json.loads(path.read_text(encoding="utf-8"))
    if config.get("schema_version") != 1 or config.get("platform_api") != 37:
        raise ValueError("Expected Android 17 toolchain configuration")
    ndk = Path(config["ndk_root"])
    if not ndk.is_absolute():
        ndk = path.parent / ndk
    return ndk.absolute(), config.get("abi", "arm64-v8a"), config["native_api"]


def materialize_installed_headers(directory: Path) -> None:
    """Make CMake-installed source-facade headers independent of the workspace.

    LLVM/LLD's install(DIRECTORY) preserves source-input symlinks. Copy their
    bytes while the declared source inputs are available, before hashing the
    installation. Generated regular headers retain their own contents.
    """
    for path in sorted(directory.rglob("*")):
        if not path.is_symlink():
            continue
        if not path.is_file():
            raise ValueError(f"Unsupported installed LLVM header symlink: {path}")
        with tempfile.NamedTemporaryFile(dir=path.parent, prefix=".materialized-", delete=False) as temporary:
            replacement = Path(temporary.name)
            try:
                with path.open("rb") as source:
                    shutil.copyfileobj(source, temporary)
                temporary.flush()
                replacement.chmod(0o644)
                replacement.replace(path)
            finally:
                replacement.unlink(missing_ok=True)


def build(source: Path, source_manifest: Path, output: Path, *, ndk: Path | None,
          abi: str | None, api: int, host_tools: Path | None, cmake: str,
          jobs: int, lock_path: Path = LOCK_FILE) -> dict:
    if ndk is None:
        raise ValueError("Host LLVM/LLD must use the installed system dependency; source builds require an Android NDK")
    source, output = source.absolute(), output.absolute()
    lock = load_lock(lock_path)
    source_metadata(source, source_manifest, lock)
    target = target_description(ndk, abi, api)
    architecture = native_target(target)
    if jobs < 1:
        raise ValueError("Build parallelism must be positive")
    host_manifest = None
    if ndk:
        if host_tools is None:
            raise ValueError("An Android LLVM build requires the Bazel host LLVM dependency")
        host_tools = host_tools.absolute()
        host_manifest = verify_system_llvm(host_tools)
    output.mkdir(parents=True, exist_ok=True)
    # Only installed archives/headers/tools are cached by Bazel, not this large
    # CMake object tree. A source or build-option change creates a new action.
    with tempfile.TemporaryDirectory(prefix="execapp-llvm-") as temporary:
        work = Path(temporary)
        options = {
            "EXECAPP_LLVM_SOURCE": str(source), "EXECAPP_LLVM_TARGET": architecture,
            "CMAKE_BUILD_TYPE": "Release", "CMAKE_INSTALL_PREFIX": str(output),
            "CMAKE_INSTALL_LIBDIR": "lib", "CMAKE_POSITION_INDEPENDENT_CODE": "ON",
            "CMAKE_C_FLAGS": "-g0 -ffunction-sections -fdata-sections",
            "CMAKE_CXX_FLAGS": "-g0 -ffunction-sections -fdata-sections",
            "CMAKE_ASM_FLAGS": "-g0",
            "CMAKE_EXPORT_COMPILE_COMMANDS": "ON",
            "BUILD_SHARED_LIBS": "OFF", "LLVM_BUILD_LLVM_DYLIB": "OFF", "LLVM_LINK_LLVM_DYLIB": "OFF",
            "LLVM_ENABLE_PROJECTS": "lld", "LLD_BUILD_TOOLS": "OFF",
            "LLVM_ENABLE_RUNTIMES": "", "LLVM_INCLUDE_RUNTIMES": "OFF",
            "LLVM_TARGETS_TO_BUILD": architecture, "LLVM_TARGET_ARCH": architecture,
            "LLVM_INCLUDE_TESTS": "OFF", "LLVM_INCLUDE_EXAMPLES": "OFF",
            "LLVM_INCLUDE_BENCHMARKS": "OFF", "LLVM_INCLUDE_DOCS": "OFF",
            "LLVM_INCLUDE_TOOLS": "ON", "LLVM_BUILD_TOOLS": "OFF",
            "LLVM_INCLUDE_UTILS": "ON", "LLVM_BUILD_UTILS": "OFF", "LLVM_INSTALL_UTILS": "ON",
            "LLVM_TOOL_REMARKS_SHLIB_BUILD": "OFF",
            "LLVM_ENABLE_ASSERTIONS": "OFF", "LLVM_ENABLE_EH": "OFF", "LLVM_ENABLE_RTTI": "OFF",
            "LLVM_ENABLE_PIC": "ON", "LLVM_ENABLE_ZLIB": "OFF", "LLVM_ENABLE_ZSTD": "OFF",
            "LLVM_ENABLE_TERMINFO": "OFF", "LLVM_ENABLE_LIBXML2": "OFF", "LLVM_ENABLE_LIBEDIT": "OFF",
            "LLVM_ENABLE_LIBPFM": "OFF", "LLVM_ENABLE_CURL": "OFF", "LLVM_ENABLE_HTTPLIB": "OFF",
            "LLVM_ENABLE_FFI": "OFF", "LLVM_ENABLE_Z3_SOLVER": "OFF", "LLVM_ENABLE_BINDINGS": "OFF",
            "LLVM_ENABLE_BACKTRACES": "OFF", "LLVM_ENABLE_CRASH_OVERRIDES": "OFF",
            "LLVM_ENABLE_DUMP": "OFF", "LLVM_ENABLE_PLUGINS": "OFF", "LLVM_APPEND_VC_REV": "OFF",
            "LLVM_PARALLEL_COMPILE_JOBS": str(jobs), "LLVM_PARALLEL_LINK_JOBS": "1",
        }
        if ndk:
            triple = ("aarch64-linux-android" if abi == "arm64-v8a" else "x86_64-linux-android") + str(api)
            options.update({
                "CMAKE_TOOLCHAIN_FILE": str(ndk / "build/cmake/android.toolchain.cmake"),
                "ANDROID_ABI": abi, "ANDROID_PLATFORM": f"android-{api}", "ANDROID_STL": "c++_static",
                "LLVM_HOST_TRIPLE": triple, "LLVM_DEFAULT_TARGET_TRIPLE": triple,
                "LLVM_NATIVE_ARCH": architecture,
                "LLVM_TABLEGEN": str(host_tools / "bin/llvm-tblgen"),
                "LLVM_NATIVE_TOOL_DIR": str(host_tools / "bin"),
                "LLVM_CONFIG_PATH": str(host_tools / "bin/llvm-config"),
            })
        env = dict(os.environ)
        env["TMPDIR"] = str(work)
        generator = "Ninja" if shutil.which("ninja") else "Unix Makefiles"
        run([cmake, "-S", ROOT / "tools/llvm_embed", "-B", work, "-G", generator] +
            [f"-D{key}={value}" for key, value in sorted(options.items())], env=env)
        verify_debug_policy(work)
        run([cmake, "--build", work, "--target", "execapp_llvm", "--parallel", str(jobs)], env=env)
        for component in ("execapp-llvm", "llvm-headers"):
            run([cmake, "--install", work, "--component", component], env=env, capture=True)
        materialize_installed_headers(output / "include")
        libraries = (work / "execapp-llvm-libraries.txt").read_text().splitlines()
        system_libraries = (work / "execapp-llvm-system-libs.txt").read_text().splitlines()
    manifest = {
        "schema_version": 1, "name": "LLVM", "module_version": lock["module_version"],
        "llvm_version": lock["llvm_version"], "archive_integrity": lock["archive_integrity"],
        "lock_sha256": sha256(lock_path), "target": target, "native_target": architecture,
        "include_directory": "include", "static_libraries": libraries, "debug_information": False,
        "lld_version": lock["llvm_version"], "lld_drivers": ["ELF"],
        "library_sha256": {relative: sha256(output / relative) for relative in libraries},
        "system_libraries": system_libraries, "headers_sha256": headers_sha256(output / "include"),
        "tool_sha256": {relative: sha256(output / relative) for relative in
                        (("bin/llvm-config", "bin/llvm-tblgen") if ndk is None else ())},
    }
    if host_manifest is not None:
        manifest["host_tools"] = {
            "origin": "system", "llvm_version": host_manifest["llvm_version"],
            "tablegen_version": host_manifest["tablegen_version"],
            "manifest_sha256": sha256(host_tools / "llvm-system.json"),
        }
    (output / "llvm-build.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    verify_install(output, ndk=ndk, abi=abi, api=api, lock_path=lock_path)
    print(f"Built LLVM {lock['llvm_version']} from BCR {lock['module_version']} for {architecture}: {output}")
    return manifest


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    action = commands.add_parser("bazel-build")
    action.add_argument("--source-root", type=Path, required=True)
    action.add_argument("--source-manifest", type=Path, required=True)
    action.add_argument("--output-dir", type=Path, required=True)
    action.add_argument("--lock-file", type=Path, default=LOCK_FILE)
    action.add_argument("--toolchain-config", type=Path)
    action.add_argument("--host-tools-prefix", type=Path)
    action.add_argument("--cmake", default=os.environ.get("EXECAPP_CMAKE", "cmake"))
    action.add_argument("--jobs", type=int, default=min(os.cpu_count() or 1, 2))
    check = commands.add_parser("verify-install")
    check.add_argument("--install-dir", type=Path, required=True)
    check.add_argument("--toolchain-config", type=Path)
    args = parser.parse_args()
    try:
        ndk, abi, api = android_configuration(args.toolchain_config)
        if args.command == "verify-install":
            verify_install(args.install_dir, ndk=ndk, abi=abi, api=api)
            print(f"Verified LLVM installation at {args.install_dir}")
        else:
            build(args.source_root, args.source_manifest, args.output_dir, ndk=ndk, abi=abi, api=api,
                  host_tools=args.host_tools_prefix, cmake=args.cmake, jobs=args.jobs,
                  lock_path=args.lock_file)
        return 0
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        print(f"build_llvm: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
