#!/usr/bin/env python3
"""Generate AIDL NDK code, cross-compile ELF files, and build two DEX-free APKs.

Invoked by //:apks. It can also run directly with the same explicit output paths.
All subprocesses receive argv lists; paths and signing passwords are never shell
interpolated. SDK/NDK installations are read-only inputs.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile


def run(argv: list[str | Path], *, env: dict[str, str], capture: bool = False) -> str:
    command = [str(arg) for arg in argv]
    print("+ " + shlex.join(command), flush=True)
    result = subprocess.run(command, env=env, text=True, check=True,
                            stdout=subprocess.PIPE if capture else None,
                            stderr=subprocess.STDOUT if capture else None)
    if capture and result.stdout:
        print(result.stdout, end="" if result.stdout.endswith("\n") else "\n", flush=True)
    return result.stdout or ""


def resolve_config_path(config_path: Path, value: str) -> Path:
    path = Path(value).expanduser()
    return path if path.is_absolute() else config_path.parent / path


def load_toolchain(path: Path) -> tuple[dict, dict[str, Path], dict[str, str]]:
    config = json.loads(path.read_text(encoding="utf-8"))
    if config.get("schema_version") != 1 or config.get("platform_api") != 37:
        raise ValueError("Expected tools/configure.py configuration for platform API 37")
    sdk = resolve_config_path(path, config["sdk_root"])
    ndk = resolve_config_path(path, config["ndk_root"])
    llvm = ndk / "toolchains" / "llvm" / "prebuilt" / config["host_tag"]
    build_tools = sdk / "build-tools" / config["build_tools"]
    paths = {name: build_tools / name for name in ("aidl", "aapt2", "zipalign", "apksigner")}
    paths.update({
        "sdk": sdk,
        "ndk": ndk,
        "clang++": llvm / "bin" / "clang++",
        "readelf": llvm / "bin" / "llvm-readelf",
        "sysroot": llvm / "sysroot",
        "android.jar": sdk / "platforms" / config.get("platform_directory", "android-37") / "android.jar",
        "aidl_cpp_headers": resolve_config_path(path, config["aidl_cpp_headers"]),
    })
    env = dict(os.environ)
    if config.get("java_home"):
        java_home = resolve_config_path(path, config["java_home"])
        env["JAVA_HOME"] = str(java_home.resolve())
        env["PATH"] = str(java_home / "bin") + os.pathsep + env.get("PATH", "")
        paths["keytool"] = java_home / "bin" / "keytool"
    else:
        keytool = shutil.which("keytool", path=env.get("PATH"))
        if not keytool:
            raise ValueError("keytool missing; select a JDK with tools/configure.py --java-home")
        paths["keytool"] = Path(keytool)
    for name in ("aidl", "aapt2", "zipalign", "apksigner", "clang++", "android.jar", "keytool"):
        if not paths[name].is_file():
            raise ValueError(f"Missing tool input {name}: {paths[name]}")
    return config, paths, env


def add_zip_file(archive: zipfile.ZipFile, path: Path, name: str, executable: bool = False) -> None:
    info = zipfile.ZipInfo(name, date_time=(2026, 1, 1, 0, 0, 0))
    info.create_system = 3
    info.external_attr = ((0o100755 if executable else 0o100644) << 16)
    info.compress_type = zipfile.ZIP_DEFLATED
    archive.writestr(info, path.read_bytes())


def zip_tree(root: Path, output: Path) -> None:
    with zipfile.ZipFile(output, "w") as archive:
        for path in sorted(root.rglob("*")):
            if path.is_file():
                add_zip_file(archive, path, path.relative_to(root).as_posix(),
                             executable=bool(path.stat().st_mode & 0o111))


def verify_elf(path: Path, executable: bool, abi: str = "arm64-v8a") -> dict:
    """Check the built bytes, including every PT_LOAD's 16 KiB alignment."""
    data = path.read_bytes()
    if len(data) < 64 or data[:6] != b"\x7fELF\x02\x01":
        raise ValueError(f"Expected a little-endian ELF64 file: {path}")
    fields = struct.unpack_from("<16sHHIQQQIHHHHHH", data)
    elf_type, machine, phoff, phsize, phcount = fields[1], fields[2], fields[5], fields[9], fields[10]
    expected_machine, machine_name = {"arm64-v8a": (183, "AArch64"), "x86_64": (62, "x86-64")}[abi]
    if elf_type != 3 or machine != expected_machine:
        raise ValueError(f"Expected a {machine_name} ET_DYN image: {path}")
    if phsize != 56 or phoff + phsize * phcount > len(data):
        raise ValueError(f"Invalid ELF program header table: {path}")
    interpreter = None
    load_alignments = []
    for index in range(phcount):
        kind, _, offset, _, _, size, _, alignment = struct.unpack_from("<IIQQQQQQ", data, phoff + index * phsize)
        if kind == 1:
            if alignment < 16384 or alignment & (alignment - 1):
                raise ValueError(f"ELF PT_LOAD is not aligned for 16 KiB pages: {path}")
            load_alignments.append(alignment)
        if kind == 3:
            if offset + size > len(data):
                raise ValueError(f"Invalid ELF interpreter segment: {path}")
            interpreter = data[offset:offset + size].rstrip(b"\0").decode("ascii")
    if not load_alignments or bool(interpreter) != executable:
        raise ValueError(f"Unexpected executable/DSO ELF program headers: {path}")
    if executable and interpreter != "/system/bin/linker64":
        raise ValueError(f"Unexpected Android executable interpreter: {interpreter}")
    return {
        "file": path.name, "elf_class": "ELF64", "machine": machine_name, "type": "ET_DYN",
        "interpreter": interpreter, "load_segment_alignments": load_alignments,
        "sha256": hashlib.sha256(data).hexdigest(),
    }


