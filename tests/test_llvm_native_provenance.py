"""Behavior checks for native LLVM archive/source/toolchain provenance."""

from __future__ import annotations

import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("record_llvm_native", ROOT / "tools/record_llvm_native.py")
assert SPEC is not None and SPEC.loader is not None
RECORDER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(RECORDER)


class NativeLlvmProvenanceTest(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.lock = {"module": "llvm-project", "module_version": "17.0.4.bcr.1",
                     "llvm_version": "17.0.4", "archive_integrity": "sha256-fixture"}
        self.source = {**self.lock, "target": "AArch64", "build_system": "bazel-native"}
        self.host = {"origin": "system", "llvm_version": "17.0.6", "tablegen_version": "17.0.6"}
        self.config = {"abi": "arm64-v8a", "native_api": 37}
        self.archive = self.root / "libELF.pic.a"
        # A synthetic checksum fixture, never linked or presented as real LLVM.
        self.archive.write_bytes(b"!<arch>\nsynthetic archive hash fixture\n")
        self.properties = self.root / "source.properties"
        self.properties.write_text("Pkg.Revision = 30.0.16248370\n")
        self.plan = {"schema_version": 1, "target": {"abi": "arm64-v8a", "api": 37, "backend": "AArch64"},
                     "libraries": [str(self.archive)], "link_flags": ["-ldl"],
                     "ndk_properties": str(self.properties)}
        for key, value in (("source_lock", self.lock), ("source_manifest", self.source),
                           ("host_manifest", self.host), ("toolchain_config", self.config)):
            self.plan[key] = str(self.root / (key + ".json"))
            self.write(key, value)
        self.output = self.root / "llvm-build.json"

    def write(self, key: str, value: dict) -> None:
        Path(self.plan[key]).write_text(json.dumps(value))

    def run_record(self) -> None:
        plan_path = self.root / "plan.json"
        plan_path.write_text(json.dumps(self.plan))
        RECORDER.record(plan_path, self.output)

    def test_records_exact_native_inputs_and_separate_system_tools(self) -> None:
        self.run_record()
        result = json.loads(self.output.read_text())
        self.assertEqual(result["build_system"], "bazel_native")
        self.assertEqual(result["llvm_version"], "17.0.4")
        self.assertEqual(result["host_tools"]["llvm_version"], "17.0.6")
        self.assertFalse(result["host_tools"]["source_build"])
        self.assertEqual(result["target"]["ndk_revision"], "30.0.16248370")
        self.assertEqual(result["library_sha256"][str(self.archive)],
                         hashlib.sha256(self.archive.read_bytes()).hexdigest())

    def test_rejects_wrong_source_pin(self) -> None:
        self.source["llvm_version"] = "18.0.0"
        self.write("source_manifest", self.source)
        with self.assertRaisesRegex(ValueError, "source does not match"):
            self.run_record()
        self.assertFalse(self.output.exists())

    def test_rejects_wrong_backend(self) -> None:
        self.source["target"] = "X86"
        self.write("source_manifest", self.source)
        with self.assertRaisesRegex(ValueError, "backend selection"):
            self.run_record()

    def test_rejects_wrong_android_toolchain(self) -> None:
        self.config["abi"] = "x86_64"
        self.write("toolchain_config", self.config)
        with self.assertRaisesRegex(ValueError, "toolchain does not match"):
            self.run_record()

    def test_rejects_missing_ndk_identity(self) -> None:
        self.properties.write_text("Pkg.Desc = synthetic fixture\n")
        with self.assertRaisesRegex(ValueError, "package revision"):
            self.run_record()

    def test_rejects_unrelated_host_tablegen(self) -> None:
        self.host["tablegen_version"] = "18.1.0"
        self.write("host_manifest", self.host)
        with self.assertRaisesRegex(ValueError, "TableGen version differs"):
            self.run_record()

    def test_rejects_nonarchive_and_duplicate_link_inputs(self) -> None:
        self.archive.write_bytes(b"not an archive")
        with self.assertRaisesRegex(ValueError, "static archive"):
            self.run_record()
        self.plan["libraries"].append(str(self.archive))
        with self.assertRaisesRegex(ValueError, "repeated"):
            self.run_record()


if __name__ == "__main__":
    unittest.main()
