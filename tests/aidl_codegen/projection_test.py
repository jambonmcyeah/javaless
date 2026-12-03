#!/usr/bin/env python3
"""Behavioral checks for declared semantic evidence, without executing a codec."""

from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import tempfile
import unittest
import zipfile

from tools.aidl_codegen.generate_projection import projection_arguments, unique_object


class ProjectionTests(unittest.TestCase):
    def setUp(self):
        self.old_directory = Path.cwd()
        self.temporary = tempfile.TemporaryDirectory()
        os.chdir(self.temporary.name)
        Path("semantic/android/graphics").mkdir(parents=True)
        self.projection = Path("semantic/android/graphics/Rect.aidl")
        self.projection.write_text("package android.graphics; parcelable Rect { int left; }\n")
        self.opaque = Path("Rect.aidl")
        self.opaque.write_text("package android.graphics; parcelable Rect;\n")
        self.framework = Path("framework.jar")
        with zipfile.ZipFile(self.framework, "w") as archive:
            archive.writestr("classes.dex", b"explicit synthetic evidence")
        self.manifest = {
            "schema_version": 1,
            "canonical_name": "android.graphics.Rect",
            "java_class_descriptor": "Landroid/graphics/Rect;",
            "platform": "android17",
            "projection": {"path": "android/graphics/Rect.aidl", "sha256": self.hash(self.projection), "revision": "semantic-test"},
            "upstream_aidl": {"path": "Rect.aidl", "revision": "a" * 40, "sha256": self.hash(self.opaque), "git_blob": self.blob(self.opaque)},
            "framing": "device_dex",
            "methods": {
                "reader": {"name": "readFromParcel", "descriptor": "(Landroid/os/Parcel;)V"},
                "writer": {"name": "writeToParcel", "descriptor": "(Landroid/os/Parcel;I)V"},
            },
            "fields": [{"name": "left", "java_descriptor": "I"}],
            "reference_inputs": [{"label": "synthetic", "framework_path": "framework.jar", "framework_sha256": self.hash(self.framework),
                                  "dex_entry": "classes.dex", "dex_sha256": hashlib.sha256(b"explicit synthetic evidence").hexdigest()}],
        }
        self.path = Path("semantic/manifest.json")

    def tearDown(self):
        os.chdir(self.old_directory)
        self.temporary.cleanup()

    @staticmethod
    def hash(path):
        return hashlib.sha256(path.read_bytes()).hexdigest()

    @staticmethod
    def blob(path):
        data = path.read_bytes()
        return hashlib.sha1(b"blob " + str(len(data)).encode() + b"\0" + data).hexdigest()

    def verify(self, manifest=None, **arguments):
        self.path.write_text(json.dumps(self.manifest if manifest is None else manifest))
        return projection_arguments(self.path, **arguments)

    def test_verified_projection_preserves_unframed_semantics(self):
        arguments = self.verify(platform="android17", revision="a" * 40)
        self.assertNotIn("--sized-semantic-record", arguments)
        self.assertIn("android.graphics.Rect:Landroid/graphics/Rect;", arguments)
        self.assertIn("android.graphics.Rect.left:I", arguments)
        self.assertIn(str(self.path), arguments)
        self.assertIn(str(self.framework), arguments)

    def test_tampered_projection_fails(self):
        self.projection.write_text(self.projection.read_text() + "// changed\n")
        with self.assertRaisesRegex(ValueError, "SHA-256 mismatch"):
            self.verify()

    def test_tampered_upstream_source_fails(self):
        self.opaque.write_text(self.opaque.read_text() + "// changed\n")
        with self.assertRaisesRegex(ValueError, "SHA-256 mismatch"):
            self.verify()

    def test_upstream_blob_must_agree(self):
        self.manifest["upstream_aidl"]["git_blob"] = "0" * 40
        with self.assertRaisesRegex(ValueError, "Git blob"):
            self.verify()

    def test_framework_and_dex_identity_are_independent(self):
        self.manifest["reference_inputs"][0]["dex_sha256"] = "0" * 64
        with self.assertRaisesRegex(ValueError, "DEX identity"):
            self.verify()

    def test_framework_bytes_must_match(self):
        self.manifest["reference_inputs"][0]["framework_sha256"] = "0" * 64
        with self.assertRaisesRegex(ValueError, "SHA-256 mismatch"):
            self.verify()

    def test_reference_evidence_is_required(self):
        self.manifest["reference_inputs"] = []
        with self.assertRaisesRegex(ValueError, "reference DEX"):
            self.verify()

    def test_evidence_entry_must_exist(self):
        self.manifest["reference_inputs"][0]["dex_entry"] = "missing.dex"
        with self.assertRaisesRegex(ValueError, "missing or ambiguous"):
            self.verify()

    def test_source_paths_cannot_escape_declared_root(self):
        self.manifest["projection"]["path"] = "../outside.aidl"
        with self.assertRaisesRegex(ValueError, "declared root"):
            self.verify()

    def test_field_identity_is_unique(self):
        self.manifest["fields"] *= 2
        with self.assertRaisesRegex(ValueError, "unique"):
            self.verify()

    def test_entry_contract_is_preserved_for_selected_target(self):
        self.manifest["methods"]["reader"]["name"] = "unsupportedReader"
        arguments = self.verify()
        self.assertIn("--semantic-reader", arguments)
        self.assertIn("android.graphics.Rect:unsupportedReader:(Landroid/os/Parcel;)V", arguments)

    def test_malformed_entry_identity_fails(self):
        self.manifest["methods"]["reader"]["name"] = "invalid:name"
        with self.assertRaisesRegex(ValueError, "entry name"):
            self.verify()

    def test_mismatched_build_identity_fails(self):
        with self.assertRaisesRegex(ValueError, "platform"):
            self.verify(platform="android16")
        with self.assertRaisesRegex(ValueError, "source revision"):
            self.verify(revision="b" * 40)

    def test_unknown_manifest_version_fails(self):
        self.manifest["schema_version"] = 2
        with self.assertRaisesRegex(ValueError, "manifest version"):
            self.verify()

    def test_duplicate_json_properties_fail(self):
        with self.assertRaisesRegex(ValueError, "Duplicate manifest"):
            json.loads('{"schema_version":1,"schema_version":2}', object_pairs_hook=unique_object)


if __name__ == "__main__":
    unittest.main()