def generate_aidl(project: Path, stage: Path, tools: dict, env: dict) -> tuple[Path, list[Path]]:
    generated = stage / "generated-aidl"
    headers = generated / "include"
    sources = generated / "src"
    headers.mkdir(parents=True)
    sources.mkdir(parents=True)
    aidl_files = sorted((project / "protocol").rglob("*.aidl"))
    if not aidl_files:
        raise ValueError("No protocol/*.aidl inputs found")
    for aidl_file in aidl_files:
        run([tools["aidl"], "--lang=ndk", "-I" + str(project / "protocol"),
             "-h", headers, "-o", sources, aidl_file], env=env)
    cpp_files = sorted(sources.rglob("*.cpp"))
    if not cpp_files or not list(headers.rglob("*.h")):
        raise ValueError("SDK AIDL did not produce C++ implementation files and headers")
    return generated, cpp_files


def compile_native(project: Path, stage: Path, config: dict, tools: dict, env: dict,
                   generated: Path, aidl_sources: list[Path], toolkit_frame_rate_fields: int,
                   client_surfaces: int, intent_creator_token_field: int) -> tuple[Path, Path]:
    abi = config.get("abi", "arm64-v8a")
    target = {"arm64-v8a": "aarch64-linux-android", "x86_64": "x86_64-linux-android"}[abi]
    output = stage / "native-libraries" / abi
    output.mkdir(parents=True)
    common_sources = sorted((project / "src" / "common").rglob("*.cpp"))
    runtime_sources = sorted((project / "src" / "runtime").rglob("*.cpp"))
    bootstrap = project / "src" / "bootstrap" / "bootstrap.cpp"
    if not bootstrap.is_file() or not runtime_sources:
        raise ValueError("Expected src/bootstrap/bootstrap.cpp and src/runtime/*.cpp")
    flags = [
        tools["clang++"],
        f"--target={target}{config['native_api']}",
        "--sysroot=" + str(tools["sysroot"]),
        "-std=c++17", "-O1", "-g", "-fno-omit-frame-pointer",
        "-Wall", "-Wextra", "-Werror=return-type",
        f"-DEXECAPP_TOOLKIT_FRAME_RATE_FIELDS={toolkit_frame_rate_fields}",
        f"-DEXECAPP_USE_CLIENT_SURFACE={client_surfaces}",
        f"-DEXECAPP_INTENT_CREATOR_TOKEN_FIELD={intent_creator_token_field}",
        "-static-libstdc++", "-Wl,--no-undefined", "-Wl,--build-id=sha1",
        "-Wl,-z,max-page-size=16384",
        "-I" + str(project / "src"),
        "-I" + str(project / "protocol"),
        "-I" + str(generated / "include"),
        "-I" + str(tools["aidl_cpp_headers"]),
    ]
    bootstrap_output = output / "libbootstrap.so"
    native_output = output / "libnative_app.so"
    run(flags + ["-fPIC", "-shared", bootstrap] + common_sources +
        ["-o", bootstrap_output, "-landroid", "-llog", "-ldl"], env=env)
    run(flags + ["-fPIE", "-pie"] + common_sources + runtime_sources + aidl_sources +
        ["-o", native_output, "-lbinder_ndk", "-landroid", "-llog", "-ldl"], env=env)
    # Both have ELF type DYN, but only the executable should have an interpreter.
    if tools["readelf"].is_file():
        executable_info = run([tools["readelf"], "-l", native_output], env=env, capture=True)
        if "INTERP" not in executable_info:
            raise ValueError("libnative_app.so was not linked as a dynamic PIE executable")
        bootstrap_info = run([tools["readelf"], "-l", bootstrap_output], env=env, capture=True)
        if "INTERP" in bootstrap_info:
            raise ValueError("libbootstrap.so must be a loadable DSO, not an executable")
    return bootstrap_output, native_output


