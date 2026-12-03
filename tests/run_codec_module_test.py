#!/usr/bin/env python3
"""Build and exercise the runtime codec loader without LLVM or Android libraries.

The DSO fixtures use the versioned C bridge. The test validates malformed ELF
rejection, exact schema/name binding and a real inherited-memfd exec handoff.
This host check does not establish Android linker or Binder compatibility.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import subprocess
import sys

ROOT = Path(__file__).absolute().parents[1]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default=os.environ.get("CXX", "clang++"))
    parser.add_argument("--cxxflag", action="append", default=[])
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--artifact", type=Path, help="also validate a real encoded compiler artifact")
    arguments = parser.parse_args()
    if platform.machine() != "x86_64":
        parser.error("the executable host fixture currently requires x86_64")
    output = arguments.output.absolute()
    output.mkdir(parents=True, exist_ok=True)
    base = [arguments.compiler, *arguments.cxxflag, "-std=c++2c", "-O1", "-Wall", "-Wextra",
            "-Werror", "-pedantic-errors", "-Iinclude", "-Isrc"]
    fixture_flags = ["-fPIC", "-shared", "-nostdlib", "-fuse-ld=lld", "-fno-exceptions", "-fno-rtti",
                     "-fno-unwind-tables", "-fno-asynchronous-unwind-tables",
                     "-Wl,--hash-style=gnu,-z,now,-z,relro,-z,noexecstack,-z,max-page-size=16384",
                     f"-Wl,-z,common-page-size={os.sysconf('SC_PAGESIZE')}",
                     "-Wl,-soname,libjavaless_parcel_fixture.so"]
    commands = []
    fixtures = []
    for name, definitions in (("fixture", []), ("constructor", ["-DJAVALESS_TEST_CODEC_CONSTRUCTOR"])):
        path = output / f"{name}.so"
        command = [*base, *fixture_flags, *definitions, "tests/codec_module_fixture.cpp", "-o", str(path)]
        subprocess.run(command, cwd=ROOT, check=True, timeout=60)
        commands.append(command)
        fixtures.append(path)
    probe = output / "codec_module_test"
    command = [*base, "src/backend/android17/os/parcel/codec_module.cpp",
               "src/backend/android17/os/parcel/codec_elf.cpp", "tests/codec_module_test.cpp", "-ldl",
               "-Wl,--export-dynamic-symbol=javaless_codec_v1_read_i32", "-o", str(probe)]
    subprocess.run(command, cwd=ROOT, check=True, timeout=60)
    commands.append(command)
    runs = [[str(probe), *map(str, fixtures)]]
    if arguments.artifact:
        runs.append([str(probe), "--validate-artifact", str(arguments.artifact.absolute())])
    results = []
    for command in runs:
        result = subprocess.run(command, text=True, capture_output=True, timeout=60)
        print(result.stdout, end="", flush=True)
        print(result.stderr, end="", file=sys.stderr, flush=True)
        results.append({"command": command, "exit_code": result.returncode,
                        "stdout": result.stdout, "stderr": result.stderr})
    report = {
        "scope": "host runtime ELF validation and sealed-descriptor exec handoff",
        "compiler": subprocess.check_output([arguments.compiler, "--version"], text=True),
        "commands": commands,
        "fixtures": [{"path": str(path), "sha256": hashlib.sha256(path.read_bytes()).hexdigest()}
                     for path in fixtures],
        "results": results,
    }
    (output / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    return 0 if all(result["exit_code"] == 0 for result in results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
