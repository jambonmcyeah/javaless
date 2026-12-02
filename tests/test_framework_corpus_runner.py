"""Corpus runner ZIP boundaries and failure reporting, without loading LLVM."""

from dataclasses import replace
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
import warnings
import zipfile


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
SPEC = importlib.util.spec_from_file_location("framework_corpus_tool", ROOT / "tools/test_framework_corpus.py")
corpus = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = corpus
SPEC.loader.exec_module(corpus)


class FrameworkCorpusTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="javaless-corpus-test-",
                                                      dir=os.environ.get("TEST_TMPDIR"))
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.jar = self.root / "framework.jar"

    def archive(self, entries, compression=zipfile.ZIP_DEFLATED):
        with warnings.catch_warnings(), zipfile.ZipFile(self.jar, "w", compression=compression) as archive:
            warnings.simplefilter("ignore", UserWarning)
            for name, contents in entries:
                archive.writestr(name, contents)

    def test_only_root_dex_is_extracted_in_numeric_order_with_hashes(self):
        self.archive([("classes10.dex", b"ten"), ("classes2.dex", b"two"),
                      ("classes.dex", b"primary"), ("../outside.dex", b"escape"),
                      ("/classes3.dex", b"absolute"), ("nested/classes4.dex", b"nested")])
        evidence = {}
        paths = corpus.extract_dex(self.jar, self.root / "dex", evidence)
        self.assertEqual([p.name for p in paths], ["classes.dex", "classes2.dex", "classes10.dex"])
        self.assertEqual(evidence["jar"]["sha256"], hashlib.sha256(self.jar.read_bytes()).hexdigest())
        self.assertEqual(evidence["dex"][0]["sha256"], hashlib.sha256(b"primary").hexdigest())
        self.assertEqual(sorted(p.name for p in (self.root / "dex").iterdir()),
                         ["classes.dex", "classes10.dex", "classes2.dex"])
        self.assertFalse((self.root / "outside.dex").exists())

    def test_duplicate_and_ambiguous_primary_dex_are_rejected_before_writes(self):
        for entries in ([('classes.dex', b'a'), ('classes.dex', b'b')],
                        [('classes.dex', b'a'), ('classes1.dex', b'b')]):
            with self.subTest(entries=entries):
                self.archive(entries)
                with self.assertRaises(ValueError):
                    corpus.extract_dex(self.jar, self.root / "dex", {})
                self.assertFalse((self.root / "dex").exists())

    def test_symlink_dex_is_rejected(self):
        entry = zipfile.ZipInfo("classes.dex")
        entry.create_system = 3
        entry.external_attr = (stat.S_IFLNK | 0o777) << 16
        self.archive([(entry, b"../outside")])
        with self.assertRaisesRegex(ValueError, "regular file"):
            corpus.extract_dex(self.jar, self.root / "dex", {})

    def test_compressed_payload_and_aggregate_limits_are_enforced(self):
        self.archive([("classes.dex", b"0" * 10000), ("classes2.dex", b"0" * 10000)])
        for changes in ({"jar_bytes": 1}, {"archive_entries": 1}, {"dex_count": 1},
                        {"dex_bytes": 100}, {"total_dex_bytes": 15000}):
            with self.subTest(changes=changes), self.assertRaisesRegex(ValueError, "limit"):
                corpus.extract_dex(self.jar, self.root / "dex", {}, replace(corpus.Limits(), **changes))

    def test_nested_or_empty_framework_is_not_a_valid_dex_corpus_input(self):
        for entries in ([], [("nested/classes.dex", b"nested")], [("classes2.dex", b"second")]):
            with self.subTest(entries=entries):
                self.archive(entries)
                with self.assertRaisesRegex(ValueError, "root classes.dex"):
                    corpus.extract_dex(self.jar, self.root / "dex", {})

    def test_crc_corruption_is_reported(self):
        self.archive([("classes.dex", b"unchanged-data")], compression=zipfile.ZIP_STORED)
        original = self.jar.read_bytes()
        self.jar.write_bytes(original.replace(b"unchanged-data", b"corrupted-data", 1))
        with self.assertRaises(zipfile.BadZipFile):
            corpus.extract_dex(self.jar, self.root / "dex", {})

    def test_missing_fixture_is_a_visible_failure(self):
        result = corpus.inspect_fixture(Path("unused"), "missing", self.jar, self.root / "dex", 1, "17.0.6")
        self.assertEqual(result["status"], "failed")
        self.assertIn("error", result)

    def test_manifest_resolves_local_fixture_and_rejects_escape(self):
        self.archive([("classes.dex", b"fixture")])
        manifest = self.root / "manifest.json"
        entry = {"label": "fixture", "path": "framework.jar", "api_level": 37,
                 "bytes": self.jar.stat().st_size, "sha256": corpus.sha256(self.jar)}
        manifest.write_text(json.dumps({"schema_version": 1, "fixtures": [entry]}))
        loaded = corpus.load_manifest(manifest)
        self.assertEqual(loaded[0][:2], ("fixture", self.jar.resolve()))
        for outside in ("../framework.jar", str(self.jar.resolve())):
            with self.subTest(path=outside):
                entry["path"] = outside
                manifest.write_text(json.dumps({"schema_version": 1, "fixtures": [entry]}))
                with self.assertRaisesRegex(ValueError, "leaves"):
                    corpus.load_manifest(manifest)

    def test_manifest_hash_mismatch_prevents_native_probe(self):
        self.archive([("classes.dex", b"fixture")])
        expected = {"bytes": self.jar.stat().st_size, "sha256": "0" * 64, "api_level": 37}
        with mock.patch.object(corpus.subprocess, "run") as native_probe:
            result = corpus.inspect_fixture(Path("unused"), "changed", self.jar, self.root / "dex",
                                            1, "17.0.6", expected)
        native_probe.assert_not_called()
        self.assertEqual(result["status"], "failed")
        self.assertIn("pinned manifest", result["error"])

    @staticmethod
    def inspection():
        return {"schema_version": 1, "status": "passed", "llvm_header_version": "17.0.6",
                "host_only": True, "synthetic_static_gate_default": False,
                "synthetic_static_primitive_default": 0,
                "synthetic_profile": corpus.synthetic_profile(),
                "synthetic_overrides_used": {"static_fields": [], "reference_types": [], "class_loaders": []},
                "real_parcel_execution": False, "device_writer_oracle": False,
                "android_arm64_device_validation": False, "framework_method_execution": False,
                "readers": [{"native_emitted": True, "rx_mapped": True, "executed": False}] * 2}

    def vendor_manifest(self):
        self.archive([("classes.dex", b"framework fixture")])
        companion = self.root / "vendor.jar"
        with zipfile.ZipFile(companion, "w") as archive:
            archive.writestr("classes.dex", b"vendor fixture")
        def entry(path):
            return {"path": path.name, "bytes": path.stat().st_size,
                    "sha256": corpus.sha256(path), "api_level": 37}
        profile = {"static_fields": {"Ltest/App;->ENABLED:Z": 1},
                   "reference_types": {"Ltest/App;->extension:Ltest/Base;": "Ltest/Vendor;"},
                   "class_loaders": {"Ltest/Vendor;": None}}
        method = "Ltest/Vendor;->read(Landroid/os/Parcel;)V"
        fixture = {**entry(self.jar), "label": "fixture", "companions": [entry(companion)],
                   "scenarios": [{"name": "default-zero"}, {"name": "enabled", "profile": profile,
                                                            "required_source_methods": [method]}]}
        manifest = self.root / "manifest.json"
        manifest.write_text(json.dumps({"schema_version": 2, "fixtures": [fixture]}))
        return manifest, companion, method

    def test_companion_archives_and_explicit_scenarios_are_verified_and_exercised(self):
        manifest, _, method = self.vendor_manifest()
        cases = corpus.load_manifest(manifest)
        self.assertEqual([case[0] for case in cases], ["fixture", "fixture@enabled"])
        label, jar, expected = cases[1]
        inspection = self.inspection()
        inspection["synthetic_profile"] = expected["_profile"]
        inspection["synthetic_overrides_used"] = {
            category: sorted(expected["_profile"][category])
            for category in ("static_fields", "reference_types", "class_loaders")}
        inspection["readers"][0]["source_methods"] = [method + " [source=vendor.jar/classes.dex]"]
        completed = subprocess.CompletedProcess([], 0, json.dumps(inspection), "")
        with mock.patch.object(corpus.subprocess, "run", return_value=completed) as native:
            result = corpus.inspect_fixture(Path("unused"), label, jar, self.root / "dex", 1, "17.0.6", expected)
        self.assertEqual(result["status"], "passed", result)
        self.assertTrue(result["manifest_verified"])
        self.assertTrue(result["companion_archives"][0]["manifest_verified"])
        self.assertEqual(result["required_source_methods_verified"], [method])
        inputs = native.call_args.args[0]
        self.assertIn("--profile", inputs)
        self.assertEqual(len([path for path in inputs if path.endswith("classes.dex")]), 2)

    def test_changed_companion_cannot_reach_native_analysis(self):
        manifest, companion, _ = self.vendor_manifest()
        case = corpus.load_manifest(manifest)[1]
        with zipfile.ZipFile(companion, "w") as archive:
            archive.writestr("classes.dex", b"changed vendor fixture")
        with mock.patch.object(corpus.subprocess, "run") as native:
            result = corpus.inspect_fixture(Path("unused"), case[0], case[1], self.root / "dex", 1, "17.0.6", case[2])
        native.assert_not_called()
        self.assertEqual(result["status"], "failed")
        self.assertIn("pinned manifest", result["error"])

    def test_enabled_scenario_cannot_pass_if_its_override_or_vendor_method_is_unused(self):
        manifest, _, method = self.vendor_manifest()
        label, jar, expected = corpus.load_manifest(manifest)[1]
        for absent in ("override", "method"):
            inspection = self.inspection()
            inspection["synthetic_profile"] = expected["_profile"]
            inspection["synthetic_overrides_used"] = {
                category: sorted(expected["_profile"][category])
                for category in ("static_fields", "reference_types", "class_loaders")}
            if absent == "override":
                inspection["synthetic_overrides_used"]["static_fields"] = []
                inspection["readers"][0]["source_methods"] = [method + " [source=fixture]"]
            completed = subprocess.CompletedProcess([], 0, json.dumps(inspection), "")
            with self.subTest(absent=absent), mock.patch.object(corpus.subprocess, "run", return_value=completed):
                result = corpus.inspect_fixture(Path("unused"), label, jar, self.root / absent, 1, "17.0.6", expected)
                self.assertEqual(result["status"], "failed")
                self.assertIn("did not", result["error"])

    def test_profiles_reject_non_integer_gates_and_non_object_receiver_types(self):
        for profile in ({"static_fields": {"Ltest/App;->ENABLED:Z": 2}},
                        {"static_fields": {"Ltest/App;->ENABLED:Z": True}},
                        {"reference_types": {"Ltest/App;->field:I": "Ltest/Other;"}},
                        {"class_loaders": {"Ltest/App;": 42}},
                        {"execute_framework_methods": True}):
            with self.subTest(profile=profile), self.assertRaises(ValueError):
                corpus.synthetic_profile(profile)

    def test_failed_codegen_retains_native_diagnostics_and_failure_status(self):
        self.archive([("classes.dex", b"fixture")])
        inspection = self.inspection()
        inspection["status"] = "failed"
        inspection["readers"][0] = {"native_emitted": False, "rx_mapped": False,
                                    "executed": False, "error": "unsupported opcode"}
        completed = subprocess.CompletedProcess([], 1, json.dumps(inspection), "native diagnostic")
        with mock.patch.object(corpus.subprocess, "run", return_value=completed):
            result = corpus.inspect_fixture(Path("unused"), "bad", self.jar, self.root / "dex", 1, "17.0.6")
        self.assertEqual(result["status"], "failed")
        self.assertEqual(result["inspection"]["readers"][0]["error"], "unsupported opcode")
        self.assertEqual(result["diagnostics"], "native diagnostic")

    def test_execution_or_device_claim_cannot_be_marked_passed(self):
        self.archive([("classes.dex", b"fixture")])
        for key in ("device_writer_oracle", "real_parcel_execution", "android_arm64_device_validation"):
            report = self.inspection()
            report[key] = True
            completed = subprocess.CompletedProcess([], 0, json.dumps(report), "")
            with self.subTest(key=key), mock.patch.object(corpus.subprocess, "run", return_value=completed):
                result = corpus.inspect_fixture(Path("unused"), key, self.jar, self.root / key, 1, "17.0.6")
                self.assertEqual(result["status"], "failed")
                self.assertIn("overstates", result["error"])

    def test_build_once_continue_after_failed_fixture_and_exit_nonzero(self):
        output = self.root / "report.json"

        def build(args, directory, report):
            report.update({"status": "passed", "llvm": {"version": "17.0.6"}})
            return directory / "probe"

        results = [{"label": "first", "status": "failed", "error": "bad DEX"},
                   {"label": "second", "status": "passed"}]
        with mock.patch.object(corpus, "build_probe", side_effect=build) as compiler, \
             mock.patch.object(corpus, "inspect_fixture", side_effect=results) as inspector:
            status = corpus.main(["--llvm-config", "unused", "--aosp-dex-manifest", str(self.root / "synthetic-dex-manifest.json"),
                                  "--aosp-binder-manifest", str(self.root / "synthetic-binder-manifest.json"),
                                  "--framework", f"first={self.jar}",
                                  "--framework", f"second={self.root / 'other.jar'}",
                                  "--output", str(output)])
        self.assertEqual(status, 1)
        self.assertEqual(compiler.call_count, 1)
        self.assertEqual(inspector.call_count, 2)
        report = json.loads(output.read_text())
        self.assertEqual(report["status"], "failed")
        self.assertEqual([row["status"] for row in report["fixtures"]], ["failed", "passed"])

    def test_binder_manifest_environment_and_explicit_override_are_forwarded(self):
        environment_manifest = self.root / "environment-binder.json"
        explicit_manifest = self.root / "explicit-binder.json"

        def build(args, directory, report):
            report.update({"status": "passed", "llvm": {"version": "17.0.6"}})
            return directory / "probe"

        for override in (False, True):
            arguments = ["--llvm-config", "unused", "--aosp-dex-manifest", str(self.root / "dex.json"),
                         "--framework", f"fixture={self.jar}", "--output", str(self.root / "report.json")]
            if override:
                arguments += ["--aosp-binder-manifest", str(explicit_manifest)]
            with self.subTest(override=override), \
                 mock.patch.dict(os.environ, {"EXECAPP_BINDER_MANIFEST": str(environment_manifest)}), \
                 mock.patch.object(corpus, "build_probe", side_effect=build) as compiler, \
                 mock.patch.object(corpus, "inspect_fixture", return_value={"label": "fixture", "status": "passed"}):
                self.assertEqual(corpus.main(arguments), 0)
                self.assertEqual(compiler.call_args.args[0].aosp_binder_manifest,
                                 explicit_manifest if override else environment_manifest)


if __name__ == "__main__":
    unittest.main()