def signing_options(config_path: Path, config: dict, tools: dict, env: dict,
                    stage: Path) -> tuple[list[str | Path], str]:
    signing = config.get("signing")
    if signing:
        key_path = resolve_config_path(config_path, signing["keystore"])
        store_env = signing.get("storepass_env", "ANDROID17_KEYSTORE_PASSWORD")
        key_env = signing.get("keypass_env", "ANDROID17_KEY_PASSWORD")
        if not env.get(store_env):
            raise ValueError(f"Set {store_env} for the configured keystore (value is never printed).")
        if not env.get(key_env):
            env[key_env] = env[store_env]
        return ["--ks", key_path, "--ks-key-alias", signing["alias"],
                "--ks-pass", "env:" + store_env, "--key-pass", "env:" + key_env], "configured-keystore"

    key_path = stage / "temporary-development.keystore"
    env["ANDROID17_TEMP_SIGN_PASSWORD"] = "android"
    run([tools["keytool"], "-genkeypair", "-noprompt", "-keystore", key_path,
         "-storepass:env", "ANDROID17_TEMP_SIGN_PASSWORD",
         "-keypass:env", "ANDROID17_TEMP_SIGN_PASSWORD",
         "-alias", "androiddebugkey", "-keyalg", "RSA", "-keysize", "2048",
         "-validity", "10000", "-dname", "CN=Android 17 Exec POC Development,O=Local,C=US"], env=env)
    return ["--ks", key_path, "--ks-key-alias", "androiddebugkey",
            "--ks-pass", "env:ANDROID17_TEMP_SIGN_PASSWORD",
            "--key-pass", "env:ANDROID17_TEMP_SIGN_PASSWORD"], "temporary-development-key"


