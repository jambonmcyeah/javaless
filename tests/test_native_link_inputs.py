"""Native installation provenance and real compiler response-token handling."""

import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import native_link_inputs as native_link
import materialize_native_install as materializer
from build_lief import headers_sha256, sha256


class NativeLinkInputsTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="native-link-test-",
                                                      dir=os.environ.get("TEST_TMPDIR"))
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.target = {"kind": "android", "abi": "arm64-v8a", "api": 37,
                       "ndk_revision": "30.0.16248370", "stl": "c++_static"}

    @staticmethod
    def write(path, value):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(value)

    def install(self, kind, relative=None):
        prefix = self.root / (relative or kind)
        lock = self.root / (kind + ".lock.json")
        shutil.copyfile(ROOT / "third_party" / lock.name, lock)
        pin = json.loads(lock.read_text())
        manifest = {"schema_version": 1, "include_directory": "include",
                    "lock_sha256": sha256(lock), "target": dict(self.target)}
        if kind == "llvm":
            self.write(prefix / "include/llvm/Config/llvm-config.h",
                       "#define LLVM_NATIVE_TARGET LLVMInitializeAArch64Target\n")
            self.write(prefix / "include/lld/Common/Driver.h", "// synthetic LLD header\n")
            libraries = ["lib/liblldELF.a", "lib/liblldCommon.a", "lib/libLLVMCore.a", "lib/libLLVMSupport.a"]
            for name in libraries:
                self.write(prefix / name, "synthetic archive checksum fixture " + name)
            manifest.update({"name": "LLVM", "module_version": pin["module_version"],
                             "llvm_version": pin["llvm_version"], "archive_integrity": pin["archive_integrity"],
                             "native_target": "AArch64", "debug_information": False,
                             "lld_version": pin["llvm_version"], "lld_drivers": ["ELF"],
                             "static_libraries": libraries,
                             "library_sha256": {name: sha256(prefix / name) for name in libraries},
                             "system_libraries": ["-ldl", "-lm", "-pthread"]})
        else:
            for name in ("LIEF/config.h", "LIEF/DEX/Parser.hpp", "LIEF/DEX/instructions.hpp"):
                self.write(prefix / "include" / name, "// synthetic installed header\n")
            self.write(prefix / "lib/libLIEF.a", "synthetic archive checksum fixture")
            manifest.update({"name": "LIEF", "version": pin["version"], "commit": pin["commit"],
                             "supported_dex_versions": pin["supported_dex_versions"],
                             "static_library": "lib/libLIEF.a",
                             "static_library_sha256": sha256(prefix / "lib/libLIEF.a")})
        manifest["headers_sha256"] = headers_sha256(prefix / "include")
        self.write(prefix / (kind + "-build.json"), json.dumps(manifest))
        return prefix, lock, manifest

    def verify(self, prefix, lock, kind, **overrides):
        arguments = {"kind": kind, "abi": "arm64-v8a", "api": 37,
                     "ndk_revision": "30.0.16248370", "lock_file": lock, "exec_root": self.root}
        arguments.update(overrides)
        return native_link.link_inputs(prefix, **arguments)

    def save(self, prefix, kind, manifest):
        self.write(prefix / (kind + "-build.json"), json.dumps(manifest))

    def materialized_tree(self, kind):
        logical = Path("bazel-out/k8-fastbuild/bin") / (kind + "_android-install")
        original, lock, _ = self.install(kind, Path("execroot/project") / logical)
        sandbox_root = self.root / "sandbox/processwrapper-sandbox/25/execroot/project"
        sandbox = sandbox_root / logical
        declared = []
        for path in sorted(original.rglob("*")):
            if path.is_file():
                relative = path.relative_to(original)
                target = sandbox / relative
                target.parent.mkdir(parents=True, exist_ok=True)
                target.symlink_to(path)
                declared.append((logical / relative).as_posix())
        return sandbox, lock, sandbox_root, declared

    def llvm_with_stale_source_header(self):
        prefix, lock, sandbox_root, declared = self.materialized_tree("llvm")
        original = (prefix / "llvm-build.json").resolve().parent
        relative = Path("llvm-c/Types.h")
        source_root = sandbox_root / "external/pinned_llvm/src/llvm/include"
        self.write(source_root / relative, "// pinned LLVM public header bytes\n")
        header = original / "include" / relative
        self.write(header, (source_root / relative).read_text())
        manifest = json.loads((original / "llvm-build.json").read_text())
        manifest["headers_sha256"] = headers_sha256(original / "include")
        self.save(original, "llvm", manifest)
        header.unlink()
        header.symlink_to(self.root / "old-workspace/removed-llvm-source" / relative)
        transported = prefix / "include" / relative
        transported.parent.mkdir(parents=True, exist_ok=True)
        transported.symlink_to(header)
        declared.append(transported.relative_to(sandbox_root).as_posix())
        source_manifest = sandbox_root / "external/pinned_llvm/source.json"
        self.write(source_manifest, lock.read_text())
        output = sandbox_root / "bazel-out/k8-fastbuild/bin/llvm_materialized-install"
        arguments = dict(source_include_root=source_root, source_manifest=source_manifest,
                         lock_file=lock, declared_inputs=declared,
                         declared_source_inputs=[(source_root / relative).relative_to(sandbox_root).as_posix()],
                         abi="arm64-v8a", api=37, ndk_revision="30.0.16248370", exec_root=sandbox_root)
        return prefix, output, arguments

    def test_verified_libraries_keep_group_order_system_flags_and_relative_paths(self):
        for kind in ("llvm", "lief"):
            with self.subTest(kind=kind):
                prefix, lock, _ = self.install(kind)
                flags, evidence = self.verify(prefix, lock, kind)
                self.assertEqual(flags[0], "-Wl,--start-group")
                end = flags.index("-Wl,--end-group")
                self.assertEqual(flags[1:end], evidence["static_libraries"])
                self.assertTrue(all(path.startswith("./") and not Path(path).is_absolute()
                                    for path in flags[1:end]))
                self.assertEqual(flags[end + 1:], ["-ldl", "-lm", "-pthread"] if kind == "llvm" else [])
                self.assertEqual(evidence["manifest_sha256"], sha256(prefix / (kind + "-build.json")))

    def test_wrong_abi_api_ndk_host_target_and_source_lock_are_rejected(self):
        prefix, lock, manifest = self.install("llvm")
        for overrides in ({"abi": "x86_64"}, {"api": 36}, {"ndk_revision": "29.0.12345678"}):
            with self.subTest(overrides=overrides), self.assertRaises(ValueError):
                self.verify(prefix, lock, "llvm", **overrides)
        manifest["target"]["kind"] = "host"
        self.save(prefix, "llvm", manifest)
        with self.assertRaisesRegex(ValueError, "target"):
            self.verify(prefix, lock, "llvm")
        manifest["target"] = dict(self.target)
        manifest["lock_sha256"] = "0" * 64
        self.save(prefix, "llvm", manifest)
        with self.assertRaisesRegex(ValueError, "lock_sha256"):
            self.verify(prefix, lock, "llvm")

    def test_lld_elf_driver_version_headers_and_archive_set_are_required(self):
        prefix, lock, original = self.install("llvm")
        for mutation in ("version", "driver", "archive", "extra-driver"):
            manifest = json.loads(json.dumps(original))
            if mutation == "version":
                manifest["lld_version"] = "17.0.6"
            elif mutation == "driver":
                manifest["lld_drivers"] = ["ELF", "COFF"]
            elif mutation == "archive":
                manifest["static_libraries"].remove("lib/liblldELF.a")
                del manifest["library_sha256"]["lib/liblldELF.a"]
            else:
                name = "lib/liblldCOFF.a"
                self.write(prefix / name, "unrequested driver")
                manifest["static_libraries"].append(name)
                manifest["library_sha256"][name] = sha256(prefix / name)
            self.save(prefix, "llvm", manifest)
            with self.subTest(mutation=mutation), self.assertRaises(ValueError):
                self.verify(prefix, lock, "llvm")
        self.save(prefix, "llvm", original)
        (prefix / "include/lld/Common/Driver.h").unlink()
        with self.assertRaisesRegex(ValueError, "installed input"):
            self.verify(prefix, lock, "llvm")

    def test_changed_archive_and_header_bytes_fail(self):
        prefix, lock, _ = self.install("lief")
        for name, reason in (("lib/libLIEF.a", "archive checksum"), ("include/LIEF/config.h", "header checksums")):
            path = prefix / name
            original = path.read_bytes()
            path.write_bytes(original + b"changed")
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, reason):
                self.verify(prefix, lock, "lief")
            path.write_bytes(original)

    def test_library_path_escape_duplicate_and_unexpected_system_flags_fail(self):
        prefix, lock, original = self.install("llvm")
        for mutation in ("path", "duplicate", "flags"):
            manifest = json.loads(json.dumps(original))
            if mutation == "path":
                manifest["static_libraries"] = ["../outside.a"]
                manifest["library_sha256"] = {"../outside.a": "0" * 64}
            elif mutation == "duplicate":
                manifest["static_libraries"].append(manifest["static_libraries"][0])
            else:
                manifest["system_libraries"] = ["-Wl,-o,unexpected-output"]
            self.save(prefix, "llvm", manifest)
            with self.subTest(mutation=mutation), self.assertRaises(ValueError):
                self.verify(prefix, lock, "llvm")

    def test_same_hash_external_symlink_cannot_satisfy_declared_tree(self):
        prefix, lock, manifest = self.install("lief")
        library = prefix / "lib/libLIEF.a"
        external = self.root / "external.a"
        external.write_bytes(library.read_bytes())
        library.unlink()
        library.symlink_to(external)
        with self.assertRaisesRegex(ValueError, "escapes"):
            self.verify(prefix, lock, "lief")
        library.unlink()
        library.write_bytes(external.read_bytes())
        header = prefix / "include/LIEF/config.h"
        outside_header = self.root / "outside.h"
        outside_header.write_bytes(header.read_bytes())
        header.unlink()
        header.symlink_to(outside_header)
        self.assertEqual(headers_sha256(prefix / "include"), manifest["headers_sha256"])
        with self.assertRaisesRegex(ValueError, "escapes"):
            self.verify(prefix, lock, "lief")

    def test_bazel_declared_tree_allows_per_file_sandbox_materialization(self):
        for kind in ("llvm", "lief"):
            with self.subTest(kind=kind):
                prefix, lock, sandbox_root, declared = self.materialized_tree(kind)
                self.assertFalse(prefix.is_symlink())
                self.assertTrue((prefix / (kind + "-build.json")).is_symlink())
                with self.assertRaisesRegex(ValueError, "escapes"):
                    self.verify(prefix, lock, kind, exec_root=sandbox_root)
                flags, evidence = self.verify(prefix, lock, kind, exec_root=sandbox_root,
                                              declared_inputs=declared)
                self.assertTrue(evidence["static_libraries"])
                self.assertIn("-Wl,--start-group", flags)
                self.assertTrue(all(path.startswith("./bazel-out/")
                                    for path in evidence["static_libraries"]))

    def test_materialized_tree_rejects_undeclared_or_mixed_origin_files(self):
        prefix, lock, sandbox_root, declared = self.materialized_tree("lief")
        header = "include/LIEF/config.h"
        with self.assertRaisesRegex(ValueError, "not a declared tree member"):
            self.verify(prefix, lock, "lief", exec_root=sandbox_root,
                        declared_inputs=[path for path in declared if not path.endswith("/" + header)])
        for relative in ("lib/libLIEF.a", header):
            path = prefix / relative
            original = path.readlink()
            external = self.root / (path.name + ".outside")
            external.write_bytes(path.read_bytes())
            path.unlink()
            path.symlink_to(external)
            with self.subTest(relative=relative), self.assertRaisesRegex(ValueError, "escapes"):
                self.verify(prefix, lock, "lief", exec_root=sandbox_root, declared_inputs=declared)
            path.unlink()
            path.symlink_to(original)

    def test_llvm_materializer_reconstructs_stale_links_from_declared_pinned_headers(self):
        prefix, output, arguments = self.llvm_with_stale_source_header()
        self.assertFalse((prefix / "include/llvm-c/Types.h").exists())
        report = materializer.materialize(prefix, output, **arguments)
        self.assertEqual(report["reconstructed_source_headers"], 1)
        self.assertTrue(report["original_manifest_preserved"])
        self.assertTrue(report["regular_files_only"])
        self.assertFalse(any(path.is_symlink() for path in output.rglob("*")))
        self.assertEqual((output / "include/llvm-c/Types.h").read_bytes(),
                         (arguments["source_include_root"] / "llvm-c/Types.h").read_bytes())
        self.verify(output, arguments["lock_file"], "llvm", exec_root=arguments["exec_root"])

    def test_llvm_materializer_rejects_changed_source_bytes(self):
        prefix, output, arguments = self.llvm_with_stale_source_header()
        (arguments["source_include_root"] / "llvm-c/Types.h").write_text("changed source header")
        with self.assertRaisesRegex(ValueError, "header checksums"):
            materializer.materialize(prefix, output, **arguments)

    def test_llvm_materializer_preserves_generated_header_over_source_overlay(self):
        prefix, output, arguments = self.llvm_with_stale_source_header()
        relative = Path("llvm/Config/llvm-config.h")
        overlay = arguments["source_include_root"] / relative
        self.write(overlay, "// Bazel overlay differs from the installed Android configuration\n")
        arguments["declared_source_inputs"].append(overlay.relative_to(arguments["exec_root"]).as_posix())
        expected = (prefix / "include" / relative).read_bytes()
        report = materializer.materialize(prefix, output, **arguments)
        self.assertEqual(report["reconstructed_source_headers"], 1)
        self.assertEqual((output / "include" / relative).read_bytes(), expected)

    def test_llvm_materializer_cannot_reconstruct_an_undeclared_source_header(self):
        prefix, output, arguments = self.llvm_with_stale_source_header()
        unrelated = arguments["source_include_root"] / "llvm-c/Unrelated.h"
        self.write(unrelated, "// different declared source file\n")
        arguments["declared_source_inputs"] = [unrelated.relative_to(arguments["exec_root"]).as_posix()]
        with self.assertRaisesRegex(ValueError, "missing or invalid installed input"):
            materializer.materialize(prefix, output, **arguments)

    def test_response_quotes_spaces_backslashes_and_both_quote_types(self):
        prefix, lock, _ = self.install("lief", 'tree with spaces, "quotes" and \'apostrophe\\backslash')
        flags, evidence = self.verify(prefix, lock, "lief")
        response, metadata = self.root / "link.rsp", self.root / "link.json"
        native_link.write_outputs(response, metadata, flags, evidence)
        self.assertEqual(shlex.split(response.read_text()), flags)
        self.assertEqual(json.loads(metadata.read_text())["arguments"], flags)
        for value in ("", "line\nbreak", "nul\0byte", "tab\tname"):
            with self.subTest(value=value), self.assertRaises(ValueError):
                native_link.response_argument(value)

    def test_real_compiler_accepts_response_path_escaping(self):
        compiler = shutil.which("clang++") or shutil.which("c++")
        archiver = shutil.which("ar")
        if not compiler or not archiver:
            self.skipTest("a host C++ compiler and ar are needed for the response-format check")
        prefix, lock, manifest = self.install("lief", 'objects with spaces "and quotes" \\ slash')
        self.write(self.root / "value.cpp", "int response_fixture() { return 37; }\n")
        self.write(self.root / "main.cpp", "int response_fixture(); int main() { return response_fixture() != 37; }\n")
        environment = dict(os.environ, TMPDIR=str(self.root))
        subprocess.run([compiler, "-std=c++23", "-c", "value.cpp", "-o", "value.o"],
                       cwd=self.root, env=environment, check=True, capture_output=True)
        library = prefix / "lib/libLIEF.a"
        library.unlink()
        subprocess.run([archiver, "rcs", str(library), "value.o"], cwd=self.root, check=True, capture_output=True)
        manifest["static_library_sha256"] = sha256(library)
        self.save(prefix, "lief", manifest)
        flags, evidence = self.verify(prefix, lock, "lief")
        native_link.write_outputs(self.root / "link response.rsp", self.root / "link.json", flags, evidence)
        subprocess.run([compiler, "-std=c++23", "main.cpp", "@link response.rsp", "-o", "linked"],
                       cwd=self.root, env=environment, check=True, capture_output=True)
        subprocess.run([str(self.root / "linked")], cwd=self.root, check=True, capture_output=True)


if __name__ == "__main__":
    unittest.main()
