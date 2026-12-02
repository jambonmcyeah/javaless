"""Dependency compatibility and APK startup/notice packaging without an SDK.

These tests use synthetic toolchain files and stub external SDK commands. Real
LIEF parsing is covered by lief_catalog_smoke.cpp; real Android linking and APK
signature verification remain the two ABI CI builds' responsibility.
"""

import argparse
import json
import os
from pathlib import Path
import shutil
import shlex
import sys
import tempfile
import unittest
from unittest import mock
import zipfile


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import build_apk
import build_lief
import build_llvm
import configure


class BuildIntegrationTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="execapp-tests-", dir=os.environ.get("TEST_TMPDIR"))
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.ndk = self.root / "ndk"
        self.prefix = self.root / "lief"
        self.write(self.ndk / "source.properties", "Pkg.Revision = 30.0.16248370\n")
        self.write(self.ndk / "build/cmake/android.toolchain.cmake", "# synthetic toolchain\n")
        self.write(self.prefix / "lib/libLIEF.a", "synthetic library for checksum checks\n")
        for name in ("config.h", "DEX/Parser.hpp", "DEX/instructions.hpp"):
            self.write(self.prefix / "include/LIEF" / name, "// synthetic public header\n")
        lock = build_lief.load_lock()
        self.manifest = {
            "schema_version": 1, "name": "LIEF", "version": lock["version"], "commit": lock["commit"],
            "lock_sha256": build_lief.sha256(build_lief.LOCK_FILE),
            "target": build_lief.target_description(self.ndk, "arm64-v8a", 37),
            "include_directory": "include", "static_library": "lib/libLIEF.a",
            "static_library_sha256": build_lief.sha256(self.prefix / "lib/libLIEF.a"),
            "headers_sha256": build_lief.headers_sha256(self.prefix / "include"),
            "supported_dex_versions": lock["supported_dex_versions"],
        }
        self.save_manifest()
        self.llvm_prefix = self.root / "llvm"
        self.write(self.llvm_prefix / "lib/libLLVMCore.a", "synthetic LLVM checksum fixture\n")
        self.write(self.llvm_prefix / "include/llvm/Config/llvm-config.h",
                   "#define LLVM_NATIVE_TARGET LLVMInitializeAArch64Target\n")
        llvm_lock = build_llvm.load_lock()
        for name in ("lldELF", "lldCommon"):
            self.write(self.llvm_prefix / f"lib/lib{name}.a", "synthetic LLD checksum fixture\n")
        self.write(self.llvm_prefix / "include/lld/Common/Driver.h", "// synthetic LLD driver header\n")
        self.write(self.llvm_prefix / "include/lld/Common/Version.inc",
                   '#define LLD_VERSION_STRING "' + llvm_lock["llvm_version"] + '"\n')
        llvm_libraries = ["lib/libLLVMCore.a", "lib/liblldELF.a", "lib/liblldCommon.a"]
        self.llvm_manifest = {
            "schema_version": 1, "name": "LLVM", "module_version": llvm_lock["module_version"],
            "llvm_version": llvm_lock["llvm_version"], "archive_integrity": llvm_lock["archive_integrity"],
            "lock_sha256": build_lief.sha256(build_llvm.LOCK_FILE),
            "target": self.manifest["target"], "native_target": "AArch64",
            "include_directory": "include", "static_libraries": llvm_libraries, "debug_information": False,
            "lld_version": llvm_lock["llvm_version"], "lld_drivers": ["ELF"],
            "library_sha256": {relative: build_lief.sha256(self.llvm_prefix / relative)
                               for relative in llvm_libraries},
            "headers_sha256": build_lief.headers_sha256(self.llvm_prefix / "include"),
            "system_libraries": ["-ldl", "-lm"], "tool_sha256": {},
        }
        self.write(self.llvm_prefix / "llvm-build.json", json.dumps(self.llvm_manifest))

    @staticmethod
    def write(path, value):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(value)

    def save_manifest(self):
        self.write(self.prefix / "lief-build.json", json.dumps(self.manifest))

    def verify(self, **overrides):
        arguments = {"ndk": self.ndk, "abi": "arm64-v8a", "api": 37}
        arguments.update(overrides)
        return build_lief.verify_install(self.prefix, **arguments)

    def test_prepared_install_rejects_wrong_abi_api_and_ndk(self):
        self.assertEqual(self.verify()["commit"], build_lief.load_lock()["commit"])
        for changed in ({"abi": "x86_64"}, {"api": 36}):
            with self.subTest(changed=changed), self.assertRaisesRegex(ValueError, "target"):
                self.verify(**changed)
        self.write(self.ndk / "source.properties", "Pkg.Revision = 29.0.0\n")
        with self.assertRaisesRegex(ValueError, "target"):
            self.verify()

    def test_prepared_install_rejects_changed_archive_headers_and_source_pin(self):
        for relative, expected in (("lib/libLIEF.a", "static library"),
                                   ("include/LIEF/config.h", "header checksums")):
            path = self.prefix / relative
            original = path.read_bytes()
            path.write_bytes(original + b"changed")
            with self.subTest(path=relative), self.assertRaisesRegex(ValueError, expected):
                self.verify()
            path.write_bytes(original)
        self.manifest["commit"] = "0" * 40
        self.save_manifest()
        with self.assertRaisesRegex(ValueError, "pinned build"):
            self.verify()

    def test_configured_paths_preserve_verified_dependency(self):
        sdk = self.root / "sdk"
        jdk = self.root / "jdk"
        for name in ("aidl", "aapt2", "zipalign", "apksigner"):
            self.write(sdk / "build-tools/37.0.0" / name, "tool fixture\n")
        self.write(sdk / "platforms/android-37/android.jar", "jar fixture\n")
        for name in ("java", "keytool"):
            self.write(jdk / "bin" / name, "JDK fixture\n")
        llvm = self.ndk / "toolchains/llvm/prebuilt/linux-x86_64"
        for name in ("bin/clang++", "bin/llvm-readelf", "sysroot/usr/include/android/binder_ibinder.h",
                     "sysroot/usr/include/android/binder_interface_utils.h",
                     "sysroot/usr/lib/aarch64-linux-android/37/libbinder_ndk.so"):
            self.write(llvm / name, "NDK fixture\n")
        args = argparse.Namespace(sdk=str(sdk), ndk=str(self.ndk), lief_prefix=None, llvm_prefix=None,
                                  host_tag="linux-x86_64", build_tools="37.0.0",
                                  platform_directory="android-37", platform_api=37, native_api=37,
                                  abi="arm64-v8a", aidl_cpp_headers=None, java_home=str(jdk),
                                  keystore=None, key_alias="unused")
        config = configure.configure(args)
        self.assertNotIn("lief_prefix", config)
        self.assertNotIn("llvm_prefix", config)
        path = self.root / "toolchain.json"
        path.write_text(json.dumps(config))
        loaded, tools, _ = build_apk.load_toolchain(path, ROOT, lief_prefix=self.prefix,
                                                   llvm_prefix=self.llvm_prefix)
        self.assertEqual(tools["lief_library"], self.prefix / "lib/libLIEF.a")
        self.assertEqual(loaded["lief_build"]["target"]["abi"], "arm64-v8a")
        self.assertEqual(loaded["llvm_build"]["native_target"], "AArch64")
        with self.assertRaisesRegex(ValueError, "--lief-prefix"):
            build_apk.load_toolchain(path, ROOT)

    def test_official_bazel_configuration_uses_the_same_local_tools(self):
        project = self.root / "project with spaces"
        project.mkdir()
        sdk = self.root / "sdk's path"
        ndk = self.root / "selected ndk"
        ndk.mkdir()
        java = self.root / "java with spaces"
        configuration_path = project / "selected toolchain.json"
        config = {
            "sdk_root": str(sdk), "ndk_root": str(ndk),
            "java_home": str(java), "platform_directory": "android-37.0",
        }
        configure.write_bazel_configuration(project, config, configuration_path)
        self.assertEqual((project / "android-ndk").resolve(), ndk.resolve())
        lines = (project / "android-toolchain.bazelrc").read_text().splitlines()
        arguments = [shlex.split(line) for line in lines if not line.startswith("#")]
        for name in ("android_arm64", "android_x86_64"):
            selected = [line[1] for line in arguments if line[0] == "build:" + name]
            self.assertEqual(selected, [
                "--@androidsdk//:api_level=37.0",
                "--repo_env=ANDROID_HOME=" + str(sdk),
                "--repo_env=ANDROID17_TOOLCHAIN_CONFIG=" + str(configuration_path.resolve()),
                "--repo_env=JAVA_HOME=" + str(java),
            ])
        replacement = self.root / "updated ndk"
        replacement.mkdir()
        configure.write_bazel_configuration(project, config | {"ndk_root": str(replacement)},
                                             configuration_path)
        self.assertEqual((project / "android-ndk").resolve(), replacement.resolve())

    def test_official_bazel_configuration_preserves_user_directory(self):
        project = self.root / "project"
        existing = project / "android-ndk"
        existing.mkdir(parents=True)
        self.write(existing / "keep.txt", "user data\n")
        with self.assertRaisesRegex(ValueError, "Refusing to replace non-symlink"):
            configure.write_bazel_configuration(project, {"ndk_root": str(self.ndk)},
                                                 project / "toolchain.json")
        self.assertEqual((existing / "keep.txt").read_text(), "user data\n")
        self.assertFalse((project / "android-toolchain.bazelrc").exists())

    def test_llvm_install_checks_architecture_and_component_hashes(self):
        def verify():
            return build_llvm.verify_install(self.llvm_prefix, ndk=self.ndk, abi="arm64-v8a", api=37)
        self.assertEqual(verify()["llvm_version"], "17.0.4")
        self.write(self.llvm_prefix / "lib/libLLVMCore.a", "corrupt fixture\n")
        with self.assertRaisesRegex(ValueError, "checksum changed"):
            verify()
        self.write(self.llvm_prefix / "lib/libLLVMCore.a", "synthetic LLVM checksum fixture\n")
        self.write(self.llvm_prefix / "include/llvm/Config/llvm-config.h",
                   "#define LLVM_NATIVE_TARGET LLVMInitializeX86Target\n")
        self.llvm_manifest["headers_sha256"] = build_lief.headers_sha256(self.llvm_prefix / "include")
        self.write(self.llvm_prefix / "llvm-build.json", json.dumps(self.llvm_manifest))
        with self.assertRaisesRegex(ValueError, "wrong architecture"):
            verify()

    def test_llvm_debug_policy_checks_effective_ndk_flag_order(self):
        directory = self.root / "llvm-configure"
        commands = directory / "compile_commands.json"
        self.write(commands, json.dumps([
            {"command": "clang++ -g -DANDROID -g0 -O3 -c input.cpp"},
            {"arguments": ["clang", "-g", "-g0", "-O3", "-c", "input.c"]},
            {"file": "blake3_sse2_x86-64_unix.S",
             "arguments": ["clang", "-g", "-g0", "-c", "blake3_sse2_x86-64_unix.S"]},
        ]))
        build_llvm.verify_debug_policy(directory)
        for flags in ("-g -O3", "-g0 -g", "-g0 -gline-tables-only", "-O3"):
            with self.subTest(flags=flags):
                commands.write_text(json.dumps([{"command": "clang++ " + flags + " -c input.cpp"}]))
                with self.assertRaisesRegex(ValueError, "does not disable debug information"):
                    build_llvm.verify_debug_policy(directory)
        for flags, expected_modes in ((["-g"], "-g"), ([], "<none>"), (["-g0", "-g"], "-g0 -g")):
            source = "llvm/lib/Support/BLAKE3/blake3_avx2_x86-64_unix.S"
            commands.write_text(json.dumps([
                {"file": source, "arguments": ["clang", *flags, "-c", source]},
            ]))
            with self.subTest(assembly_flags=flags), self.assertRaises(ValueError) as caught:
                build_llvm.verify_debug_policy(directory)
            self.assertIn(source, str(caught.exception))
            self.assertIn(f"debug flags in order: {expected_modes}", str(caught.exception))
            self.assertIn("expected final -g0", str(caught.exception))
        self.llvm_manifest.pop("debug_information")
        self.write(self.llvm_prefix / "llvm-build.json", json.dumps(self.llvm_manifest))
        with self.assertRaisesRegex(ValueError, "debug_information"):
            build_llvm.verify_install(self.llvm_prefix, ndk=self.ndk, abi="arm64-v8a", api=37)

    def test_llvm_configure_disables_debug_for_c_cxx_and_x86_assembly(self):
        source = self.root / "llvm-source"
        source_manifest = source / "source.json"
        for project in ("llvm", "lld"):
            self.write(source / project / "CMakeLists.txt", "# synthetic configuration source\n")
        self.write(source_manifest, json.dumps(build_llvm.load_lock()))
        configured_abis = []

        class ConfigurationChecked(Exception):
            pass

        def configure_only(argv, **_kwargs):
            if "--build" in argv:
                self.assertEqual(argv[argv.index("--target") + 1], "execapp_llvm")
                raise ConfigurationChecked()
            options = dict(str(value)[2:].split("=", 1) for value in argv if str(value).startswith("-D"))
            configured_abis.append(options["ANDROID_ABI"])
            self.assertEqual(options["LLVM_ENABLE_PROJECTS"], "lld")
            self.assertEqual(options["LLD_BUILD_TOOLS"], "OFF")
            directory = Path(argv[argv.index("-B") + 1])
            # Model the NDK's prepended -g separately for each CMake language;
            # ASM cannot pick up CMAKE_C_FLAGS or CMAKE_CXX_FLAGS.
            commands = [
                {"file": name, "arguments": ["clang", "-g",
                    *shlex.split(options.get(f"CMAKE_{language}_FLAGS", "")), "-c", name]}
                for language, name in (("C", "support.c"), ("CXX", "support.cpp"),
                                       ("ASM", "blake3_sse2_x86-64_unix.S"))
            ]
            self.write(directory / "compile_commands.json", json.dumps(commands))

        with mock.patch.object(build_llvm, "verify_system_llvm", return_value={}), \
                mock.patch.object(build_llvm, "run", side_effect=configure_only):
            for abi in ("arm64-v8a", "x86_64"):
                with self.subTest(abi=abi), self.assertRaises(ConfigurationChecked):
                    build_llvm.build(source, source_manifest, self.root / (abi + "-install"),
                                     ndk=self.ndk, abi=abi, api=37, host_tools=self.root / "host-llvm",
                                     cmake="cmake", jobs=1)
        self.assertEqual(configured_abis, ["arm64-v8a", "x86_64"])

    def test_host_llvm_is_never_built_from_sources(self):
        with mock.patch.object(build_llvm, "run") as execute:
            with self.assertRaisesRegex(ValueError, "Host LLVM/LLD must use the installed system dependency"):
                build_llvm.build(self.root / "source", self.root / "source.json", self.root / "output",
                                 ndk=None, abi=None, api=37, host_tools=None, cmake="cmake", jobs=1)
            execute.assert_not_called()
        self.assertFalse((self.root / "output").exists())

    def test_llvm_install_rejects_missing_lld_and_different_drivers(self):
        def verify():
            return build_llvm.verify_install(self.llvm_prefix, ndk=self.ndk, abi="arm64-v8a", api=37)
        for field, value in (("lld_version", "17.0.6"), ("lld_drivers", ["ELF", "COFF"])):
            original = self.llvm_manifest[field]
            self.llvm_manifest[field] = value
            self.write(self.llvm_prefix / "llvm-build.json", json.dumps(self.llvm_manifest))
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, field):
                verify()
            self.llvm_manifest[field] = original
        self.llvm_manifest["static_libraries"].remove("lib/liblldELF.a")
        del self.llvm_manifest["library_sha256"]["lib/liblldELF.a"]
        self.write(self.llvm_prefix / "llvm-build.json", json.dumps(self.llvm_manifest))
        with self.assertRaisesRegex(ValueError, "missing embedded LLD"):
            verify()

    def test_llvm_installed_headers_are_self_contained(self):
        installed = self.root / "installed-headers"
        source = self.root / "source/lld/Common/Driver.h"
        self.write(source, "// original declared source bytes\n")
        self.write(installed / "llvm/Config/llvm-config.h", "// installed generated configuration\n")
        driver = installed / "lld/Common/Driver.h"
        driver.parent.mkdir(parents=True)
        driver.symlink_to(source)
        build_llvm.materialize_installed_headers(installed)
        self.assertFalse(driver.is_symlink())
        self.assertEqual(driver.read_text(), source.read_text())
        self.assertEqual((installed / "llvm/Config/llvm-config.h").read_text(),
                         "// installed generated configuration\n")
        source.unlink()
        self.assertEqual(driver.read_text(), "// original declared source bytes\n")
        driver.unlink()
        driver.symlink_to(source)
        with self.assertRaisesRegex(ValueError, "Unsupported installed LLVM header symlink"):
            build_llvm.materialize_installed_headers(installed)

    def test_all_bootstrap_sources_link_compilers_and_ir_only_before_exec(self):
        project = self.root / "project"
        backend = project / "src/platform/android17"
        for name in ("bootstrap/bootstrap.cpp", "bootstrap/discovery.cpp", "common/common.cpp", "runtime/main.cpp",
                     "common/parcel_program.cpp", "common/framework_layouts.cpp", "common/parcel_wire.cpp"):
            self.write(backend / name, "// compile command fixture\n")
        for name in ("src/sdk/graphics/canvas.cpp", "src/platform/ndk/hardware_buffer.cpp", "examples/demo/main.cpp"):
            self.write(project / name, "// compile command fixture\n")
        stage = self.root / "stage"
        generated = self.root / "generated"
        tools = {"clang++": self.root / "clang++", "sysroot": self.root / "sysroot",
                 "aidl_cpp_headers": self.root / "aidl", "lief_include": self.prefix / "include",
                 "lief_library": self.prefix / "lib/libLIEF.a", "readelf": self.root / "absent-readelf",
                 "llvm_include": self.llvm_prefix / "include", "llvm_system_libraries": ["-ldl"],
                 "llvm_libraries": [self.llvm_prefix / "lib/libLLVMCore.a"]}
        commands = []
        with mock.patch.object(build_apk, "run", side_effect=lambda argv, **kwargs: commands.append(argv) or ""):
            build_apk.compile_native(project, stage, {"abi": "arm64-v8a", "native_api": 37},
                                     tools, {}, generated, [], 1, 1, 1)
        self.assertEqual(len(commands), 6)
        embed = commands[-3]
        self.assertEqual(embed[1], project / "tools/embed_native_link_stub.py")
        self.assertEqual(embed[embed.index("--input") + 1],
                         tools["sysroot"] / "usr/lib/aarch64-linux-android/37/libbinder_ndk.so")
        embedded_source = embed[embed.index("--output") + 1]
        bootstrap, native = commands[-2:]
        for command in commands[:-3] + commands[-2:]:
            self.assertIn("-std=c++23", command)
        for command in commands[:-3]:
            self.assertIn("-I" + str(project / "include"), command)
            self.assertNotIn("-I" + str(backend), command)
            self.assertNotIn("-I" + str(backend / "protocol"), command)
            self.assertNotIn("-I" + str(generated / "include"), command)
            self.assertIn("-c", command)
            self.assertIn(command[-1], native)
        self.assertIn(backend / "bootstrap/bootstrap.cpp", bootstrap)
        self.assertIn(backend / "bootstrap/discovery.cpp", bootstrap)
        self.assertIn(embedded_source, bootstrap)
        self.assertNotIn(embedded_source, native)
        self.assertIn("-lbinder_ndk", bootstrap)
        self.assertIn(tools["lief_library"], bootstrap)
        self.assertNotIn(tools["lief_library"], native)
        self.assertIn(tools["llvm_libraries"][0], bootstrap)
        self.assertNotIn(tools["llvm_libraries"][0], native)
        for source in ("parcel_program.cpp", "framework_layouts.cpp"):
            self.assertIn(backend / "common" / source, bootstrap)
            self.assertNotIn(backend / "common" / source, native)
        self.assertIn(backend / "common/parcel_wire.cpp", native)
        self.assertIn("-fPIC", bootstrap)
        self.assertIn("-pie", native)
        self.assertIn("-Wl,--gc-sections", bootstrap)
        self.assertLess(bootstrap.index(backend / "bootstrap/discovery.cpp"), bootstrap.index(tools["lief_library"]))

    def test_runtime_binary_gate_rejects_compilers_vm_interpreter_and_stripping(self):
        dynamic = "0x0000000000000001 (NEEDED) Shared library: [libc.so]\n"
        symbols = "Symbol table '.symtab' contains 2 entries:\n 1: 0000 32 FUNC LOCAL DEFAULT 1 execapp::ReadWireValue()\n"
        def audit(dynamic_text=dynamic, symbol_text=symbols):
            with mock.patch.object(build_apk, "run", side_effect=[dynamic_text, symbol_text]):
                return build_apk.verify_runtime_engine(self.root / "libnative_app.so", {"readelf": "readelf"}, {})
        self.assertTrue(audit()["compiler_vm_interpreter_symbols_absent"])
        for name in ("libLLVM.so", "liblldELF.so", "liblldCommon.so", "libLIEF.so", "libwasm3.so"):
            with self.subTest(library=name), self.assertRaisesRegex(ValueError, "compiler/VM libraries"):
                audit(dynamic + " (NEEDED) Shared library: [" + name + "]\n")
        for symbol in ("llvm::IRBuilderBase::clear()", "LIEF::DEX::parse()",
                       "lld::lldMain()", "lld::elf::link()", "execapp::link_native_parcel_elf()",
                       "execapp::validate_native_parcel_elf()", "execapp::embedded_binder_link_stub()",
                       "LLVMInitializeAArch64Target", "lief_parse", "execapp::CompileNativeParcelLayouts()",
                       "execapp::parcel_program::RunProgram()", "execapp::CompileNativeParcel()",
                       "wasm_runtime_instantiate", "m3_Call"):
            with self.subTest(symbol=symbol), self.assertRaisesRegex(ValueError, "interpreter symbols"):
                audit(symbol_text=symbols + " 2: 0010 32 FUNC LOCAL DEFAULT 1 " + symbol + "\n")
        with self.assertRaisesRegex(ValueError, "unstripped"):
            audit(symbol_text="Symbol table '.dynsym' contains 0 entries:\n")

    def test_both_variants_reach_bootstrap_and_include_license_assets(self):
        stage = self.root / "package"
        stage.mkdir()
        libraries = (self.root / "libbootstrap.so", self.root / "libnative_app.so")
        for library in libraries:
            self.write(library, "ELF fixture; native ELF validation is a separate build step\n")
        tools = {name: name for name in ("aapt2", "zipalign", "apksigner")}
        tools["android.jar"] = self.root / "android.jar"
        for debuggable in (True, False):
            output = self.root / ("debug.apk" if debuggable else "release.apk")

            def sdk_command(argv, **kwargs):
                if argv[:2] == ["aapt2", "link"]:
                    with zipfile.ZipFile(argv[argv.index("-o") + 1], "w") as archive:
                        archive.writestr("AndroidManifest.xml", b"compiled manifest fixture")
                elif argv[:2] == ["zipalign", "-f"]:
                    shutil.copyfile(argv[-2], argv[-1])
                elif argv[:2] == ["apksigner", "sign"]:
                    shutil.copyfile(argv[-1], argv[argv.index("--out") + 1])
                elif argv[:2] == ["aapt2", "dump"]:
                    return (f"android:debuggable={'true' if debuggable else 'false'}\n"
                            "android:hasCode=false\nandroid:extractNativeLibs=true\n"
                            "android:minSdkVersion=37\nandroid:targetSdkVersion=37\n")
                return "SDK command fixture\n"

            with mock.patch.object(build_apk, "run", side_effect=sdk_command):
                report = build_apk.package_apk(ROOT, stage, tools, {}, libraries, [], output,
                                               "dev.execapp", debuggable, False, "arm64-v8a")
            self.assertFalse(report["has_wrap_sh"])
            self.assertEqual(report["startup"], "NativeActivity-bootstrap-before-exec")
            with zipfile.ZipFile(output) as archive:
                names = archive.namelist()
                self.assertFalse(any(name.endswith("wrap.sh") or name.endswith(".dex") for name in names))
                self.assertIn("lib/arm64-v8a/libbootstrap.so", names)
                self.assertIn("assets/licenses/LIEF.txt", names)
                self.assertIn("assets/licenses/LLVM.txt", names)
                self.assertIn("assets/licenses/THIRD-PARTY-NOTICE", names)


if __name__ == "__main__":
    unittest.main()