def package_apk(project: Path, stage: Path, tools: dict, env: dict,
                native_libraries: tuple[Path, Path], signing: list, output: Path,
                application_id: str, debuggable: bool, reflection_start_seq: bool,
                abi: str = "arm64-v8a") -> dict:
    variant = "debug" if debuggable else "release"
    work = stage / variant
    work.mkdir()
    template = project / "apk" / "AndroidManifest.xml.in"
    manifest_text = template.read_text(encoding="utf-8")
    for name, value in {
        "APPLICATION_ID": application_id,
        "DEBUGGABLE": str(debuggable).lower(),
        "REFLECTION_START_SEQ": str(reflection_start_seq).lower(),
    }.items():
        manifest_text = manifest_text.replace("@" + name + "@", value)
    if re.search(r"@[A-Z][A-Z_]*@", manifest_text):
        raise ValueError("Unsubstituted manifest template variable")
    manifest = work / "AndroidManifest.xml"
    manifest.write_text(manifest_text, encoding="utf-8")
    unsigned = work / "unsigned.apk"
    aligned = work / "aligned.apk"
    run([tools["aapt2"], "link", "--manifest", manifest, "-I", tools["android.jar"],
         "--min-sdk-version", "37", "--target-sdk-version", "37",
         "--version-code", "1", "--version-name", "0.1", "-o", unsigned], env=env)
    with zipfile.ZipFile(unsigned, "a") as archive:
        for library in native_libraries:
            add_zip_file(archive, library, "lib/" + abi + "/" + library.name, executable=True)
        if debuggable:
            add_zip_file(archive, project / "apk" / "wrap.sh", "lib/" + abi + "/wrap.sh", executable=True)
    run([tools["zipalign"], "-f", "-P", "16", "4", unsigned, aligned], env=env)
    run([tools["apksigner"], "sign", "--v4-signing-enabled", "false"] + signing +
        ["--out", output, aligned], env=env)
    verification = run([tools["apksigner"], "verify", "--verbose", "--print-certs", output],
                       env=env, capture=True)
    run([tools["zipalign"], "-c", "-P", "16", "4", output], env=env)
    with zipfile.ZipFile(output) as archive:
        entries = sorted(archive.namelist())
    if any(name.endswith(".dex") for name in entries):
        raise ValueError(f"Unexpected DEX in {variant} APK")
    has_wrap = "lib/" + abi + "/wrap.sh" in entries
    if has_wrap != debuggable:
        raise ValueError("wrap.sh must be present only in the debug variant")
    # Verify the compiled, installed manifest rather than only its XML template.
    manifest_dump = run([tools["aapt2"], "dump", "xmltree", "--file", "AndroidManifest.xml", output],
                        env=env, capture=True)
    for attribute, expected in {"debuggable": debuggable, "hasCode": False,
                                "extractNativeLibs": True}.items():
        match = re.search(r"android:" + attribute + r"[^\n]*=\s*(0x[0-9a-fA-F]+|true|false)", manifest_dump)
        if not match:
            raise ValueError(f"Cannot verify android:{attribute} in compiled manifest")
        value = match.group(1).lower()
        actual = value == "true" or (value.startswith("0x") and int(value, 16) != 0)
        if actual != expected:
            raise ValueError(f"Compiled manifest has the wrong android:{attribute} flag")
    for attribute in ("minSdkVersion", "targetSdkVersion"):
        match = re.search(r"android:" + attribute + r"[^\n]*=\s*([0-9]+)", manifest_dump)
        if not match or int(match.group(1)) != 37:
            raise ValueError(f"Compiled manifest android:{attribute} must be 37")
    return {
        "variant": variant,
        "file": output.name,
        "sha256": hashlib.sha256(output.read_bytes()).hexdigest(),
        "debuggable": debuggable,
        "min_sdk_version": 37,
        "target_sdk_version": 37,
        "manifest_has_code": False,
        "extract_native_libs": True,
        "has_dex": False,
        "has_wrap_sh": has_wrap,
        "signature_verified": True,
        "zip_alignment_verified": True,
        "entries": entries,
        "signature_verification": verification,
    }


