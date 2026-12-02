#!/usr/bin/env python3
"""Optional JNI backend check against real host JVM and explicitly synthetic Android classes."""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--java-home", type=Path)
    parser.add_argument("--cxx", help="Clang C++23 compiler, default CXX or clang++")
    parser.add_argument("--require-jdk", action="store_true", help="fail instead of skip if the host JDK is absent")
    args = parser.parse_args()
    java_home = args.java_home or (Path(os.environ["JAVA_HOME"]) if os.environ.get("JAVA_HOME") else None)
    if java_home is None and (java := shutil.which("java")):
        java_home = Path(java).resolve().parent.parent
    compiler = shutil.which(args.cxx or os.environ.get("CXX", "clang++"))
    if (sys.platform != "linux" or not compiler or java_home is None or
            not (java_home / "include/jni.h").is_file() or
            not (java_home / "include/linux/jni_md.h").is_file() or
            not (java_home / "lib/server/libjvm.so").is_file() or
            not (java_home / "bin/javac").is_file()):
        print("JNI backend fixture requires Linux, a C++23 compiler and a full JDK" +
              (" (required)" if args.require_jdk else " (skipped)"))
        return 1 if args.require_jdk else 0
    java_home = java_home.absolute()
    backend = Path(__file__).absolute().parent
    root = backend.parents[2]
    with tempfile.TemporaryDirectory(prefix="javaless-jni-reference-") as directory:
        temporary = Path(directory)
        classes = temporary / "classes"
        classes.mkdir()
        subprocess.run([
            str(java_home / "bin/javac"), "-Xlint:all", "-Werror", "-d", str(classes),
            *map(str, sorted((backend / "fixtures").rglob("*.java"))),
        ], check=True, timeout=60)
        executable = temporary / "backend-jvm-test"
        server = java_home / "lib/server"
        subprocess.run([
            compiler, "-std=c++23", "-O1", "-g0", "-Wall", "-Wextra", "-Werror", "-pedantic", "-pthread",
            "-I", str(root / "include"), "-I", str(root),
            '-DJAVALESS_BACKEND_CONFIG="javaless/backend/jni/config.hpp"', "-I", str(java_home / "include"),
            "-I", str(java_home / "include/linux"),
            str(root / "src/platform/jni/context.cpp"), str(backend / "backend_jvm_test.cpp"),
            "-L", str(server), f"-Wl,-rpath,{server}", "-ljvm", "-o", str(executable),
        ], check=True, timeout=120)
        completed = subprocess.run([str(executable), str(classes)], text=True,
                                   capture_output=True, timeout=30)
        print(completed.stdout, end="")
        print(completed.stderr, end="", file=sys.stderr)
        if completed.returncode:
            return completed.returncode
        if "WARNING in native method" in completed.stdout + completed.stderr:
            print("The JVM JNI checker reported a warning", file=sys.stderr)
            return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
