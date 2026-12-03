#!/usr/bin/env python3
"""Exercise bootstrap JNI with a real host JVM; no Android SDK is required.

The ordinary host suite can skip this when a full JDK is absent. CI can pass
--require-jdk so missing JNI headers or libjvm are a setup failure, not a skip.
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import warnings
import zipfile


def make_archives(root: Path) -> None:
    with zipfile.ZipFile(root / "order.jar", "w", compression=zipfile.ZIP_DEFLATED) as archive:
        for name, fill in (
            ("classes10.dex", b"C"),
            ("nested/classes3.dex", b"N"),
            ("classes2.dex", b"B"),
            ("classes1.dex", b"X"),
            ("classes.dex", b"A"),
        ):
            archive.writestr(name, fill * 200_000)
    with warnings.catch_warnings():
        warnings.simplefilter("ignore", UserWarning)
        with zipfile.ZipFile(root / "duplicates.jar", "w", compression=zipfile.ZIP_DEFLATED) as archive:
            archive.writestr("classes.dex", b"A")
            archive.writestr("classes.dex", b"B")
    # Highly compressible data tests the uncompressed size bound before JNI
    # opens or allocates the large entry; no 64-MiB Python buffer is needed.
    with zipfile.ZipFile(root / "oversize.jar", "w", compression=zipfile.ZIP_DEFLATED) as archive:
        with archive.open("classes.dex", "w") as entry:
            for _ in range(64):
                entry.write(b"\0" * (1024 * 1024))
            entry.write(b"\0")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--java-home", type=Path, help="JDK root; defaults to JAVA_HOME or the resolved java command")
    parser.add_argument("--jni-include", type=Path, help="optional separate directory containing jni.h")
    parser.add_argument("--require-jdk", action="store_true")
    args = parser.parse_args()

    java_home = args.java_home
    if java_home is None and os.environ.get("JAVA_HOME"):
        java_home = Path(os.environ["JAVA_HOME"])
    if java_home is None and (java := shutil.which("java")):
        java_home = Path(java).resolve().parent.parent
    compiler = os.environ.get("CXX") or shutil.which("clang++-21") or shutil.which("clang++")
    include = args.jni_include or (java_home / "include" if java_home else None)
    server = java_home / "lib" / "server" if java_home else None
    if (
        sys.platform != "linux"
        or not compiler
        or include is None
        or not (include / "jni.h").is_file()
        or server is None
        or not (server / "libjvm.so").is_file()
    ):
        message = "Framework snapshot JNI: requires Linux, C++26 compiler, JDK JNI headers, and libjvm"
        print(message + (" (required)" if args.require_jdk else " (skipped)"))
        return 1 if args.require_jdk else 0

    project = Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory(prefix="execapp-snapshot-jvm-") as directory:
        temporary = Path(directory)
        make_archives(temporary)
        executable = temporary / "snapshot-jvm-test"
        command = [
            compiler, "-std=c++2c", "-Wall", "-Wextra", "-Werror", "-pedantic",
            "-I", str(project / "src/platform/android17"), "-I", str(include),
        ]
        if (include / "linux").is_dir():
            command += ["-I", str(include / "linux")]
        command += [
            str(project / "src/platform/android17/bootstrap/framework/framework_snapshot.cpp"),
            str(project / "tests/android17/framework/framework_snapshot_jvm_test.cpp"),
            "-L", str(server), f"-Wl,-rpath,{server}", "-ljvm", "-o", str(executable),
        ]
        subprocess.run(command, check=True, timeout=120)
        result = subprocess.run(
            [str(executable), str(temporary)], text=True, capture_output=True, timeout=30,
        )
        print(result.stdout, end="")
        print(result.stderr, end="", file=sys.stderr)
        if result.returncode:
            return result.returncode
        # -Xcheck:jni warnings do not necessarily make the VM exit nonzero.
        if "WARNING in native method" in result.stdout + result.stderr:
            print("JNI checker reported a warning", file=sys.stderr)
            return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
