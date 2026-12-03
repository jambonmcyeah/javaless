#!/usr/bin/env python3
"""Build explicit host-only ELF fixtures using the normal system compiler."""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import subprocess
import sys


def build(root: Path, output: Path, compiler: str) -> None:
    output.mkdir(parents=True, exist_ok=True)
    base = [compiler, "-std=c++2c", "-O2", "-Wall", "-Wextra", "-Werror", "-fPIC",
            "-fvisibility=hidden", "-fvisibility-inlines-hidden", "-shared",
            "-Wl,-z,relro,-z,now,-z,noexecstack,-z,max-page-size=16384"]
    fake = output / "libbinder_ndk.so"
    subprocess.run([*base, "-Wl,-soname,libbinder_ndk.so", "-Itests/ndk_stub",
                    "tests/ndk_stub/binder_library.cpp", "-o", str(fake)], cwd=root, check=True)
    subprocess.run([sys.executable, "tools/embed_native_link_stub.py", "--input", str(fake),
                    "--output", str(output / "embedded_binder_stub.cpp")], cwd=root, check=True)
    fixtures = {
        "application": [],
        "configuration": ["-DEXECAPP_FIXTURE_CONFIGURATION"],
        **{f"return{value}": [f"-DEXECAPP_FIXTURE_RETURN={value}"] for value in (37, 51, 77)},
    }
    for name, defines in fixtures.items():
        soname = f"libjavaless_fixture_{name}.so"
        subprocess.run([*base, "-nostdlib", "-fno-exceptions", "-fno-rtti",
                        "-fno-unwind-tables", "-fno-asynchronous-unwind-tables",
                        "-Isrc", "-Iinclude", *defines,
                        f"-Wl,-soname,{soname}", "-Wl,-z,defs", "-Wl,--no-as-needed",
                        "tests/native_parcel_fixture.cpp", str(fake), "-o", str(output / soname)],
                       cwd=root, check=True)
    subprocess.run([*base, "-nostdlib", "-fuse-ld=lld", "-fvisibility=default",
                    "-fno-exceptions", "-fno-rtti", "-fno-unwind-tables", "-fno-asynchronous-unwind-tables",
                    "-Iinclude", "-Wl,--hash-style=gnu", "-Wl,-soname,libjavaless_parcel_fixture.so",
                    f"-Wl,-z,common-page-size={os.sysconf('SC_PAGESIZE')}",
                    "tests/codec_module_fixture.cpp", "-o", str(output / "libjavaless_parcel_fixture.so")],
                   cwd=root, check=True)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--compiler", default=os.environ.get("CXX", "g++"))
    arguments = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    build(root, arguments.output.resolve(), arguments.compiler)


if __name__ == "__main__":
    main()
