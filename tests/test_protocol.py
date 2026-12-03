"""Host checks for source provenance and wire-compatible AIDL method numbering."""

import json
import pathlib
import sys
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import generate_protocol as protocol


class ProtocolTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lock = json.loads((ROOT / "src/backend/android17/os/protocol/android17-lock.json").read_text())

    def test_all_bundled_sources_match_pinned_git_blobs(self):
        interfaces = protocol.verify_sources(self.lock)
        self.assertIn("android.app.IApplicationThread", interfaces)
        self.assertIn("android.view.IWindowSession", interfaces)

    def test_android17_known_boundary_transactions(self):
        expected = {
            ("android.app.IActivityManager", "attachApplication"): 29,
            ("android.app.IActivityManager", "finishAttachApplication"): 31,
            ("android.app.IApplicationThread", "bindApplication"): 5,
            ("android.app.IApplicationThread", "scheduleTransaction"): 55,
            ("android.app.IActivityClientController", "activityPaused"): 5,
            ("android.app.IActivityTaskManager", "startActivity"): 1,
            ("android.app.IActivityTaskManager", "getActivityClientController"): 16,
            ("android.view.IWindowManager", "openSession"): 4,
            ("android.view.IWindowSession", "addToDisplay"): 1,
            ("android.view.IWindowSession", "relayout"): 4,
            ("android.view.IWindowSession", "relayout2"): 5,
            ("android.view.IWindowSession", "finishDrawing"): 10,
            ("android.view.IWindowSession", "setOnBackInvokedCallbackInfo"): 37,
            ("android.window.IOnBackInvokedCallback", "onBackInvoked"): 4,
        }
        for (descriptor, method), transaction in expected.items():
            metadata = self.lock["interfaces"][descriptor]["methods"][method]
            self.assertEqual(metadata["binder_transaction"], transaction)
            self.assertEqual(metadata["aidl_id"] + 1, transaction)

    def test_annotations_comments_constants_do_not_shift_ids(self):
        source = r'''
            package test;
            @JavaDelegator oneway interface ITest {
                const int IGNORE_ME = 7;
                // void imaginary();
                @JavaPassthrough(annotation="url(https://example.test); nested()")
                void first(int value);
                /* void alsoImaginary(); */
                @UnsupportedAppUsage(maxTargetSdk = 30) void second();
            }
        '''
        parsed = protocol.parse_aidl(source)
        self.assertEqual([(m.name, m.aidl_id, m.oneway) for m in parsed.methods],
                         [("first", 0, True), ("second", 1, True)])

    def test_generated_subset_preserves_descriptor_numbers_and_oneway(self):
        with tempfile.TemporaryDirectory() as temporary:
            generated = protocol.generate(self.lock, pathlib.Path(temporary))
            self.assertEqual(
                (pathlib.Path(temporary) / "protocol_ids.h").read_bytes(),
                (ROOT / "src/backend/android17/os/protocol/protocol_ids.h").read_bytes())
            for path in generated:
                if path.suffix != ".aidl":
                    continue
                parsed = protocol.parse_aidl(path.read_text())
                entry = self.lock["interfaces"][parsed.descriptor]
                self.assertEqual(len(parsed.methods), len(entry["thin_methods"]))
                for actual, thin in zip(parsed.methods, entry["thin_methods"]):
                    original = entry["methods"][thin["source_method"]]
                    self.assertEqual(actual.aidl_id, original["aidl_id"])
                    self.assertEqual(actual.oneway, original["oneway"])

    def test_reordered_or_edited_aosp_source_is_rejected(self):
        with tempfile.TemporaryDirectory() as temporary:
            aosp = pathlib.Path(temporary)
            for entry in self.lock["interfaces"].values():
                destination = aosp / entry["path"]
                destination.parent.mkdir(parents=True, exist_ok=True)
                destination.write_bytes((ROOT / "src/backend/android17/os/protocol" / entry["snapshot"]).read_bytes())
            changed = aosp / self.lock["interfaces"]["android.app.IActivityManager"]["path"]
            changed.write_text(changed.read_text().replace(
                "interface IActivityManager {", "interface IActivityManager { void unexpected();"))
            with self.assertRaisesRegex(ValueError, "source drift"):
                protocol.verify_sources(self.lock, aosp)

    def test_mixed_or_duplicate_explicit_ids_rejected(self):
        for body in ["void first() = 3; void second();",
                     "void first() = 3; void second() = 3;"]:
            with self.assertRaises(ValueError):
                protocol.parse_aidl("package test; interface ITest { " + body + " }")


if __name__ == "__main__":
    unittest.main()
