"""Repository facade checks for the vendored LLVM Bazel definitions."""

from __future__ import annotations

import base64
import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "llvm_source_overlay_under_test", ROOT / "tools/overlay_llvm_source.py")
assert SPEC is not None and SPEC.loader is not None
OVERLAY = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(OVERLAY)
EXPOSE = OVERLAY.expose_function(ROOT / "tools/expose_source_tree.py")


class LlvmSourceOverlayTest(unittest.TestCase):
    def setUp(self) -> None:
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.source = self.root / "source"
        self.source.mkdir()
        self.destination = self.root / "repository"
        self.destination.mkdir()
        self.inputs = self.root / "overlay"
        self.inputs.mkdir()
        self.lock = self.root / "lock.json"
        self.upstream = self.root / "upstream.json"
        checksum = hashlib.sha256(b"synthetic source archive fixture").digest()
        self.lock_data = {
            "module": "llvm-project", "module_version": "17.0.4.bcr.1",
            "llvm_version": "17.0.4", "archive_url": "https://example.invalid/fixture",
            "archive_integrity": "sha256-" + base64.b64encode(checksum).decode(),
        }
        self.lock.write_text(json.dumps(self.lock_data))
        files = {
            "MODULE.bazel": 'module(name = "llvm-project", version = "17.0.4.bcr.1")\n',
            "BUILD.bazel": "original root build\n",
            "LICENSE.TXT": "synthetic license\n",
            "llvm/CMakeLists.txt": "synthetic LLVM source fixture\n",
            "llvm/BUILD.bazel": "original LLVM build\n",
            "llvm/targets.bzl": 'llvm_targets = ["AArch64", "X86"]\n',
            "llvm/include/llvm/Config/config.h": "original config header\n",
            "llvm/lib/Support/example.cpp": "int example;\n",
            "llvm/unittests/BUILD.bazel": "unselected build definition\n",
            "lld/CMakeLists.txt": "synthetic LLD source fixture\n",
            "lld/BUILD.bazel": "original LLD build\n",
            "cmake/example.cmake": "# source fixture\n",
            "third-party/example.h": "// source fixture\n",
        }
        self.original = files
        for relative, content in files.items():
            path = self.source / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content)
        self.members = []
        baseline = {}
        for relative, content in {
            "BUILD.bazel": 'package(default_visibility = ["//visibility:public"])\n',
            "llvm/BUILD.bazel": "# owned LLVM build\n",
            "llvm/targets.bzl": "# template replaced by target selection\n",
            "llvm/include/llvm/Config/config.h": "// adapted Android config\n",
            "lld/BUILD.bazel": "# owned LLD build\n",
        }.items():
            path = self.inputs / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content)
            self.members.append({"path": relative, "file": str(path)})
            original = files[relative].encode()
            baseline[relative] = {"sha256": hashlib.sha256(original).hexdigest(), "bytes": len(original)}
        self.upstream_data = {
            **self.lock_data, "archive_sha256": checksum.hex(), "baseline_files": baseline,
        }
        self.upstream.write_text(json.dumps(self.upstream_data))

    def construct(self, target: str = "AArch64") -> dict:
        return OVERLAY.construct(self.source, self.destination, self.members, self.upstream,
                                 self.lock, target, EXPOSE)

    def test_materializes_owned_definitions_without_modifying_source_cache(self) -> None:
        manifest = self.construct()
        for relative, content in self.original.items():
            self.assertEqual((self.source / relative).read_text(), content)
        self.assertFalse((self.destination / "llvm").is_symlink())
        self.assertTrue((self.destination / "llvm/lib/Support/example.cpp").is_symlink())
        self.assertFalse((self.destination / "llvm/include/llvm/Config/config.h").is_symlink())
        self.assertEqual((self.destination / "llvm/include/llvm/Config/config.h").read_text(),
                         "// adapted Android config\n")
        self.assertFalse((self.destination / "llvm/unittests/BUILD.bazel").exists())
        self.assertIn('exports_files(["source.json"]', (self.destination / "BUILD.bazel").read_text())
        self.assertEqual(manifest, json.loads((self.destination / "source.json").read_text()))
        self.assertEqual(manifest["target"], "AArch64")
        self.assertEqual(manifest["build_system"], "bazel-native")
        self.assertEqual(manifest["lld_drivers"], ["ELF"])
        for relative, digest in manifest["overlay_files_sha256"].items():
            self.assertEqual(digest, OVERLAY.sha256(self.inputs / relative))
        for relative, digest in manifest["generated_files_sha256"].items():
            self.assertEqual(digest, OVERLAY.sha256(self.destination / relative))

    def test_selects_only_requested_backend(self) -> None:
        manifest = self.construct("X86")
        self.assertEqual(manifest["target"], "X86")
        targets = (self.destination / "llvm/targets.bzl").read_text()
        self.assertIn('llvm_targets = ["X86"]', targets)
        self.assertNotIn("AArch64", targets)

    def test_preserves_valid_relative_source_file_symlinks(self) -> None:
        original = self.source / "llvm/lib/Support/example.cpp"
        alias = original.with_name("example_alias.cpp")
        alias.symlink_to(original.name)
        self.construct()
        exposed = self.destination / "llvm/lib/Support/example_alias.cpp"
        self.assertTrue(exposed.is_symlink())
        self.assertEqual(exposed.resolve(), original)
        self.assertEqual(exposed.read_text(), original.read_text())
        self.assertEqual(alias.readlink(), Path(original.name))

    def test_rejects_wrong_source_pin_before_writing(self) -> None:
        (self.source / "MODULE.bazel").write_text('module(version = "18.0.0")\n')
        with self.assertRaisesRegex(ValueError, "module version"):
            self.construct()
        self.assertEqual(list(self.destination.iterdir()), [])

    def test_rejects_wrong_overlay_origin_before_writing(self) -> None:
        self.upstream_data["archive_sha256"] = "0" * 64
        self.upstream.write_text(json.dumps(self.upstream_data))
        with self.assertRaisesRegex(ValueError, "archive checksum"):
            self.construct()
        self.assertEqual(list(self.destination.iterdir()), [])

    def test_rejects_duplicate_or_escaping_paths(self) -> None:
        self.members.append(dict(self.members[0]))
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            self.construct()
        self.members.pop()
        for path in ("../escape", "/absolute", "llvm/../escape", "llvm//file", "llvm\\file"):
            with self.subTest(path=path):
                self.members[-1]["path"] = path
                with self.assertRaisesRegex(ValueError, "normalized relative"):
                    self.construct()
        self.assertEqual(list(self.destination.iterdir()), [])

    def test_rejects_existing_source_destination(self) -> None:
        (self.destination / "llvm").mkdir()
        marker = self.destination / "llvm/keep"
        marker.write_text("keep\n")
        with self.assertRaisesRegex(ValueError, "existing LLVM source destination"):
            self.construct()
        self.assertEqual(marker.read_text(), "keep\n")

    def test_rejects_destination_inside_source(self) -> None:
        self.destination = self.source / "nested"
        self.destination.mkdir()
        with self.assertRaisesRegex(ValueError, "outside the source"):
            self.construct()


if __name__ == "__main__":
    unittest.main()
