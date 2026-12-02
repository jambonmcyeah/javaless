#!/usr/bin/env python3
"""Run portable reader-program/handoff/input/Parcel tests and protocol checks."""

from __future__ import annotations

import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).absolute().parents[1]
BACKEND = "src/platform/android17"


def run(*args: str | Path) -> None:
    command = [str(arg) for arg in args]
    print("+ " + " ".join(command), flush=True)
    subprocess.run(command, cwd=ROOT, check=True)


def main() -> int:
    compiler = os.environ.get("CXX") or shutil.which("g++") or shutil.which("clang++")
    if not compiler:
        raise RuntimeError("Host C++23 compiler required for SDK/backend tests")
    run("python3", "-m", "unittest", "discover", "-s", "tests", "-p", "test_*.py", "-v")
    with tempfile.TemporaryDirectory(prefix="execapp-tests-", dir=os.environ.get("TEST_TMPDIR")) as directory:
        output = Path(directory)
        language_flags = [compiler, "-std=c++23", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-pedantic"]
        # Portable and stable-NDK tests cannot include Android-version internals.
        sdk_test = output / "sdk_core_test"
        run(*language_flags, "-Iinclude", "src/sdk/graphics/canvas.cpp", "src/sdk/app/activity_session.cpp",
            "tests/sdk_core_test.cpp", "-o", sdk_test)
        run(sdk_test)
        buffer_test = output / "hardware_buffer_test"
        run(*language_flags, "-Iinclude", "-Itests/ndk_stub", "src/platform/ndk/hardware_buffer.cpp",
            "tests/hardware_buffer_test.cpp", "-o", buffer_test)
        run(buffer_test)
        common = language_flags + ["-Iinclude", "-I" + BACKEND, "-I" + BACKEND + "/protocol"]
        progress_test = output / "discovery_progress_test"
        run(*common, "tests/discovery_progress_test.cpp", "-o", progress_test)
        run(progress_test)
        sdk_input_test = output / "sdk_input_test"
        run(*common, BACKEND + "/runtime/sdk_input.cpp", "tests/sdk_input_test.cpp", "-o", sdk_input_test)
        run(sdk_input_test)
        lifecycle_test = output / "sdk_lifecycle_test"
        run(*common, "src/sdk/app/activity_session.cpp", BACKEND + "/runtime/sdk_lifecycle.cpp",
            "tests/sdk_lifecycle_test.cpp", "-o", lifecycle_test)
        run(lifecycle_test)
        layout_sources = [BACKEND + "/common/" + name for name in
                          ("parcel_program.cpp", "parcel_wire.cpp", "framework_layouts.cpp")]
        native_sources = [BACKEND + "/common/" + name for name in
                          ("native_parcel.cpp", "native_parcel_reader.cpp", "parcel_wire.cpp")]
        native = output / "native_parcel_test"
        run(*common, *native_sources, "tests/native_parcel_test.cpp", "-o", native)
        run(native)
        parcel_program = output / "parcel_program_test"
        run(*common, BACKEND + "/common/parcel_program.cpp", BACKEND + "/common/parcel_wire.cpp", "tests/parcel_program_test.cpp", "-o", parcel_program)
        run(parcel_program)
        layouts = output / "framework_layouts_test"
        run(*common, *layout_sources, "tests/framework_layouts_test.cpp", "-o", layouts)
        run(layouts)
        compiler_test = output / "parcel_compiler_test"
        run(*common, "tests/parcel_compiler_test.cpp", BACKEND + "/bootstrap/parcel_compiler.cpp",
            BACKEND + "/common/parcel_program.cpp", BACKEND + "/common/parcel_wire.cpp", "-o", compiler_test)
        run(compiler_test)
        bootstrap = output / "bootstrap_state_test"
        run(*common, BACKEND + "/common/bootstrap_state.cpp", BACKEND + "/common/framework_protocol.cpp",
            BACKEND + "/common/native_parcel.cpp", "tests/bootstrap_state_test.cpp", "-o", bootstrap)
        run(bootstrap)
        framework = output / "framework_protocol_test"
        run(*common, BACKEND + "/common/framework_protocol.cpp", "tests/framework_protocol_test.cpp",
            "-o", framework)
        run(framework)
        input_test = output / "input_channel_test"
        run(*common, BACKEND + "/runtime/input_channel.cpp", "tests/input_channel_test.cpp", "-o", input_test)
        run(input_test)
        parcel_test = output / "client_transaction_test"
        run(*common, "-Itests/ndk_stub", BACKEND + "/runtime/client_transaction.cpp",
            *native_sources, "tests/client_transaction_test.cpp", "-o", parcel_test)
        run(parcel_test)
        # The LLVM compiler is used only before exec. Host-only arithmetic,
        # loop/budget, failure and wire-helper comparisons are optional locally;
        # Bazel supplies the recorded system LLVM installation (not a source build).
        llvm_config = os.environ.get("LLVM_CONFIG")
        if llvm_config:
            system_prefix = os.environ.get("EXECAPP_SYSTEM_LLVM_PREFIX")
            if system_prefix:
                sys.path.insert(0, str(ROOT / "tools"))
                from system_llvm import verify_install
                manifest = verify_install(Path(system_prefix))
                print("Host LLVM: system " + manifest["llvm_version"], flush=True)
            def llvm_value(*arguments: str) -> str:
                return subprocess.check_output([llvm_config, *arguments], text=True).strip()

            llvm_include = llvm_value("--includedir")
            llvm_library = llvm_value("--libdir")
            llvm_flags = shlex.split(llvm_value(
                "--link-shared", "--ldflags", "--libs", "core", "codegen", "nativecodegen", "object", "--system-libs"))
            llvm_test = output / "parcel_native_compiler_test"
            run(*common, "-isystem", llvm_include,
                BACKEND + "/bootstrap/parcel_native_compiler.cpp", "tests/parcel_native_compiler_test.cpp",
                *layout_sources, BACKEND + "/common/native_parcel.cpp", BACKEND + "/common/native_parcel_reader.cpp",
                *llvm_flags, "-Wl,-rpath," + llvm_library, "-o", llvm_test)
            run(llvm_test)
        # The Bazel test rule exports its pinned static LIEF dependency.
        # Core wire-program/runtime tests remain usable without that dependency.
        lief_prefix = os.environ.get("EXECAPP_LIEF_PREFIX")
        if lief_prefix:
            prefix = Path(lief_prefix).absolute()
            catalog_test = output / "lief_catalog_smoke"
            run(*common, "-ffunction-sections", "-fdata-sections", "-DLIEF_STATIC",
                "-I" + str(prefix / "include"), BACKEND + "/bootstrap/lief_catalog.cpp",
                "tests/lief_catalog_smoke.cpp", prefix / "lib/libLIEF.a",
                "-Wl,--gc-sections", "-Wl,--exclude-libs,ALL", "-o", catalog_test)
            run(catalog_test)
        corpus = os.environ.get("EXECAPP_FRAMEWORK_CORPUS")
        if corpus is not None and (not llvm_config or not lief_prefix):
            raise RuntimeError("Framework corpus tests require LLVM_CONFIG and EXECAPP_LIEF_PREFIX")
        if llvm_config and lief_prefix:
            fixtures = json.loads(corpus) if corpus is not None else []
            if not isinstance(fixtures, list) or not all(isinstance(value, str) for value in fixtures):
                raise ValueError("EXECAPP_FRAMEWORK_CORPUS must be a JSON array of label=jar strings")
            evidence_directory = Path(os.environ.get("TEST_UNDECLARED_OUTPUTS_DIR", str(output)))
            report = Path(os.environ.get("EXECAPP_FRAMEWORK_CORPUS_REPORT", str(evidence_directory / "framework-corpus.json")))
            arguments = ["python3", "tools/test_framework_corpus.py", "--llvm-config", llvm_config,
                         "--lief-prefix", lief_prefix, "--cxx", compiler, "--output", report,
                         "--manifest", "tests/frameworks/manifest.json"]
            for fixture in fixtures:
                arguments += ["--framework", fixture]
            run(*arguments)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
