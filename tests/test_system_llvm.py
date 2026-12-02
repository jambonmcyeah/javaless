"""Host LLVM provenance and relocation checks; fixture bytes are not real LLVM."""

from __future__ import annotations

import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).absolute().parents[1] / "tools"))
import system_llvm


class SystemLlvmTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.installed = self.root / "installed"
        self.prefix = self.root / "declared"
        self.version = "17.0.6"
        header = self.installed / "headers/llvm/Config/llvm-config.h"
        header.parent.mkdir(parents=True)
        header.write_text("#define LLVM_VERSION_MAJOR 17\n")
        (self.installed / "include").mkdir()
        (self.installed / "include/llvm").symlink_to(self.installed / "headers/llvm")
        (self.installed / "lib").mkdir()
        (self.installed / "lib/libLLVM-17.so.1").write_bytes(b"synthetic shared-library checksum fixture")
        (self.installed / "lib/libLLVM-17.so").symlink_to("libLLVM-17.so.1")
        for relative in system_llvm.LLD_LIBRARIES:
            (self.installed / relative).write_bytes(b"synthetic LLD archive checksum fixture")
        driver = self.installed / "include/lld/Common/Driver.h"
        driver.parent.mkdir(parents=True)
        driver.write_text("// synthetic installed LLD public header\n")
        (self.installed / "bin").mkdir()
        self.write_tools()
        probe = mock.patch.object(system_llvm, "probe_lld", return_value=(self.version, "LLD " + self.version))
        self.probe = probe.start()
        self.addCleanup(probe.stop)

    def write_tools(self, *, tblgen_version: str | None = None):
        config = self.installed / "bin/llvm-config"
        values = {"--version": self.version, "--prefix": str(self.installed),
                  "--includedir": str(self.installed / "include"),
                  "--cppflags": "-I" + str(self.installed / "include") + " -D_GNU_SOURCE -D__STDC_CONSTANT_MACROS",
                  "--host-target": "x86_64-unknown-linux-gnu",
                  "--bindir": str(self.installed / "bin"), "--libfiles": str(self.installed / "lib/libLLVM-17.so"),
                  "--system-libs": ""}
        config.write_text(f"#!{sys.executable}\nimport sys\nvalues={values!r}\n"
                          "print(next(values[value] for value in sys.argv[1:] if value in values))\n")
        config.chmod(0o755)
        tblgen = self.installed / "bin/llvm-tblgen"
        tblgen.write_text(f"#!{sys.executable}\nprint('LLVM version {tblgen_version or self.version}')\n")
        tblgen.chmod(0o755)

    def configure(self):
        return system_llvm.configure(self.installed / "bin/llvm-config", self.prefix)

    def test_truthful_system_version_and_relocatable_queries(self):
        metadata = self.configure()
        self.assertEqual(metadata["llvm_version"], "17.0.6")
        manifest = system_llvm.verify_install(self.prefix)
        self.assertEqual(manifest["origin"], "system")
        self.assertNotIn("module_version", manifest)
        self.assertEqual(manifest["tablegen_version"], "17.0.6")
        self.assertEqual(manifest["lld_version"], "17.0.6")
        self.assertEqual(manifest["lld_drivers"], ["ELF"])
        self.assertEqual(manifest["lld_static_libraries"], list(system_llvm.LLD_LIBRARIES))
        self.assertEqual(manifest["lld_system_libraries"], ["-lz", "-lzstd"])
        relocated = self.root / "relocated"
        self.prefix.rename(relocated)
        result = subprocess.check_output([str(relocated / "bin/llvm-config"), "--includedir", "--link-shared",
                                          "--libs", "core", "codegen", "nativecodegen", "object"], text=True)
        self.assertEqual(result.splitlines(), [str(relocated / "include"), str(relocated / "lib/libLLVM-17.so")])
        self.assertTrue((relocated / "lib/libLLVM-17.so.1").is_file())
        self.assertTrue((relocated / "lib/liblldELF.a").is_file())
        flags = subprocess.check_output([str(relocated / "bin/llvm-config"), "--cppflags", "--host-target"], text=True)
        self.assertEqual(flags.splitlines(), ["-I" + str(relocated / "include") + " -D_GNU_SOURCE -D__STDC_CONSTANT_MACROS",
                                             "x86_64-unknown-linux-gnu"])

    def test_rejects_wrong_major_and_mixed_tools(self):
        self.version = "18.1.8"
        self.write_tools()
        with self.assertRaisesRegex(ValueError, "must be LLVM 17"):
            self.configure()
        self.version = "17.0.6"
        self.write_tools(tblgen_version="17.0.4")
        with self.assertRaisesRegex(ValueError, "versions differ"):
            self.configure()

    def test_detects_library_tool_and_header_changes(self):
        self.configure()
        for relative in ("lib/libLLVM-17.so.1", "lib/liblldELF.a", "bin/llvm-tblgen",
                         "headers/llvm/Config/llvm-config.h", "include/lld/Common/Driver.h"):
            path = self.installed / relative
            original = path.read_bytes()
            path.write_bytes(original + b"changed")
            with self.assertRaisesRegex(ValueError, "checksum changed"):
                system_llvm.verify_install(self.prefix)
            path.write_bytes(original)
        system_llvm.verify_install(self.prefix)

    def test_rejects_missing_shared_library_and_escaping_manifest(self):
        self.configure()
        manifest_path = self.prefix / "llvm-system.json"
        manifest = json.loads(manifest_path.read_text())
        manifest["library_sha256"]["../outside.so"] = "0" * 64
        manifest_path.write_text(json.dumps(manifest))
        with self.assertRaisesRegex(ValueError, "Invalid system LLVM input path"):
            system_llvm.verify_install(self.prefix)
        manifest["library_sha256"] = {relative: manifest["library_sha256"][relative]
                                       for relative in system_llvm.LLD_LIBRARIES}
        manifest_path.write_text(json.dumps(manifest))
        with self.assertRaisesRegex(ValueError, "Missing system LLVM shared library"):
            system_llvm.verify_install(self.prefix)

    def test_rejects_missing_lld_and_mixed_lld_version(self):
        self.probe.return_value = ("17.0.4", "LLD 17.0.4")
        with self.assertRaisesRegex(ValueError, "LLVM and LLD versions differ"):
            self.configure()
        self.probe.return_value = (self.version, "LLD " + self.version)
        (self.installed / "lib/liblldCommon.a").unlink()
        with self.assertRaisesRegex(ValueError, "matching liblld-17-dev"):
            self.configure()

    def test_rejects_lld_manifest_changes_and_unapproved_drivers(self):
        self.configure()
        path = self.prefix / "llvm-system.json"
        original = json.loads(path.read_text())
        for change, message in (({"lld_version": "17.0.4"}, "version or embedded driver"),
                                ({"lld_drivers": ["ELF", "Wasm"]}, "embedded driver"),
                                ({"lld_static_libraries": ["lib/liblldCommon.a"]}, "library checksums"),
                                ({"lld_system_libraries": ["-lunknown"]}, "compression library")):
            with self.subTest(change=change):
                path.write_text(json.dumps(original | change))
                with self.assertRaisesRegex(ValueError, message):
                    system_llvm.verify_install(self.prefix)


if __name__ == "__main__":
    unittest.main()