def build(args: argparse.Namespace) -> None:
    project = args.project_root.resolve()
    config_path = args.toolchain_config.resolve()
    config, tools, env = load_toolchain(config_path)
    abi = config.get("abi", "arm64-v8a")
    if abi not in ("arm64-v8a", "x86_64"):
        raise ValueError(f"Unsupported native ABI: {abi}")
    outputs = [args.debug_apk, args.release_apk, args.build_report, args.generated_aidl, args.native_libraries]
    for output in outputs:
        output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".android17-build-", dir=args.build_report.parent) as temporary:
        stage = Path(temporary).resolve()
        tool_temporary = stage / "tmp"
        tool_temporary.mkdir()
        env["TMPDIR"] = str(tool_temporary)
        generated, aidl_sources = generate_aidl(project, stage, tools, env)
        native_libraries = compile_native(project, stage, config, tools, env, generated, aidl_sources,
                                          args.toolkit_frame_rate_fields, args.client_surfaces,
                                          args.intent_creator_token_field)
        elf_checks = [verify_elf(native_libraries[0], False, abi), verify_elf(native_libraries[1], True, abi)]
        signing, signing_mode = signing_options(config_path, config, tools, env, stage)
        variants = []
        for debuggable, output in ((True, args.debug_apk), (False, args.release_apk)):
            variants.append(package_apk(project, stage, tools, env, native_libraries, signing,
                                        output.resolve(), args.application_id, debuggable,
                                        args.reflection_start_seq, abi))
        zip_tree(generated, args.generated_aidl)
        zip_tree(stage / "native-libraries", args.native_libraries)
        report = {
            "schema_version": 1,
            "application_id": args.application_id,
            "platform_api": config["platform_api"],
            "native_api": config["native_api"],
            "abi": abi,
            "native_elf_verification": elf_checks,
            "build_tools": config["build_tools"],
            "aidl_backend": "ndk",
            "generated_aidl_sources": [path.relative_to(generated).as_posix() for path in aidl_sources],
            "signing_mode": signing_mode,
            "reflection_start_seq_enabled": args.reflection_start_seq,
            "framework_transaction_mapping": {
                "release": "captured-from-platform-Stub-fields-before-exec",
                "debug": "pinned-AOSP-wrapper-profile",
                "handoff": "version-2-sealed-memfd-read-only-mmap",
            },
            "wire_feature_flags": {
                "toolkit_frame_rate_fields": bool(args.toolkit_frame_rate_fields),
                "use_client_surface": bool(args.client_surfaces),
                "intent_creator_token_field": bool(args.intent_creator_token_field),
            },
            "runtime_validation": "not-performed-by-build",
            "variants": variants,
        }
        args.build_report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        if args.keep_stage:
            shutil.copytree(stage, args.keep_stage, dirs_exist_ok=True)
        print(f"Built and verified APK containers; device launch is a separate test. Report: {args.build_report}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--project-root", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--toolchain-config", type=Path, required=True)
    parser.add_argument("--application-id", default="dev.execapp")
    parser.add_argument("--debug-apk", type=Path, required=True)
    parser.add_argument("--release-apk", type=Path, required=True)
    parser.add_argument("--build-report", type=Path, required=True)
    parser.add_argument("--generated-aidl", type=Path, required=True)
    parser.add_argument("--native-libraries", type=Path, required=True)
    parser.add_argument("--reflection-start-seq", action="store_true")
    parser.add_argument("--toolkit-frame-rate-fields", type=int, choices=(0, 1), default=1,
                        help="Pinned LayoutParams feature-flag wire variant (default 1)")
    parser.add_argument("--client-surfaces", type=int, choices=(0, 1), default=1,
                        help="Use Android 17 client-owned SurfaceControl and relayout2 (default 1)")
    parser.add_argument("--intent-creator-token-field", type=int, choices=(0, 1), default=1,
                        help="Pinned prevent_intent_redirect Intent wire field for native restart (default 1)")
    parser.add_argument("--keep-stage", type=Path, help="Copy intermediate files here for local debugging")
    args = parser.parse_args()
    try:
        if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]*(?:\.[A-Za-z][A-Za-z0-9_]*)+", args.application_id):
            raise ValueError("Invalid application ID")
        build(args)
        return 0
    except (ValueError, OSError, KeyError, json.JSONDecodeError, subprocess.CalledProcessError) as error:
        if isinstance(error, subprocess.CalledProcessError) and error.stdout:
            print(error.stdout, file=sys.stderr)
        print(f"build_apk: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
