"""Required source inputs survive the LLVM repository facade unchanged."""

import importlib.util
from pathlib import Path
import tempfile
import unittest


MODULE = Path(__file__).resolve().parents[1] / "tools" / "expose_source_tree.py"
SPEC = importlib.util.spec_from_file_location("expose_source_tree", MODULE)
EXPOSER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(EXPOSER)


class SourceTreeTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="source-facade-")
        self.root = Path(self.temporary.name)
        self.source = self.root / "source"
        self.source.mkdir()
        self.destination = self.root / "facade"

    def tearDown(self):
        self.temporary.cleanup()

    def write(self, name, contents):
        path = self.source / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(contents)
        return path

    def test_required_components_keep_paths_and_source_contents(self):
        header = self.write("llvm/include/Reader.h", "reader-v1\n")
        self.write("llvm/include/BUILD.bazel", "source package boundary\n")
        self.write("llvm/BUILD", "another package boundary\n")
        self.write("llvm/CMakeLists.txt", "cmake source\n")
        self.write("cmake/Modules/Setup.cmake", "cmake helper\n")
        self.write("LICENSE.TXT", "source license\n")
        self.write("clang/unneeded.cpp", "unselected project\n")
        EXPOSER.expose_source_tree(self.source, self.destination, ["llvm", "cmake", "LICENSE.TXT"])
        self.assertEqual((self.destination / "llvm/include/Reader.h").read_text(), "reader-v1\n")
        self.assertEqual((self.destination / "cmake/Modules/Setup.cmake").read_text(), "cmake helper\n")
        self.assertEqual((self.destination / "LICENSE.TXT").read_text(), "source license\n")
        self.assertFalse((self.destination / "clang").exists())
        self.assertFalse((self.destination / "llvm/BUILD").exists())
        self.assertFalse((self.destination / "llvm/include/BUILD.bazel").exists())
        self.assertFalse((self.destination / "llvm").is_symlink())
        self.assertTrue((self.destination / "llvm/include/Reader.h").is_symlink())
        header.write_text("reader-v2\n")
        self.assertEqual((self.destination / "llvm/include/Reader.h").read_text(), "reader-v2\n")

    def test_existing_output_and_source_nesting_are_rejected(self):
        self.destination.mkdir()
        with self.assertRaises(ValueError):
            EXPOSER.expose_source_tree(self.source, self.destination)
        with self.assertRaises(ValueError):
            EXPOSER.expose_source_tree(self.source, self.source / "recursive-output")
        self.assertFalse((self.source / "recursive-output").exists())

    def test_missing_required_component_fails(self):
        with self.assertRaisesRegex(ValueError, "missing"):
            EXPOSER.expose_source_tree(self.source, self.destination, ["llvm"])

    def test_directory_aliases_cannot_hide_undeclared_inputs(self):
        outside = self.root / "outside"
        outside.mkdir()
        (self.source / "llvm").symlink_to(outside, target_is_directory=True)
        with self.assertRaisesRegex(ValueError, "directory symlink"):
            EXPOSER.expose_source_tree(self.source, self.destination, ["llvm"])

    def test_selections_cannot_leave_the_source_tree(self):
        for selection in ("/", "../outside", ".", ""):
            with self.subTest(selection=selection):
                destination = self.root / ("invalid-" + str(len(list(self.root.iterdir()))))
                with self.assertRaisesRegex(ValueError, "top-level"):
                    EXPOSER.expose_source_tree(self.source, destination, [selection])


if __name__ == "__main__":
    unittest.main()
