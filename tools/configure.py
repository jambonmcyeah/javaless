#!/usr/bin/env python3
"""Select local Android tools without downloading or mutating an SDK install."""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import platform
import re
import shlex
import shutil
import sys


def require_file(path: Path, description: str) -> Path:
    if not path.is_file():
        raise ValueError(f"Missing {description}: {path}")
    return path


def host_tag() -> str:
    system = platform.system()
    if system == "Linux":
        return "linux-x86_64"
    if system == "Darwin":
        return "darwin-x86_64"
    raise ValueError("This build driver currently supports Linux and macOS hosts.")


def version_key(value: str) -> tuple[int, ...]:
    return tuple(int(number) for number in re.findall(r"\d+", value))


def select_build_tools(sdk: Path, requested: str | None) -> str:
    if requested:
        return requested
    root = sdk / "build-tools"
    candidates = [p.name for p in root.iterdir() if p.is_dir()] if root.is_dir() else []
    candidates = [name for name in candidates if re.match(r"(?:android-)?37\.", name)]
    if not candidates:
        raise ValueError("Install Android SDK Build-Tools 37.x or pass --build-tools explicitly.")
    return max(candidates, key=version_key)


def find_aidl_headers(sdk_platform: Path, ndk: Path, tag: str,
                      explicit: str | None) -> Path:
    candidates = [Path(explicit).expanduser().resolve()] if explicit else [
        sdk_platform / "optional" / "libbinder_ndk_cpp",
        sdk_platform / "optional" / "libbinder_ndk_cpp" / "include",
        ndk / "toolchains" / "llvm" / "prebuilt" / tag / "sysroot" / "usr" / "include",
    ]
    for candidate in candidates:
        if (candidate / "android" / "binder_interface_utils.h").is_file():
            return candidate
    locations = "\n  ".join(str(p) for p in candidates)
    raise ValueError("Cannot find the AIDL NDK C++ helper headers (android/binder_interface_utils.h). "
                     "Install the SDK platform's optional headers or pass --aidl-cpp-headers. "
                     f"Checked:\n  {locations}")


def configure(args: argparse.Namespace) -> dict:
    sdk = Path(args.sdk).expanduser().resolve()
    ndk = Path(args.ndk).expanduser().resolve()
    tag = args.host_tag or host_tag()
    build_tools = select_build_tools(sdk, args.build_tools)
    if build_tools != "37.0.0":
        raise ValueError("The official Bazel SDK toolchain is pinned to Build-Tools 37.0.0.")
    tools_root = sdk / "build-tools" / build_tools
    for name in ("aidl", "aapt2", "zipalign", "apksigner"):
        require_file(tools_root / name, name)
    platform_directory = args.platform_directory
    if not platform_directory:
        platform_directory = next((name for name in (f"android-{args.platform_api}",
                                                     f"android-{args.platform_api}.0")
                                   if (sdk / "platforms" / name / "android.jar").is_file()),
                                  f"android-{args.platform_api}")
    sdk_platform = sdk / "platforms" / platform_directory
    require_file(sdk_platform / "android.jar", "SDK android.jar")
    llvm = ndk / "toolchains" / "llvm" / "prebuilt" / tag
    require_file(llvm / "bin" / "clang++", "NDK clang++")
    require_file(llvm / "sysroot" / "usr" / "include" / "android" / "binder_ibinder.h", "NDK Binder headers")
    # Clang otherwise accepts unknown API levels and can silently use an older
    # sysroot. Require the exact native API libraries used by this experiment.
    target = {"arm64-v8a": "aarch64-linux-android", "x86_64": "x86_64-linux-android"}[args.abi]
    native_libs = llvm / "sysroot" / "usr" / "lib" / target / str(args.native_api)
    require_file(native_libs / "libbinder_ndk.so", f"NDK API {args.native_api} Binder stub library")
    helpers = find_aidl_headers(sdk_platform, ndk, tag, args.aidl_cpp_headers)

    java_home = args.java_home or os.environ.get("JAVA_HOME")
    if java_home:
        java_home = str(Path(java_home).expanduser().resolve())
        require_file(Path(java_home) / "bin" / "java", "Java runtime")
        require_file(Path(java_home) / "bin" / "keytool", "Java keytool")
    elif not shutil.which("java") or not shutil.which("keytool"):
        raise ValueError("A JDK with java and keytool is required; pass --java-home.")

    config = {
        "schema_version": 1,
        "sdk_root": str(sdk),
        "ndk_root": str(ndk),
        "host_tag": tag,
        "build_tools": build_tools,
        "platform_api": args.platform_api,
        "platform_directory": platform_directory,
        "native_api": args.native_api,
        "abi": args.abi,
        "aidl_cpp_headers": str(helpers),
    }
    if java_home:
        config["java_home"] = java_home
    # Bazel supplies these dependency trees through explicit build edges. These
    # overrides are only for invoking build_apk.py directly outside Bazel.
    for kind in ("lief", "llvm"):
        prefix = getattr(args, kind + "_prefix", None)
        if prefix:
            config[kind + "_prefix"] = str(Path(prefix).expanduser().resolve())
    if args.keystore:
        keystore = require_file(Path(args.keystore).expanduser().resolve(), "signing keystore")
        config["signing"] = {
            "keystore": str(keystore),
            "alias": args.key_alias,
            "storepass_env": "ANDROID17_KEYSTORE_PASSWORD",
            "keypass_env": "ANDROID17_KEY_PASSWORD",
        }
    return config


