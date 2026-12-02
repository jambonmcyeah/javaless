#!/usr/bin/env python3
"""Assemble and verify native APKs from Bazel-built ELF and AIDL artifacts.

All SDK executables arrive from AndroidSdkInfo, with their Bazel runfiles. This
tool never discovers a compiler, generates AIDL, or compiles application code.
The standalone build_apk.py driver shares the same ELF/runtime audit helpers.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import subprocess
import sys
import zipfile

from apk_common import add_zip_file, run, verify_elf, verify_runtime_engine


def read_json(path: Path) -> dict:
    value = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(value, dict):
        raise ValueError(f"Expected a JSON object: {path}")
    return value


def write_json(path: Path, value: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")


def sha256(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def recipe(path: Path) -> dict:
    value = read_json(path)
    if value.get("schema_version") != 1 or value.get("abi") not in ("arm64-v8a", "x86_64"):
        raise ValueError("Unsupported native APK recipe")
    if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]*(?:\.[A-Za-z][A-Za-z0-9_]*)+",
                        value.get("application_id", "")):
        raise ValueError("Invalid application ID")
    if sorted(value.get("native_libraries", {})) != ["libbootstrap.so", "libnative_app.so"]:
        raise ValueError("Native APKs must contain exactly the bootstrap DSO and replacement PIE")
    return value


def checked_entries(entries: dict[str, str]) -> list[tuple[str, Path]]:
    result = []
    for name, path in sorted(entries.items()):
        relative = PurePosixPath(name)
        if not name or relative.is_absolute() or ".." in relative.parts or "\\" in name:
            raise ValueError(f"Unsafe ZIP entry: {name!r}")
        if relative.as_posix() != name or name.endswith("/"):
            raise ValueError(f"Noncanonical ZIP entry: {name!r}")
        source = Path(path)
        if not source.is_file():
            raise ValueError(f"Missing declared packaging input: {source}")
        result.append((name, source))
    return result


def require_static_cpp_runtime(dependencies: list[str]) -> None:
    if "libc++_shared.so" in dependencies:
        raise ValueError("The two-file native APK requires a statically linked C++ runtime")


def audit(args: argparse.Namespace) -> None:
    plan = recipe(args.recipe)
    config = read_json(Path(plan["toolchain_config"]))
    if (config.get("schema_version") != 1 or config.get("platform_api") != 37 or
            config.get("native_api") != 37 or config.get("abi") != plan["abi"]):
        raise ValueError("Configured native toolchain does not match the API 37 APK target")
    if config.get("build_tools") != plan["build_tools_version"]:
        raise ValueError("Official SDK build tools differ from the configured SDK build tools")
    sdk_jar_hash = sha256(Path(plan["android_jar"]))
    if sdk_jar_hash != sha256(Path(plan["configured_android_jar"])):
        raise ValueError("Official SDK android.jar differs from the configured platform/helper headers")
    dependencies = {}
    for name, manifest_path in plan["dependencies"].items():
        dependency = read_json(Path(manifest_path))
        target = dependency.get("target", {})
        if target.get("abi") != plan["abi"] or target.get("api") != 37:
            raise ValueError(f"{name} provenance does not match the native APK target")
        dependencies[name + "_build"] = dependency
    libraries = {name: Path(path) for name, path in plan["native_libraries"].items()}
    checks = []
    for name, executable in (("libbootstrap.so", False), ("libnative_app.so", True)):
        check = verify_elf(libraries[name], executable, plan["abi"])
        check["file"] = name
        checks.append(check)
    env = dict(os.environ)
    runtime = verify_runtime_engine(libraries["libnative_app.so"], {"readelf": args.readelf}, env)
    runtime["checked_binary"] = "libnative_app.so"
    require_static_cpp_runtime(runtime["dynamic_dependencies"])
    bootstrap_dynamic = run([args.readelf, "--dynamic", "--wide", libraries["libbootstrap.so"]], env=env, capture=True)
    bootstrap_dependencies = re.findall(r"\(NEEDED\).*?\[([^\]]+)\]", bootstrap_dynamic)
    require_static_cpp_runtime(bootstrap_dependencies)
    write_json(args.output, {
        "native_elf_verification": checks,
        "runtime_engine": runtime,
        "bootstrap_dynamic_dependencies": bootstrap_dependencies,
        "sdk": {
            "provider": "rules_android.AndroidSdkInfo",
            "build_tools_version": plan["build_tools_version"],
            "android_jar_sha256": sdk_jar_hash,
            "configured_sdk_matches": True,
        },
        **dependencies,
    })


def assemble(args: argparse.Namespace) -> None:
    plan = recipe(args.recipe)
    # The successful audit is a declared predecessor of every deliverable APK.
    read_json(args.audit)
    additions = dict(plan["licenses"])
    for name, path in plan["native_libraries"].items():
        additions[f"lib/{plan['abi']}/{name}"] = path
    for name in plan["licenses"]:
        if not name.startswith("assets/licenses/"):
            raise ValueError("License inputs must remain under assets/licenses/")
    with zipfile.ZipFile(args.resources_apk) as source:
        source_names = source.namelist()
        if len(source_names) != len(set(source_names)):
            raise ValueError("Resource APK has duplicate entries")
        if any(name.endswith(".dex") or name.startswith("lib/") for name in source_names):
            raise ValueError("Resource APK unexpectedly contains application bytecode or native libraries")
        if set(source_names).intersection(additions):
            raise ValueError("Packaging inputs would overwrite a resource APK entry")
        args.output.parent.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(args.output, "w") as output:
            for entry in source.infolist():
                output.writestr(entry, source.read(entry))
            for name, path in checked_entries(additions):
                add_zip_file(output, path, name, executable=name.startswith("lib/"))


def sign(args: argparse.Namespace) -> None:
    config_path = args.config
    config = read_json(config_path)
    env = dict(os.environ)
    configured = config.get("signing")
    if configured:
        key = Path(configured["keystore"])
        if not key.is_absolute():
            key = config_path.parent / key
        store_env = configured.get("storepass_env", "ANDROID17_KEYSTORE_PASSWORD")
        key_env = configured.get("keypass_env", "ANDROID17_KEY_PASSWORD")
        if not env.get(store_env):
            raise ValueError(f"Set {store_env} for the configured keystore (value is never printed)")
        if not env.get(key_env):
            env[key_env] = env[store_env]
        options = ["--ks", key, "--ks-key-alias", configured["alias"],
                   "--ks-pass", "env:" + store_env, "--key-pass", "env:" + key_env]
        mode = "configured-keystore"
    else:
        # This is the same public development key used by android_binary. A
        # non-debuggable variant signed with it is still a development artifact.
        options = ["--ks", args.development_keystore, "--ks-key-alias", "androiddebugkey",
                   "--ks-pass", "pass:android", "--key-pass", "pass:android"]
        mode = "bazel-development-key"
    args.output.parent.mkdir(parents=True, exist_ok=True)
    run([args.apksigner, "sign", "--v4-signing-enabled", "false", *options,
         "--out", args.output, args.input], env=env)
    write_json(args.signing_report, {"mode": mode})


def verify_variant(path: Path, *, debuggable: bool, plan: dict, aapt2: Path,
                   zipalign: Path, apksigner: Path) -> dict:
    env = dict(os.environ)
    verification = run([apksigner, "verify", "--verbose", "--print-certs", path], env=env, capture=True)
    run([zipalign, "-c", "-P", "16", "4", path], env=env)
    with zipfile.ZipFile(path) as archive:
        entries = sorted(archive.namelist())
        if len(entries) != len(set(entries)):
            raise ValueError("Signed APK has duplicate entries")
        if any(name.endswith(".dex") for name in entries):
            raise ValueError("Unexpected DEX in native APK")
        expected = {f"lib/{plan['abi']}/{name}" for name in plan["native_libraries"]}
        if {name for name in entries if name.startswith("lib/")} != expected:
            raise ValueError("APK must contain exactly its bootstrap DSO and replacement PIE")
        for name, source in plan["native_libraries"].items():
            if hashlib.sha256(archive.read(f"lib/{plan['abi']}/{name}")).hexdigest() != sha256(Path(source)):
                raise ValueError("Packaged native library differs from its audited Bazel output")
        for name in plan["licenses"]:
            if name not in entries:
                raise ValueError(f"Missing license in packaged APK: {name}")
        for name in ("LIEF", "LLVM"):
            if f"assets/licenses/{name}.txt" not in entries:
                raise ValueError(f"Missing {name} license in packaged APK")
    dump = run([aapt2, "dump", "xmltree", "--file", "AndroidManifest.xml", path], env=env, capture=True)
    for attribute, expected in {"debuggable": debuggable, "hasCode": False,
                                "extractNativeLibs": True}.items():
        match = re.search(r"android:" + attribute + r"[^\n]*=\s*(0x[0-9a-fA-F]+|true|false)", dump)
        if not match:
            raise ValueError(f"Cannot verify android:{attribute} in compiled manifest")
        value = match.group(1).lower()
        actual = value == "true" or (value.startswith("0x") and int(value, 16) != 0)
        if actual != expected:
            raise ValueError(f"Compiled manifest has the wrong android:{attribute} flag")
    for attribute in ("minSdkVersion", "targetSdkVersion"):
        match = re.search(r"android:" + attribute + r"[^\n]*=\s*([0-9]+)", dump)
        if not match or int(match.group(1)) != 37:
            raise ValueError(f"Compiled manifest android:{attribute} must be 37")
    package = re.search(r'\bpackage(?:\([^\n]*?\))?="([^"]+)"', dump)
    if not package or package.group(1) != plan["application_id"]:
        raise ValueError("Compiled manifest has the wrong application ID")
    return {
        "variant": "debug" if debuggable else "release", "file": path.name,
        "sha256": sha256(path), "debuggable": debuggable,
        "min_sdk_version": 37, "target_sdk_version": 37,
        "manifest_has_code": False, "extract_native_libs": True,
        "has_dex": False, "has_wrap_sh": False,
        "startup": "NativeActivity-bootstrap-before-exec",
        "signature_verified": True, "zip_alignment_verified": True,
        "entries": entries, "signature_verification": verification,
    }


def verify(args: argparse.Namespace) -> None:
    plan = recipe(args.recipe)
    audit_result = read_json(args.audit)
    signing = [read_json(path)["mode"] for path in args.signing_reports]
    if len(signing) != 2 or signing[0] != signing[1]:
        raise ValueError("APK variants must use the same declared signing configuration")
    variants = [verify_variant(path, debuggable=debuggable, plan=plan,
                               aapt2=args.aapt2, zipalign=args.zipalign, apksigner=args.apksigner)
                for path, debuggable in ((args.debug_apk, True), (args.release_apk, False))]
    for variant, source, output in zip(variants, (args.debug_apk, args.release_apk),
                                       (args.debug_output, args.release_output), strict=True):
        output.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, output)
        variant["file"] = output.name
    for output, files, executable in (
        (args.generated_aidl, plan["generated_aidl"], False),
        (args.native_libraries, {f"{plan['abi']}/{name}": path
                                for name, path in plan["native_libraries"].items()}, True),
    ):
        output.parent.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(output, "w") as archive:
            for name, path in checked_entries(files):
                add_zip_file(archive, path, name, executable=executable)
    write_json(args.output, {
        "schema_version": 1, "application_id": plan["application_id"],
        "platform_api": 37, "native_api": 37, "abi": plan["abi"],
        "build_tools": plan["build_tools_version"],
        "compiler_scope": "libbootstrap.so-before-exec-only",
        "aidl_backend": "ndk", "aidl_generation": "declared-per-interface-bazel-actions",
        "generated_aidl_sources": sorted(name for name in plan["generated_aidl"] if name.endswith(".cpp")),
        "native_compilation": "rules_cc-with-rules_android_ndk-toolchain",
        "packaging": "native-only-actions-with-rules_android-sdk-toolchain",
        "signing_mode": signing[0],
        "reflection_start_seq_enabled": plan["reflection_start_seq"],
        "framework_transaction_mapping": {
            "release": "captured-from-platform-Stub-fields-before-exec",
            "debug": "captured-from-platform-Stub-fields-before-exec",
            "handoff": "sealed-memfd-read-only-mmap",
        },
        "wire_feature_flags": plan["wire_feature_flags"],
        "runtime_validation": "not-performed-by-build",
        "variants": variants,
        **audit_result,
    })


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    audit_parser = commands.add_parser("audit")
    audit_parser.add_argument("--recipe", required=True, type=Path)
    audit_parser.add_argument("--readelf", required=True, type=Path)
    audit_parser.add_argument("--output", required=True, type=Path)
    audit_parser.set_defaults(action=audit)
    assemble_parser = commands.add_parser("assemble")
    for name in ("recipe", "audit", "resources-apk", "output"):
        assemble_parser.add_argument("--" + name, required=True, type=Path)
    assemble_parser.set_defaults(action=assemble)
    sign_parser = commands.add_parser("sign")
    for name in ("config", "development-keystore", "input", "output", "signing-report", "apksigner"):
        sign_parser.add_argument("--" + name, required=True, type=Path)
    sign_parser.set_defaults(action=sign)
    verify_parser = commands.add_parser("verify")
    for name in ("recipe", "audit", "debug-apk", "release-apk", "debug-output", "release-output", "generated-aidl",
                 "native-libraries", "output", "aapt2", "zipalign", "apksigner"):
        verify_parser.add_argument("--" + name, required=True, type=Path)
    verify_parser.add_argument("--signing-reports", nargs=2, required=True, type=Path)
    verify_parser.set_defaults(action=verify)
    args = parser.parse_args()
    try:
        args.action(args)
        return 0
    except (ValueError, OSError, KeyError, json.JSONDecodeError, zipfile.BadZipFile,
            subprocess.CalledProcessError) as error:
        if isinstance(error, subprocess.CalledProcessError) and error.stdout:
            print(error.stdout, file=sys.stderr)
        print(f"package_native_apk: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
