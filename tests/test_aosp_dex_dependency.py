"""Reject stale or wrong-platform native DEX inputs before host code is linked."""

from __future__ import annotations

import hashlib
import json
from pathlib import Path
import platform
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import aosp_dex_dependency as dependency


class AospDexDependencyTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.source = self.root / "source"
        self.build = self.root / "build"
        self.header = self.source / "third_party/aosp_dex/include/dex.h"
        self.header.parent.mkdir(parents=True)
        self.header.write_text("// synthetic header checksum fixture\n")
        self.archive = self.build / "third_party/aosp_dex/libdexfile.a"
        self.archive.parent.mkdir(parents=True)
        self.archive.write_bytes(b"!<arch>\nsynthetic archive checksum fixture\n")
        self.upstream = self.source / "third_party/aosp_dex/UPSTREAM.json"
        self.upstream.write_text(json.dumps({"revision": "synthetic fixture"}))
        machine = {"arm64": "aarch64", "AMD64": "x86_64"}.get(platform.machine(), platform.machine())
        self.plan = {
            "schema_version": 1,
            "target": {"platform": "host", "architecture": machine, "abi": None, "api": None},
            "archives": [{"path": str(self.archive), "runfiles_path": "third_party/aosp_dex/libdexfile.a"}],
            "source_manifest": str(self.upstream),
            "source_files": {"third_party/aosp_dex/include/dex.h": str(self.header)},
            "include_roots": ["third_party/aosp_dex/include"],
            "defines": ["ART_PAGE_SIZE_AGNOSTIC=1"], "link_flags": ["-lz"],
        }
        self.plan_path = self.root / "plan.json"
        self.manifest = self.build / "dex_host-build.json"

    def record(self):
        self.plan_path.write_text(json.dumps(self.plan))
        dependency.record(self.plan_path, self.manifest)

    def test_records_exact_source_and_archives_and_resolves_bazel_layout(self):
        self.record()
        resolved = dependency.host_inputs(self.manifest, self.source)
        self.assertEqual(resolved["libraries"], [self.archive])
        self.assertEqual(resolved["include_roots"], [self.header.parent])
        self.assertEqual(resolved["manifest"]["archives"][0]["sha256"],
                         hashlib.sha256(self.archive.read_bytes()).hexdigest())
        self.assertEqual(resolved["link_flags"], ["-lz"])

    def test_rejects_modified_archive(self):
        self.record()
        self.archive.write_bytes(self.archive.read_bytes() + b"changed")
        with self.assertRaisesRegex(ValueError, "archive checksum changed"):
            dependency.host_inputs(self.manifest, self.source)

    def test_external_archive_resolves_only_declared_bazel_layouts(self):
        external = self.build / "external/boringssl+/libssl.a"
        external.parent.mkdir(parents=True)
        external.write_bytes(b"!<arch>\nexternal checksum fixture\n")
        self.plan["kind"] = "aosp_binder"
        self.plan["name"] = "AOSP Binder and libutils subset"
        self.plan["archives"].append({"path": str(external),
                                      "runfiles_path": "../boringssl+/libssl.a"})
        self.record()
        resolved = dependency.host_inputs(self.manifest, self.source)
        self.assertEqual(resolved["libraries"], [self.archive, external])
        self.assertEqual(resolved["manifest"]["kind"], "aosp_binder")
        runfile = self.source.parent / "boringssl+/libssl.a"
        runfile.parent.mkdir()
        external.rename(runfile)
        resolved = dependency.host_inputs(self.manifest, self.source)
        self.assertEqual(resolved["libraries"], [self.archive, runfile])
        runfile.write_bytes(b"!<arch>\nchanged dependency\n")
        with self.assertRaisesRegex(ValueError, "archive checksum changed"):
            dependency.host_inputs(self.manifest, self.source)

    def test_external_archive_rejects_traversal_and_nested_repository(self):
        for path in ("../../escape.a", "../repo/../escape.a", "../repo", "/outside.a"):
            with self.subTest(path=path), self.assertRaisesRegex(ValueError, "non-relative path"):
                dependency.archive_identity(path)

    def test_rejects_modified_source_header(self):
        self.record()
        self.header.write_text("// changed ABI fixture\n")
        with self.assertRaisesRegex(ValueError, "source/header checksum changed"):
            dependency.host_inputs(self.manifest, self.source)

    def test_rejects_android_archive_for_host_execution(self):
        self.plan["target"] = {"platform": "android", "architecture": "aarch64", "abi": "arm64-v8a", "api": 37}
        self.record()
        with self.assertRaisesRegex(ValueError, "not built for this host"):
            dependency.host_inputs(self.manifest, self.source)

    def test_rejects_mismatched_android_api_and_architecture(self):
        self.plan["target"] = {"platform": "android", "architecture": "x86_64", "abi": "arm64-v8a", "api": 37}
        with self.assertRaisesRegex(ValueError, "match API 37 and its ABI"):
            self.record()
        self.plan["target"] = {"platform": "android", "architecture": "x86_64", "abi": "x86_64", "api": 36}
        with self.assertRaisesRegex(ValueError, "match API 37 and its ABI"):
            self.record()

    def test_rejects_thin_archive_and_path_escape(self):
        self.archive.write_bytes(b"!<thin>\n")
        with self.assertRaisesRegex(ValueError, "self-contained static archive"):
            self.record()
        self.plan["archives"][0]["runfiles_path"] = "../external.a"
        with self.assertRaisesRegex(ValueError, "non-relative path"):
            self.record()


if __name__ == "__main__":
    unittest.main()