def write_bazel_configuration(project: Path, config: dict, configuration_path: Path) -> None:
    """Make official SDK/NDK selection agree with the verified CMake inputs."""
    ndk_link = project / "android-ndk"
    if ndk_link.is_symlink():
        ndk_link.unlink()
    elif ndk_link.exists():
        raise ValueError(f"Refusing to replace non-symlink NDK path: {ndk_link}")
    ndk_link.symlink_to(config["ndk_root"], target_is_directory=True)
    lines = ["# Generated by tools/configure.py; local paths, never committed."]
    for name in ("android_arm64", "android_x86_64"):
        lines.append("build:" + name + " --@androidsdk//:api_level=" + config["platform_directory"].removeprefix("android-"))
        lines.append("build:" + name + " " + shlex.quote("--repo_env=ANDROID_HOME=" + config["sdk_root"]))
        lines.append("build:" + name + " " + shlex.quote("--repo_env=ANDROID17_TOOLCHAIN_CONFIG=" + str(configuration_path.resolve())))
        if config.get("java_home"):
            lines.append("build:" + name + " " + shlex.quote("--repo_env=JAVA_HOME=" + config["java_home"]))
    (project / "android-toolchain.bazelrc").write_text("\n".join(lines) + "\n", encoding="utf-8")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk", required=True, help="Android SDK root with platform android-37")
    parser.add_argument("--ndk", required=True, help="NDK root with API 37 native stub libraries")
    parser.add_argument("--lief-prefix", help="Optional installed dependency override for the direct Python driver")
    parser.add_argument("--llvm-prefix", help="Optional installed dependency override for the direct Python driver")
    parser.add_argument("--build-tools", help="Exact SDK Build-Tools version (defaults to newest installed 37.x)")
    parser.add_argument("--platform-api", type=int, default=37)
    parser.add_argument("--platform-directory", help="SDK platform directory name; detects android-37 or android-37.0")
    parser.add_argument("--native-api", type=int, default=37)
    parser.add_argument("--abi", choices=("arm64-v8a", "x86_64"), default="arm64-v8a",
                        help="Native target; use x86_64 for an x86_64 emulator")
    parser.add_argument("--host-tag", help="NDK prebuilt host directory name")
    parser.add_argument("--java-home", help="JDK root; otherwise use JAVA_HOME or PATH")
    parser.add_argument("--aidl-cpp-headers", help="Directory containing android/binder_interface_utils.h")
    parser.add_argument("--keystore", help="Optional persistent signing key; Bazel otherwise uses its public development key")
    parser.add_argument("--key-alias", default="androiddebugkey")
    parser.add_argument("--output", type=Path,
                        default=Path(__file__).resolve().parents[1] / "android-toolchain.json")
    parser.add_argument("--check-only", action="store_true", help="Validate paths without writing configuration")
    args = parser.parse_args()
    try:
        if args.platform_api != 37:
            raise ValueError("The wire protocol is pinned to Android 17; --platform-api must be 37.")
        if args.native_api != 37:
            raise ValueError("The Android 17 NDK toolchain is fixed to API 37; --native-api must be 37.")
        config = configure(args)
        if not args.check_only:
            args.output.parent.mkdir(parents=True, exist_ok=True)
            args.output.write_text(json.dumps(config, indent=2) + "\n", encoding="utf-8")
            write_bazel_configuration(Path(__file__).resolve().parents[1], config, args.output)
            print(f"Wrote {args.output.resolve()}")
        print(f"Selected SDK {config['platform_api']}, Build-Tools {config['build_tools']}, "
              f"native API {config['native_api']}, ABI {config['abi']}, host {config['host_tag']}")
        selected = "android_arm64" if config["abi"] == "arm64-v8a" else "android_x86_64"
        print(f"Next: bazel build --config={selected} //:apks")
        return 0
    except (ValueError, OSError) as error:
        print(f"configure: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
