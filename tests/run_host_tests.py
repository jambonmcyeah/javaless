#!/usr/bin/env python3
"""Run the portable handoff/input tests and independently verify protocol locks."""

from __future__ import annotations

import os
from pathlib import Path
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).absolute().parents[1]


def run(*args: str | Path) -> None:
    command = [str(arg) for arg in args]
    print("+ " + " ".join(command), flush=True)
    subprocess.run(command, cwd=ROOT, check=True)


def main() -> int:
    compiler = os.environ.get("CXX") or shutil.which("g++") or shutil.which("clang++")
    if not compiler:
        raise RuntimeError("Host C++17 compiler required for exec/FD/input tests")
    run("python3", "-m", "unittest", "discover", "-s", "tests", "-p", "test_*.py", "-v")
    with tempfile.TemporaryDirectory(prefix="execapp-tests-", dir=os.environ.get("TEST_TMPDIR")) as directory:
        output = Path(directory)
        common = [compiler, "-std=c++17", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-pedantic",
                  "-Isrc", "-Iprotocol"]
        bootstrap = output / "bootstrap_state_test"
        run(*common, "src/common/bootstrap_state.cpp", "src/common/framework_protocol.cpp",
            "tests/bootstrap_state_test.cpp", "-o", bootstrap)
        run(bootstrap)
        framework = output / "framework_protocol_test"
        run(*common, "src/common/framework_protocol.cpp", "tests/framework_protocol_test.cpp",
            "-o", framework)
        run(framework)
        input_test = output / "input_channel_test"
        run(*common, "src/runtime/input_channel.cpp", "tests/input_channel_test.cpp", "-o", input_test)
        run(input_test)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
