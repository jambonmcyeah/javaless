#!/usr/bin/env python3
"""Run portable reader-program/handoff/input/Parcel tests and protocol checks."""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).absolute().parents[1]


def run(*args: str | Path) -> None:
    command = [str(arg) for arg in args]
    print("+ " + " ".join(command), flush=True)
    subprocess.run(command, cwd=ROOT, check=True)


def run_audio_test(language_flags: list[str], output: Path) -> None:
    audio_test = output / "aaudio_test"
    run(*language_flags, "-Iinclude", "-I.", "-Itests/aaudio_stub",
        '-DJAVALESS_BACKEND_CONFIG="tests/backends/audio/config.hpp"',
        "src/backend/ndk/media/audio.cpp", "tests/aaudio_test.cpp", "-o", audio_test)
    run(audio_test)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--audio-only", action="store_true",
                        help="Run the AAudio host fixture without AOSP/LLVM build inputs")
    arguments = parser.parse_args()
    compiler = os.environ.get("CXX") or shutil.which("clang++-21") or shutil.which("clang++")
    if not compiler:
        raise RuntimeError("Host Clang with C++26 mode and std::expected is required for SDK/backend tests; set CXX")
    # Match the fortified-libc diagnostics used in the full CI suite.
    language_flags = [compiler, "-std=c++2c", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-pedantic",
                      "-U_FORTIFY_SOURCE", "-D_FORTIFY_SOURCE=3"]
    if arguments.audio_only:
        with tempfile.TemporaryDirectory(prefix="javaless-audio-tests-", dir=os.environ.get("TEST_TMPDIR")) as directory:
            run_audio_test(language_flags, Path(directory))
        return 0
    run("python3", "-m", "unittest", "discover", "-s", "tests", "-p", "test_*.py", "-v")
    sys.path.insert(0, str(ROOT / "tools"))
    from aosp_dex_dependency import host_inputs
    from native_host_inputs import merge_host_inputs
    from test_framework_corpus import extract_dex, load_manifest, verify_archive
    dex_manifest = Path(os.environ.get("EXECAPP_DEX_MANIFEST", str(ROOT / "bazel-bin/dex_host-build.json")))
    if not dex_manifest.is_file():
        raise RuntimeError("Build the native AOSP DEX dependency with bazel build //:dex_host, "
                           "or use bazel test //:host_tests")
    dex = host_inputs(dex_manifest, ROOT)
    binder_manifest = Path(os.environ.get("EXECAPP_BINDER_MANIFEST", str(ROOT / "bazel-bin/binder_host-build.json")))
    if not binder_manifest.is_file():
        raise RuntimeError("Build the native AOSP Binder dependency with bazel build //:binder_host, "
                           "or use bazel test //:host_tests")
    binder = host_inputs(binder_manifest, ROOT)
    combined = merge_host_inputs(dex, binder)
    binder_includes = [argument for path in binder["include_roots"] for argument in ("-isystem", str(path))]
    binder_defines = ["-D" + value for value in binder["defines"]]
    binder_links = [*binder["libraries"], *binder["link_flags"]]
    combined_includes = [argument for path in combined["include_roots"] for argument in ("-isystem", str(path))]
    combined_defines = ["-D" + value for value in combined["defines"]]
    combined_links = [*combined["libraries"], *combined["link_flags"]]
    dex_includes = [argument for path in dex["include_roots"] for argument in ("-isystem", str(path))]
    dex_defines = ["-D" + value for value in dex["defines"]]
    dex_links = [*dex["libraries"], *dex["link_flags"]]
    with tempfile.TemporaryDirectory(prefix="execapp-tests-", dir=os.environ.get("TEST_TMPDIR")) as directory:
        output = Path(directory)
        # Keep fortified-libc diagnostics enabled on hosts whose compiler does
        # not enable them by default, matching the CI failure-path coverage.
        language_flags = [compiler, "-std=c++2c", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-pedantic",
                          "-U_FORTIFY_SOURCE", "-D_FORTIFY_SOURCE=3"]
        parcel_sources = ["src/backend/ndk/os/parcel.cpp",
                          "src/backend/ndk/os/parcel_arrays.cpp",
                          "src/backend/common/os/parcel_arrays.cpp"]
        for test in ("ndk_parcel_test", "ndk_parcel_arrays_test", "parcel_frontend_test", "parcel_codec_test",
                     "android17_bundle_codec_test"):
            selected = "android17_bundle" if test == "android17_bundle_codec_test" else "parcel"
            codec_sources = ["src/backend/android17/os/bundle_codec.cpp"] if selected == "android17_bundle" else []
            executable = output / test
            run(*language_flags, "-I.", f'-DJAVALESS_BACKEND_CONFIG="tests/backends/{selected}/config.hpp"',
                "-Iinclude", "-Isrc", "-Itests/ndk_host", *binder_includes, *binder_defines,
                *parcel_sources, *codec_sources, "tests/ndk_host/binder_parcel.cpp", f"tests/{test}.cpp",
                *binder_links, "-o", executable)
            run(executable)
        codec_bridge = output / "codec_bridge_test"
        run(*language_flags, "-Iinclude", "-Itests/ndk_host", *binder_includes, *binder_defines,
            *parcel_sources, "src/backend/android17/os/runtime/codec.cpp",
            "tests/ndk_host/binder_parcel.cpp", "tests/codec_bridge_test.cpp",
            *binder_links, "-o", codec_bridge)
        run(codec_bridge)
        run_audio_test(language_flags, output)
        composition = output / "backend_composition_test"
        run(*language_flags, "-Iinclude", "-I.", "-Itests/aaudio_stub", "-Itests/ndk_host", "-Itests/ndk_stub",
            '-DJAVALESS_BACKEND_CONFIG="tests/backends/composition/config.hpp"',
            "tests/backend_composition_test.cpp", "-o", composition)
        run(composition)
        # Portable and stable-NDK tests cannot include Android-version internals.
        owned_test = output / "owned_test"
        run(*language_flags, "-Iinclude", "tests/owned_test.cpp", "-o", owned_test)
        run(owned_test)
        contract_test = output / "backend_contract_test"
        run(*language_flags, "-Iinclude", "-I.",
            '-DJAVALESS_BACKEND_CONFIG="tests/backends/contracts/selected.hpp"',
            "tests/backend_contract_test.cpp", "-o", contract_test)
        run(contract_test)
        sdk_test = output / "sdk_core_test"
        run(*language_flags, "-Iinclude", "src/sdk/graphics/canvas.cpp", "src/sdk/app/activity_session.cpp",
            "tests/sdk_core_test.cpp", "-o", sdk_test)
        run(sdk_test)
        buffer_test = output / "hardware_buffer_test"
        run(*language_flags, "-Iinclude", "-I.", "-Itests/ndk_stub",
            '-DJAVALESS_BACKEND_CONFIG="tests/hardware_buffer_config.hpp"',
            "src/backend/ndk/hardware/hardware_buffer.cpp", "tests/hardware_buffer_test.cpp", "-o", buffer_test)
        run(buffer_test)
        common = language_flags + ["-Iinclude", "-Isrc"]
        owned_reader_sources = [
            "src/backend/android17/os/parcel/readers/owned_parcel_reader.cpp",
            "src/backend/android17/os/parcel/readers/parcel_memory_reader.cpp",
        ]
        owned_reader_test = output / "parcel_memory_reader_test"
        run(*common, *binder_includes, *binder_defines, *owned_reader_sources,
            "src/backend/android17/os/parcel/parcel_wire.cpp", "tests/parcel_memory_reader_test.cpp",
            *binder_links, "-o", owned_reader_test)
        run(owned_reader_test)
        progress_test = output / "discovery_progress_test"
        run(*common, "tests/discovery_progress_test.cpp", "-o", progress_test)
        run(progress_test)
        sdk_input_test = output / "sdk_input_test"
        run(*common, "src/backend/android17/view/runtime/sdk_input.cpp", "tests/sdk_input_test.cpp", "-o", sdk_input_test)
        run(sdk_input_test)
        lifecycle_test = output / "sdk_lifecycle_test"
        run(*common, "src/sdk/app/activity_session.cpp", "src/backend/android17/app/runtime/sdk_lifecycle.cpp",
            "tests/sdk_lifecycle_test.cpp", "-o", lifecycle_test)
        run(lifecycle_test)
        layout_sources = [
            "src/backend/android17/os/parcel/parcel_program.cpp",
            "src/backend/android17/os/parcel/parcel_wire.cpp",
            "src/backend/android17/os/parcel/framework_layouts.cpp",
        ]
        fixture_directory = output / "native-elf-fixtures"
        run("python3", "tests/build_native_elf_fixtures.py", "--output", fixture_directory,
            "--compiler", compiler)
        native_flags = common + ["-Itests/ndk_stub",
                                 "-DEXECAPP_NATIVE_FIXTURE_DIR=" + json.dumps(str(fixture_directory))]
        # These explicit host fakes exercise the ordinary dynamic loader. Keep
        # the fake Binder DSO loaded even when a test's inline helpers satisfy
        # its own calls; generated ELF modules still need its NDK-shaped imports.
        native_link_flags = ["-Wl,--no-as-needed", fixture_directory / "libbinder_ndk.so",
                             "-Wl,--as-needed", "-Xlinker", "-rpath", "-Xlinker",
                             fixture_directory, "-ldl"]
        native_reader_sources = [
            "src/backend/android17/os/parcel/native_parcel.cpp",
            "src/backend/android17/os/parcel/readers/native_parcel_reader.cpp",
            "src/backend/android17/os/parcel/readers/ndk_parcel_reader.cpp",
        ]
        native_sources = native_reader_sources + ["src/backend/android17/os/parcel/parcel_wire.cpp"]
        native = output / "native_parcel_test"
        run(*native_flags, *native_sources, "tests/native_parcel_test.cpp", *native_link_flags, "-o", native)
        run(native)
        parcel_program = output / "parcel_program_test"
        run(*common, "src/backend/android17/os/parcel/parcel_program.cpp", "src/backend/android17/os/parcel/parcel_wire.cpp", "tests/parcel_program_test.cpp", "-o", parcel_program)
        run(parcel_program)
        layouts = output / "framework_layouts_test"
        run(*common, *layout_sources, "tests/framework_layouts_test.cpp", "-o", layouts)
        run(layouts)
        compiler_test = output / "parcel_compiler_test"
        decoder_sources = ["src/backend/android17/os/bootstrap/dex/dex_instruction_decoder.cpp"]
        run(*common, *combined_includes, *combined_defines, "tests/parcel_compiler_test.cpp",
            "src/backend/android17/os/bootstrap/parcel/parcel_compiler.cpp", *decoder_sources,
            "src/backend/android17/os/parcel/parcel_program.cpp", "src/backend/android17/os/parcel/parcel_wire.cpp",
            *owned_reader_sources, *combined_links, "-o", compiler_test)
        run(compiler_test)
        decoder_test = output / "dex_instruction_decoder_test"
        run(*common, *dex_includes, *dex_defines, *decoder_sources,
            "tests/dex_instruction_decoder_test.cpp", *dex_links, "-o", decoder_test)
        run(decoder_test)
        bootstrap = output / "bootstrap_state_test"
        run(*native_flags, "src/backend/android17/os/handoff/bootstrap_state.cpp", "src/backend/android17/os/protocol/framework_protocol.cpp",
            "src/backend/android17/os/parcel/native_parcel.cpp", "src/backend/android17/os/parcel/codec_module.cpp",
            "src/backend/android17/os/parcel/codec_elf.cpp", "tests/bootstrap_state_test.cpp", *native_link_flags,
            "-Wl,--export-dynamic-symbol=javaless_codec_v1_read_i32",
            "-o", bootstrap)
        run(bootstrap)
        framework = output / "framework_protocol_test"
        run(*common, "src/backend/android17/os/protocol/framework_protocol.cpp", "tests/framework_protocol_test.cpp",
            "-o", framework)
        run(framework)
        input_test = output / "input_channel_test"
        run(*common, "src/backend/android17/view/runtime/input_channel.cpp", "tests/input_channel_test.cpp", "-o", input_test)
        run(input_test)
        parcel_test = output / "client_transaction_test"
        rect_fixture = Path(os.environ.get("EXECAPP_RECT_CODEC_FIXTURE", str(ROOT / "bazel-bin/codec_rect_fixture")))
        rect_header = Path(os.environ.get("EXECAPP_RECT_CODEC_HEADER", str(ROOT / "bazel-bin/android17_rect_bindings.h")))
        if not rect_fixture.is_file() or not rect_header.is_file():
            raise RuntimeError("ClientTransaction tests require the generated Rect fixture tool and C header; "
                               "use bazel test //:host_tests")
        run(*native_flags, "src/backend/android17/app/runtime/client_transaction.cpp",
            *native_sources, "tests/client_transaction_test.cpp", "tests/client_rect_codec_fixture.cpp",
            "src/backend/android17/os/parcel/codec_module.cpp", "src/backend/android17/os/parcel/codec_elf.cpp",
            "-I", rect_header.parent, *native_link_flags,
            "-Wl,--export-dynamic-symbol=javaless_codec_v1_*", "-o", parcel_test)
        rect_reports = []
        seen_archives = set()
        for label, archive, expected in load_manifest(ROOT / "tests/frameworks/manifest.json"):
            if archive in seen_archives:
                continue
            seen_archives.add(archive)
            report = {"label": label, "scope": "DEX-generated Rect in the ClientTransaction protocol fixture"}
            with tempfile.TemporaryDirectory(prefix="rect-dex-", dir=output) as scratch:
                inputs = extract_dex(archive, Path(scratch), report)
                verify_archive(report, expected)
                artifact = Path(scratch) / "rect-codec.bin"
                run(rect_fixture, artifact, *inputs)
                run(parcel_test, artifact)
                report["passed"] = True
                rect_reports.append(report)
        if not rect_reports:
            raise RuntimeError("No verified framework archives were available for generated Rect tests")
        evidence = Path(os.environ.get("TEST_UNDECLARED_OUTPUTS_DIR", str(output)))
        evidence.mkdir(parents=True, exist_ok=True)
        (evidence / "rect-codec-protocol.json").write_text(json.dumps({"fixtures": rect_reports}, indent=2) + "\n")
        # The LLVM compiler is used only before exec. Host-only arithmetic,
        # loop/budget, failure and wire-helper comparisons are optional locally;
        # Bazel supplies the recorded system LLVM/LLD installation (not a source build).
        llvm_config = os.environ.get("LLVM_CONFIG")
        if llvm_config:
            system_prefix = Path(os.environ.get("EXECAPP_SYSTEM_LLVM_PREFIX") or
                                 Path(llvm_config).absolute().parent.parent).absolute()
            if not (system_prefix / "llvm-system.json").is_file():
                raise RuntimeError("Host ELF compiler tests require the verified LLVM/LLD prefix; "
                                   "set EXECAPP_SYSTEM_LLVM_PREFIX to a tools/system_llvm.py configure output")
            sys.path.insert(0, str(ROOT / "tools"))
            from system_llvm import verify_install
            manifest = verify_install(system_prefix)
            if Path(llvm_config).absolute() != system_prefix / "bin/llvm-config":
                raise RuntimeError("LLVM_CONFIG must select bin/llvm-config from EXECAPP_SYSTEM_LLVM_PREFIX")
            if manifest.get("lld_drivers") != ["ELF"] or manifest.get("lld_version") != manifest["llvm_version"]:
                raise RuntimeError("Host ELF compiler tests require verified, matching LLVM and LLD ELF libraries")
            lld_libraries = manifest.get("lld_static_libraries")
            if lld_libraries != ["lib/liblldELF.a", "lib/liblldCommon.a"]:
                raise RuntimeError("Host ELF compiler tests require the declared LLD ELF/Common archives")
            print("Host LLVM/LLD: system " + manifest["llvm_version"], flush=True)
            def llvm_value(*arguments: str) -> str:
                return subprocess.check_output([llvm_config, *arguments], text=True).strip()

            llvm_include = llvm_value("--includedir")
            llvm_library = llvm_value("--libdir")
            llvm_flags = shlex.split(llvm_value(
                "--link-shared", "--ldflags", "--libs", "core", "codegen", "nativecodegen", "object", "--system-libs"))
            llvm_test = output / "parcel_native_compiler_test"
            run(*native_flags, *binder_includes, *binder_defines, "-pthread", "-isystem", llvm_include,
                "src/backend/android17/os/bootstrap/parcel/parcel_native_compiler.cpp", "src/backend/android17/os/bootstrap/native/native_elf_linker.cpp",
                fixture_directory / "embedded_binder_stub.cpp", "tests/parcel_native_compiler_test.cpp",
                *layout_sources, *native_reader_sources, *owned_reader_sources,
                *(system_prefix / relative for relative in lld_libraries), *llvm_flags,
                *manifest["lld_system_libraries"], "-Xlinker", "-rpath", "-Xlinker", llvm_library,
                *native_link_flags, *binder_links, "-o", llvm_test)
            run(llvm_test)
        catalog_test = output / "dex_catalog_test"
        run(*common, *dex_includes, *dex_defines, "-ffunction-sections", "-fdata-sections",
            "src/backend/android17/os/bootstrap/dex/dex_catalog.cpp", "tests/dex_catalog_test.cpp",
            *dex_links, "-Wl,--gc-sections", "-Wl,--exclude-libs,ALL", "-o", catalog_test)
        run(catalog_test)
        corpus = os.environ.get("EXECAPP_FRAMEWORK_CORPUS")
        if corpus is not None and not llvm_config:
            raise RuntimeError("Framework corpus tests require LLVM_CONFIG")
        if llvm_config:
            fixtures = json.loads(corpus) if corpus is not None else []
            if not isinstance(fixtures, list) or not all(isinstance(value, str) for value in fixtures):
                raise ValueError("EXECAPP_FRAMEWORK_CORPUS must be a JSON array of label=jar strings")
            evidence_directory = Path(os.environ.get("TEST_UNDECLARED_OUTPUTS_DIR", str(output)))
            report = Path(os.environ.get("EXECAPP_FRAMEWORK_CORPUS_REPORT", str(evidence_directory / "framework-corpus.json")))
            arguments = ["python3", "tools/test_framework_corpus.py", "--llvm-config", llvm_config,
                         "--system-llvm-prefix", system_prefix, "--aosp-dex-manifest", dex_manifest,
                         "--aosp-binder-manifest", binder_manifest,
                         "--cxx", compiler, "--output", report,
                         "--manifest", "tests/frameworks/manifest.json"]
            for fixture in fixtures:
                arguments += ["--framework", fixture]
            run(*arguments)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
