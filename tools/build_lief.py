#!/usr/bin/env python3
"""Verify pinned LIEF sources and build a static DEX-only library.

The Bazel repository rule fetches the SHA-pinned source archive and
rules_foreign_cc compiles it with CMake. ``finalize-install`` only copies the
declared installation and records checksums; it does not run a compiler.
No build subcommand accesses the network. ``prepare`` remains an optional
Git-based workflow for a manual local build.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shlex
import shutil
import subprocess
import sys


LOCK_FILE = Path(__file__).resolve().parents[1] / "third_party" / "lief.lock.json"


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def headers_sha256(directory: Path) -> str:
    digest = hashlib.sha256()
    files = sorted(path for path in directory.rglob("*") if path.is_file())
    if not files:
        raise ValueError(f"Missing installed LIEF headers: {directory}")
    for path in files:
        digest.update(path.relative_to(directory).as_posix().encode("utf-8") + b"\0")
        digest.update(bytes.fromhex(sha256(path)))
    return digest.hexdigest()


def run(argv: list[str | Path], *, cwd: Path | None = None,
        env: dict[str, str] | None = None, capture: bool = False) -> str:
    command = [str(part) for part in argv]
    print("+ " + shlex.join(command), flush=True)
    result = subprocess.run(command, cwd=cwd, env=env, text=True,
                            stdout=subprocess.PIPE if capture else None,
                            stderr=subprocess.STDOUT if capture else None)
    if result.returncode:
        if capture and result.stdout:
            print(result.stdout, file=sys.stderr, end="")
        raise subprocess.CalledProcessError(result.returncode, command)
    return result.stdout or ""


def load_lock(path: Path = LOCK_FILE) -> dict:
    lock = json.loads(path.read_text(encoding="utf-8"))
    if lock.get("schema_version") != 1 or lock.get("name") != "LIEF":
        raise ValueError("Unsupported LIEF dependency lock")
    if not re.fullmatch(r"[0-9a-f]{40}", lock.get("commit", "")):
        raise ValueError("LIEF lock must pin a complete Git commit")
    archive = lock.get("source_archive", {})
    if (not archive.get("url", "").startswith("https://") or
            lock["commit"] not in archive.get("url", "") or
            archive.get("strip_prefix") != "LIEF-" + lock["commit"] or
            archive.get("tree_hash_algorithm") != "sha256-content-tree-v1" or
            not re.fullmatch(r"[0-9a-f]{64}", archive.get("sha256", "")) or
            not re.fullmatch(r"[0-9a-f]{64}", archive.get("source_tree_sha256", "")) or
            not isinstance(archive.get("source_file_count"), int) or
            not 1 <= archive["source_file_count"] <= 100000):
        raise ValueError("LIEF lock must pin its archive and complete source content tree")
    return lock


def source_tree_snapshot(source: Path) -> tuple[str, list[str]]:
    """Hash logical file paths and bytes, identically before/after Bazel staging.

    Git metadata is excluded. Directory aliases are expanded: Bazel declares
    their individual files and may materialize them as ordinary directories.
    File symlinks likewise hash their bytes, not sandbox-specific link targets.
    """
    if not source.is_dir():
        raise ValueError(f"Missing LIEF source directory: {source}")
    files: dict[str, Path] = {}
    pending = [(source, frozenset())]
    total_bytes = 0
    while pending:
        directory, ancestors = pending.pop()
        real_directory = directory.resolve()
        if real_directory in ancestors:
            raise ValueError(f"Cyclic source directory alias: {directory}")
        ancestors = ancestors | {real_directory}
        for entry in sorted(directory.iterdir()):
            if directory == source and entry.name == ".git":
                continue
            if entry.is_dir():
                pending.append((entry, ancestors))
            elif entry.is_file():
                relative = entry.relative_to(source).as_posix()
                total_bytes += entry.stat().st_size
                if len(files) >= 100000 or total_bytes > 1024 * 1024 * 1024:
                    raise ValueError("LIEF source tree exceeds the bounded verification limit")
                files[relative] = entry
            else:
                raise ValueError(f"Unsupported or broken source entry: {entry}")
    digest = hashlib.sha256()
    for relative, path in sorted(files.items()):
        digest.update(b"file\0" + relative.encode("utf-8") + b"\0" + bytes.fromhex(sha256(path)))
    return digest.hexdigest(), sorted(files)


def source_manifest_data(source: Path, lock: dict) -> dict:
    archive = lock["source_archive"]
    tree_sha256, files = source_tree_snapshot(source)
    if tree_sha256 != archive["source_tree_sha256"] or len(files) != archive["source_file_count"]:
        raise ValueError("LIEF source content tree does not match its pinned archive")
    return {"schema_version": 1, "name": "LIEF", "version": lock["version"],
            "commit": lock["commit"], "repository": lock["repository"],
            "source_archive": archive, "source_subdirectory": "src", "files": files}


def write_source_manifest(source: Path, output: Path, lock: dict) -> None:
    if (source / ".git").exists():
        raise ValueError("Bazel archive sources must not contain Git metadata")
    manifest = source_manifest_data(source, lock)
    for name in manifest["files"]:
        if Path(name).name in ("BUILD", "BUILD.bazel"):
            raise ValueError("Pinned LIEF archive contains an unexpected Bazel package boundary")
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")


def verify_source(source: Path, lock: dict, source_manifest: Path | None = None) -> None:
    if not (source / "CMakeLists.txt").is_file():
        raise ValueError(f"Missing LIEF CMake source: {source}")
    if source_manifest is not None:
        if (source / ".git").exists():
            raise ValueError("Bazel archive sources must not contain Git metadata")
        if source_manifest.stat().st_size > 2 * 1024 * 1024:
            raise ValueError("LIEF source manifest exceeds its bounded size")
        manifest = json.loads(source_manifest.read_text(encoding="utf-8"))
        # Recompute the complete pinned tree. A forged commit marker or a
        # matching bundled ZIP cannot authorize edited C++/CMake source files.
        expected = source_manifest_data(source, lock)
        if manifest != expected:
            raise ValueError("LIEF source provenance manifest does not match the pinned tree")
    else:
        if not (source / ".git").exists():
            raise ValueError(f"LIEF archive build requires --source-manifest; no Git checkout at {source}")
        commit = run(["git", "rev-parse", "HEAD"], cwd=source, capture=True).strip()
        if commit != lock["commit"]:
            raise ValueError(f"LIEF checkout is {commit}; lock requires {lock['commit']}")
        changed = run(["git", "status", "--porcelain", "--untracked-files=all"],
                      cwd=source, capture=True)
        if changed:
            raise ValueError("LIEF checkout has local changes; use a clean prepared source directory")
    for archive in lock["bundled_archives"]:
        path = source / archive["path"]
        if not path.is_file() or sha256(path) != archive["sha256"]:
            raise ValueError(f"Missing or changed pinned LIEF dependency archive: {path}")


def prepare_source(source: Path, lock: dict) -> None:
    if not source.exists():
        source.parent.mkdir(parents=True, exist_ok=True)
        run(["git", "clone", "--depth", "1", "--single-branch", "--branch",
             lock["tag"], lock["repository"], source])
    verify_source(source, lock)
    print(f"Prepared LIEF {lock['version']} at {source}")


def cmake_version(cmake: str) -> str:
    output = run([cmake, "--version"], capture=True)
    found = re.search(r"cmake version (\d+\.\d+(?:\.\d+)?)", output)
    if not found:
        raise ValueError("Cannot determine CMake version")
    version = found.group(1)
    if tuple(map(int, version.split("."))) < (3, 24):
        raise ValueError("LIEF 1.0.0 requires CMake 3.24 or newer")
    return version


def target_description(ndk: Path | None, abi: str | None, api: int) -> dict:
    if ndk is None:
        if abi is not None:
            raise ValueError("--abi requires --ndk")
        return {"kind": "host", "system": platform.system(), "machine": platform.machine()}
    if abi not in ("arm64-v8a", "x86_64"):
        raise ValueError("An Android build requires --abi arm64-v8a or --abi x86_64")
    if not 29 <= api <= 37:
        raise ValueError("--api must be between 29 and 37, matching the APK native API")
    if not (ndk / "build" / "cmake" / "android.toolchain.cmake").is_file():
        raise ValueError(f"Missing Android NDK CMake toolchain in {ndk}")
    properties = ndk / "source.properties"
    match = re.search(r"^Pkg\.Revision\s*=\s*(.+)$", properties.read_text(), re.MULTILINE)
    if not match:
        raise ValueError(f"Cannot determine NDK revision from {properties}")
    return {"kind": "android", "abi": abi, "api": api,
            "ndk_revision": match.group(1).strip(), "stl": "c++_static"}


def verify_install(install: Path, *, ndk: Path | None = None, abi: str | None = None,
                   api: int = 37, lock_path: Path = LOCK_FILE) -> dict:
    """Validate cached or configured artifacts without invoking a build or Git."""
    install = install.expanduser().resolve()
    ndk = ndk.expanduser().resolve() if ndk else None
    lock = load_lock(lock_path)
    manifest_path = install / "lief-build.json"
    if not manifest_path.is_file():
        raise ValueError(f"Missing prepared LIEF installation: {manifest_path}. Run tools/build_lief.py build first.")
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    for key, expected in {"schema_version": 1, "name": "LIEF", "version": lock["version"],
                          "commit": lock["commit"], "lock_sha256": sha256(lock_path),
                          "include_directory": "include", "static_library": "lib/libLIEF.a",
                          "supported_dex_versions": lock["supported_dex_versions"]}.items():
        if manifest.get(key) != expected:
            raise ValueError(f"Prepared LIEF {key} does not match the pinned build; rebuild the dependency")
    if manifest.get("target") != target_description(ndk, abi, api):
        raise ValueError("Prepared LIEF target does not match this host or Android ABI/API/NDK/STL")
    library = install / "lib/libLIEF.a"
    if not library.is_file() or sha256(library) != manifest.get("static_library_sha256"):
        raise ValueError("Prepared LIEF static library is missing or its checksum changed")
    for name in ("LIEF/config.h", "LIEF/DEX/Parser.hpp", "LIEF/DEX/instructions.hpp"):
        if not (install / "include" / name).is_file():
            raise ValueError(f"Missing installed LIEF header: {name}")
    if headers_sha256(install / "include") != manifest.get("headers_sha256"):
        raise ValueError("Prepared LIEF header checksums changed or are missing; rebuild the dependency")
    return manifest


def build_lief(source: Path, build: Path, install: Path, *, cmake: str,
               ndk: Path | None, abi: str | None, api: int, jobs: int,
               generator: str, lock_path: Path = LOCK_FILE,
               source_manifest: Path | None = None) -> dict:
    source, build, install = (path.expanduser().resolve() for path in (source, build, install))
    ndk = ndk.expanduser().resolve() if ndk else None
    lock = load_lock(lock_path)
    verify_source(source, lock, source_manifest)
    version = cmake_version(cmake)
    target = target_description(ndk, abi, api)
    for output in (build, install):
        if output == source or source in output.parents or output in source.parents:
            raise ValueError("Keep build and installation directories outside the LIEF source tree")
    if build == install:
        raise ValueError("Build and installation directories must be different")
    if jobs < 1:
        raise ValueError("--jobs must be positive")

    options = dict(lock["cmake_options"])
    options.update({
        "CMAKE_BUILD_TYPE": "MinSizeRel",
        "CMAKE_INSTALL_PREFIX": str(install),
        "CMAKE_INSTALL_LIBDIR": "lib",
        "CMAKE_C_FLAGS": "-ffunction-sections -fdata-sections",
        "CMAKE_CXX_FLAGS": "-ffunction-sections -fdata-sections",
        "FETCHCONTENT_UPDATES_DISCONNECTED": "ON",
    })
    # Override any cached URL with an already verified local archive. LIEF's
    # FetchContent step only unpacks these files; it downloads no dependency.
    for archive in lock["bundled_archives"]:
        options[archive["cmake_url_variable"]] = str(source / archive["path"])
    if ndk:
        options.update({
            "CMAKE_TOOLCHAIN_FILE": str(ndk / "build" / "cmake" / "android.toolchain.cmake"),
            "ANDROID_ABI": abi,
            "ANDROID_PLATFORM": f"android-{api}",
            "ANDROID_STL": "c++_static",
        })

    # CMake caches compilers and toolchains. Refuse to reuse a build directory
    # for a different ABI, NDK, source or lock rather than silently mixing them.
    request = {"lock_sha256": sha256(lock_path), "source": str(source),
               "target": target, "generator": generator, "options": options}
    build.mkdir(parents=True, exist_ok=True)
    request_file = build / "javaless-lief-build-request.json"
    if request_file.is_file() and json.loads(request_file.read_text()) != request:
        raise ValueError("LIEF build settings changed; select a new --build-dir")
    request_file.write_text(json.dumps(request, indent=2) + "\n", encoding="utf-8")
    env = dict(os.environ)
    # Archive builds have no .git directory. Pin the generated version header
    # identically for Git and Bazel sources instead of relying on ambient Git.
    env["LIEF_VERSION_ENV"] = lock["version"]
    env["LIEF_COMMIT"] = lock["commit"]
    env["LIEF_BRANCH"] = lock["tag"]
    temporary = build / "tmp"
    temporary.mkdir(exist_ok=True)
    env["TMPDIR"] = str(temporary)
    run([cmake, "-S", source, "-B", build, "-G", generator] +
        [f"-D{key}={value}" for key, value in sorted(options.items())], env=env)
    run([cmake, "--build", build, "--target", "LIB_LIEF", "--parallel", str(jobs)], env=env)
    install_output = run([cmake, "--install", build], env=env, capture=True)
    (build / "javaless-lief-install.log").write_text(install_output, encoding="utf-8")

    library = install / "lib" / "libLIEF.a"
    for required in (library, install / "include/LIEF/config.h",
                     install / "include/LIEF/DEX/Parser.hpp",
                     install / "include/LIEF/DEX/instructions.hpp"):
        if not required.is_file():
            raise ValueError(f"LIEF installation did not produce {required}")
    manifest = {
        "schema_version": 1, "name": "LIEF", "version": lock["version"],
        "commit": lock["commit"], "lock_sha256": request["lock_sha256"],
        "target": target, "cmake_version": version,
        "include_directory": "include", "static_library": "lib/libLIEF.a",
        "static_library_sha256": sha256(library),
        "headers_sha256": headers_sha256(install / "include"),
        "supported_dex_versions": lock["supported_dex_versions"],
    }
    (install / "lief-build.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(f"Built LIEF {lock['version']} ({target['kind']}) at {install}")
    return manifest


def configured_target(toolchain_config: Path | None) -> tuple[Path | None, str | None, int]:
    ndk, abi, api = None, None, 37
    if toolchain_config is not None:
        config_path = toolchain_config.expanduser().absolute()
        config = json.loads(config_path.read_text(encoding="utf-8"))
        if config.get("schema_version") != 1:
            raise ValueError("Unsupported Android toolchain configuration")
        if not isinstance(config.get("ndk_root"), str) or not config["ndk_root"]:
            raise ValueError("Android toolchain configuration requires ndk_root")
        ndk = Path(config["ndk_root"]).expanduser()
        if not ndk.is_absolute(): ndk = config_path.parent / ndk
        abi, api = config.get("abi"), config.get("native_api")
        if not isinstance(api, int):
            raise ValueError("Android toolchain configuration requires integer native_api")
    return ndk, abi, api


def finalize_install(install: Path, source_manifest: Path, output: Path, *,
                     toolchain_config: Path | None = None, lock_path: Path = LOCK_FILE) -> dict:
    """Normalize a foreign_cc installation; never invoke CMake, Git or network.

    Source bytes were checked by the integrity-pinned repository rule before
    foreign_cc consumed them as declared action inputs. This action validates
    that provenance, copies the complete installation, and checks its outputs.
    """
    lock = load_lock(lock_path)
    if source_manifest.stat().st_size > 2 * 1024 * 1024:
        raise ValueError("LIEF source manifest exceeds its bounded size")
    provenance = json.loads(source_manifest.read_text(encoding="utf-8"))
    for key, expected in {"schema_version": 1, "name": "LIEF", "version": lock["version"],
                          "commit": lock["commit"], "repository": lock["repository"],
                          "source_archive": lock["source_archive"], "source_subdirectory": "src"}.items():
        if provenance.get(key) != expected:
            raise ValueError(f"foreign_cc LIEF source provenance has a mismatched {key}")
    files = provenance.get("files")
    if (not isinstance(files, list) or not all(isinstance(name, str) for name in files) or
            files != sorted(set(files)) or len(files) != lock["source_archive"]["source_file_count"] or
            any(not name or Path(name).is_absolute() or ".." in Path(name).parts for name in files)):
        raise ValueError("foreign_cc LIEF source provenance has an invalid complete file list")
    ndk, abi, api = configured_target(toolchain_config)
    target = target_description(ndk, abi, api)
    install = install.expanduser().absolute()
    output = output.expanduser().absolute()
    if not install.is_dir() or install == output or install in output.parents or output in install.parents:
        raise ValueError("foreign_cc input and normalized output must be distinct installation trees")
    if output.exists() and any(output.iterdir()):
        raise ValueError("Bazel LIEF output tree must be empty before building")
    for name in ("lib/libLIEF.a", "include/LIEF/config.h", "include/LIEF/DEX/Parser.hpp",
                 "include/LIEF/DEX/instructions.hpp"):
        if not (install / name).is_file():
            raise ValueError(f"foreign_cc LIEF installation is missing {name}")
    shutil.copytree(install, output, symlinks=False, dirs_exist_ok=True)
    manifest = {
        "schema_version": 1, "name": "LIEF", "version": lock["version"],
        "commit": lock["commit"], "lock_sha256": sha256(lock_path),
        "target": target, "build_backend": "rules_foreign_cc/cmake",
        "include_directory": "include", "static_library": "lib/libLIEF.a",
        "static_library_sha256": sha256(output / "lib/libLIEF.a"),
        "headers_sha256": headers_sha256(output / "include"),
        "supported_dex_versions": lock["supported_dex_versions"],
        "source_archive_sha256": lock["source_archive"]["sha256"],
        "source_tree_sha256": lock["source_archive"]["source_tree_sha256"],
    }
    (output / "lief-build.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    verify_install(output, ndk=ndk, abi=abi, api=api, lock_path=lock_path)
    print(f"Finalized rules_foreign_cc LIEF {lock['version']} ({target['kind']}) at {output}")
    return manifest


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="command", required=True)
    prepare = subparsers.add_parser("prepare", help="Explicitly fetch and verify the pinned source")
    prepare.add_argument("--source-dir", required=True, type=Path)
    verify = subparsers.add_parser("verify", help="Verify an existing source tree without network access")
    verify.add_argument("--source-dir", required=True, type=Path)
    verify.add_argument("--source-manifest", type=Path)
    manifest = subparsers.add_parser("source-manifest", help="Verify archive bytes and write repository provenance")
    manifest.add_argument("--source-dir", required=True, type=Path)
    manifest.add_argument("--output", required=True, type=Path)
    installed = subparsers.add_parser("verify-install", help="Verify cached headers/library and target without building")
    installed.add_argument("--install-dir", required=True, type=Path)
    installed.add_argument("--ndk", type=Path)
    installed.add_argument("--abi", choices=("arm64-v8a", "x86_64"))
    installed.add_argument("--api", type=int, default=37)
    build = subparsers.add_parser("build", help="Build from verified local sources without downloading")
    build.add_argument("--source-dir", required=True, type=Path)
    build.add_argument("--source-manifest", type=Path)
    build.add_argument("--build-dir", required=True, type=Path)
    build.add_argument("--install-dir", required=True, type=Path)
    build.add_argument("--cmake", default="cmake", help="CMake 3.24+ executable")
    build.add_argument("--generator", default="Ninja" if shutil.which("ninja") else "Unix Makefiles")
    build.add_argument("--jobs", type=int, default=min(os.cpu_count() or 1, 4))
    build.add_argument("--ndk", type=Path, help="NDK root; omit for a native host build")
    build.add_argument("--abi", choices=("arm64-v8a", "x86_64"))
    build.add_argument("--api", type=int, default=37, help="Android native API, matching APK configuration")
    finalize = subparsers.add_parser("finalize-install", help="Copy/hash a completed foreign_cc installation")
    finalize.add_argument("--install-dir", required=True, type=Path)
    finalize.add_argument("--source-manifest", required=True, type=Path)
    finalize.add_argument("--output-dir", required=True, type=Path)
    finalize.add_argument("--toolchain-config", type=Path)
    for command in (prepare, verify, manifest, installed, build, finalize):
        command.add_argument("--lock-file", type=Path, default=LOCK_FILE)
    args = parser.parse_args()
    try:
        if args.command == "verify-install":
            verify_install(args.install_dir, ndk=args.ndk, abi=args.abi, api=args.api, lock_path=args.lock_file)
            print(f"Verified prepared LIEF installation at {args.install_dir.resolve()}")
            return 0
        if args.command == "finalize-install":
            finalize_install(args.install_dir, args.source_manifest, args.output_dir,
                             toolchain_config=args.toolchain_config, lock_path=args.lock_file)
            return 0
        source = args.source_dir.expanduser().resolve()
        if args.command == "prepare":
            prepare_source(source, load_lock(args.lock_file))
        elif args.command == "verify":
            verify_source(source, load_lock(args.lock_file), args.source_manifest)
            print(f"Verified pinned LIEF source at {source}")
        elif args.command == "source-manifest":
            write_source_manifest(source, args.output, load_lock(args.lock_file))
        else:
            build_lief(source, args.build_dir, args.install_dir, cmake=args.cmake,
                       ndk=args.ndk, abi=args.abi, api=args.api, jobs=args.jobs,
                       generator=args.generator, lock_path=args.lock_file,
                       source_manifest=args.source_manifest)
        return 0
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        print(f"build_lief: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
