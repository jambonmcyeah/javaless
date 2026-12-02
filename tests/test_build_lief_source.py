"""Pinned archive provenance and foreign_cc output finalization, without CMake."""

import copy
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
import unittest
from unittest import mock


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import build_lief


class LiefSourceTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="execapp-lief-source-", dir=os.environ.get("TEST_TMPDIR"))
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.source = self.root / "src"
        self.write(self.source / "CMakeLists.txt", "project(fixture LANGUAGES CXX)\n")
        self.write(self.source / "src/reader.cpp", "int fixture() { return 37; }\n")
        self.write(self.source / ".source-marker", "hidden source is also an input\n")
        self.write(self.source / "third-party/local.zip", "synthetic bundled archive bytes\n")
        self.lock = copy.deepcopy(build_lief.load_lock())
        self.lock["bundled_archives"] = [{
            "path": "third-party/local.zip", "cmake_url_variable": "LOCAL_URL",
            "sha256": build_lief.sha256(self.source / "third-party/local.zip"),
        }]
        self.pin_fixture()
        self.lock_path = self.root / "lief.lock.json"
        self.lock_path.write_text(json.dumps(self.lock))
        self.manifest = self.root / "source.json"
        build_lief.write_source_manifest(self.source, self.manifest, self.lock)

    @staticmethod
    def write(path, value):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(value)

    def pin_fixture(self):
        digest, files = build_lief.source_tree_snapshot(self.source)
        self.lock["source_archive"]["source_tree_sha256"] = digest
        self.lock["source_archive"]["source_file_count"] = len(files)

    def install_fixture(self):
        install = self.root / "foreign-install"
        self.write(install / "lib/libLIEF.a", "foreign_cc compiled archive fixture\n")
        for header in ("config.h", "DEX/Parser.hpp", "DEX/instructions.hpp"):
            self.write(install / "include/LIEF" / header, "// installed header fixture\n")
        self.write(install / "share/doc/LIEF/LICENSE", "installed license fixture\n")
        return install

    def test_archive_tree_verification_needs_no_git_or_network(self):
        with mock.patch.object(build_lief, "run", side_effect=AssertionError("no subprocess during source verification")):
            build_lief.verify_source(self.source, self.lock, self.manifest)
        manifest = json.loads(self.manifest.read_text())
        self.assertEqual(manifest["files"], sorted(manifest["files"]))
        self.assertIn(".source-marker", manifest["files"])
        self.assertEqual(manifest["source_archive"], self.lock["source_archive"])
        with self.assertRaisesRegex(ValueError, "requires --source-manifest"):
            build_lief.verify_source(self.source, self.lock)

    def test_changed_cpp_cmake_added_or_removed_files_rejected(self):
        for relative in ("src/reader.cpp", "CMakeLists.txt", ".source-marker"):
            path = self.source / relative
            original = path.read_bytes()
            path.write_bytes(original + b"edited")
            with self.subTest(relative=relative), self.assertRaisesRegex(ValueError, "content tree"):
                build_lief.verify_source(self.source, self.lock, self.manifest)
            path.write_bytes(original)
        added = self.source / "src/extra.cpp"
        added.write_text("added input\n")
        with self.assertRaisesRegex(ValueError, "content tree"):
            build_lief.verify_source(self.source, self.lock, self.manifest)
        added.unlink()
        (self.source / "src/reader.cpp").unlink()
        with self.assertRaisesRegex(ValueError, "content tree"):
            build_lief.verify_source(self.source, self.lock, self.manifest)

    def test_forged_marker_and_bundled_archive_metadata_do_not_authorize_source(self):
        original = json.loads(self.manifest.read_text())
        for field, value in (("commit", "0" * 40), ("source_subdirectory", "elsewhere"), ("files", [])):
            forged = dict(original)
            forged[field] = value
            self.manifest.write_text(json.dumps(forged))
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, "provenance"):
                build_lief.verify_source(self.source, self.lock, self.manifest)
        self.manifest.write_text(json.dumps(original))
        wrong_archive = copy.deepcopy(self.lock)
        wrong_archive["bundled_archives"][0]["sha256"] = "0" * 64
        with self.assertRaisesRegex(ValueError, "dependency archive"):
            build_lief.verify_source(self.source, wrong_archive, self.manifest)

    def test_directory_aliases_match_bazel_materialized_file_inputs(self):
        (self.source / "alias").symlink_to("src", target_is_directory=True)
        digest, files = build_lief.source_tree_snapshot(self.source)
        materialized = self.root / "sandbox-source"
        shutil.copytree(self.source, materialized, symlinks=False)
        self.assertEqual(build_lief.source_tree_snapshot(materialized), (digest, files))
        self.assertIn("alias/reader.cpp", files)
        (self.source / "src/cycle").symlink_to("..", target_is_directory=True)
        with self.assertRaisesRegex(ValueError, "Cyclic"):
            build_lief.source_tree_snapshot(self.source)

    def test_repository_manifest_rejects_package_boundaries_and_git_metadata(self):
        self.write(self.source / "sub/BUILD.bazel", "filegroup(name='unexpected')\n")
        self.pin_fixture()
        with self.assertRaisesRegex(ValueError, "package boundary"):
            build_lief.write_source_manifest(self.source, self.manifest, self.lock)
        (self.source / "sub/BUILD.bazel").unlink()
        (self.source / ".git").mkdir()
        with self.assertRaisesRegex(ValueError, "Git metadata"):
            build_lief.write_source_manifest(self.source, self.manifest, self.lock)

    def test_foreign_install_finalizer_only_copies_hashes_and_records_provenance(self):
        install = self.install_fixture()
        output = self.root / "normalized"
        with mock.patch.object(build_lief, "run", side_effect=AssertionError("finalization must not compile or fetch")):
            manifest = build_lief.finalize_install(install, self.manifest, output, lock_path=self.lock_path)
        self.assertEqual(manifest["build_backend"], "rules_foreign_cc/cmake")
        self.assertEqual(manifest["source_archive_sha256"], self.lock["source_archive"]["sha256"])
        self.assertEqual(manifest["source_tree_sha256"], self.lock["source_archive"]["source_tree_sha256"])
        self.assertEqual((output / "lib/libLIEF.a").read_bytes(), (install / "lib/libLIEF.a").read_bytes())
        self.assertTrue((output / "share/doc/LIEF/LICENSE").is_file())
        self.assertFalse((install / "lief-build.json").exists(), "foreign action output must remain immutable")
        self.assertEqual(build_lief.verify_install(output, lock_path=self.lock_path), manifest)

    def test_foreign_install_rejects_missing_outputs_wrong_provenance_and_reuse(self):
        install = self.install_fixture()
        output = self.root / "normalized"
        archive = install / "lib/libLIEF.a"
        content = archive.read_bytes()
        archive.unlink()
        with self.assertRaisesRegex(ValueError, "missing lib/libLIEF.a"):
            build_lief.finalize_install(install, self.manifest, output, lock_path=self.lock_path)
        self.assertFalse(output.exists())
        archive.write_bytes(content)
        provenance = json.loads(self.manifest.read_text())
        provenance["source_archive"]["sha256"] = "f" * 64
        self.manifest.write_text(json.dumps(provenance))
        with self.assertRaisesRegex(ValueError, "mismatched source_archive"):
            build_lief.finalize_install(install, self.manifest, output, lock_path=self.lock_path)
        build_lief.write_source_manifest(self.source, self.manifest, self.lock)
        output.mkdir()
        (output / "stale").write_text("existing output\n")
        with self.assertRaisesRegex(ValueError, "must be empty"):
            build_lief.finalize_install(install, self.manifest, output, lock_path=self.lock_path)

    def test_android_finalizer_resolves_declared_relative_ndk_config(self):
        install = self.install_fixture()
        tools = self.root / "toolchain"
        self.write(tools / "ndk/source.properties", "Pkg.Revision = 30.0.16248370\n")
        self.write(tools / "ndk/build/cmake/android.toolchain.cmake", "# declared NDK fixture\n")
        config = tools / "toolchain.json"
        config.write_text(json.dumps({"schema_version": 1, "ndk_root": "ndk", "abi": "arm64-v8a", "native_api": 37}))
        with mock.patch.object(build_lief, "run", side_effect=AssertionError("no compiler in Android finalization")):
            manifest = build_lief.finalize_install(install, self.manifest, self.root / "android-install",
                                                   toolchain_config=config, lock_path=self.lock_path)
        self.assertEqual(manifest["target"], {"kind": "android", "abi": "arm64-v8a", "api": 37,
                                             "ndk_revision": "30.0.16248370", "stl": "c++_static"})


if __name__ == "__main__":
    unittest.main()
