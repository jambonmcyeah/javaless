#!/usr/bin/env python3
"""Exercise the pinned production projection through the genuine AIDL CLI."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


GENERATOR = None
ROOT = Path(__file__).absolute().parents[2]
MANIFEST = ROOT / "src/backend/android17/os/protocol/semantic/rect-projection.json"


class ProjectionCliTests(unittest.TestCase):
    def generate(self, output, manifest=MANIFEST):
        # A hermetic Python interpreter need not put the working directory on
        # sys.path. Execute the declared runfile instead of assuming -m can.
        command = [sys.executable, str(ROOT / "tools/aidl_codegen/generate_projection.py"),
            "--generator", str(GENERATOR), "--semantic-projection", str(manifest), "--",
            "--unit", "android17_rect", "--platform", "android17",
            "--revision", "94b4c163b7dfe5ce3607f7bb8456f9573f7de57d",
            "--frontend-revision", "9a94664f74536bf28010207fd1804b04c6435e2c",
            "--c-header", str(output / "rect.h"), "--cpp-header", str(output / "rect.hpp"),
            "--llvm-header", str(output / "rect_llvm.hpp"),
            "-I", "src/backend/android17/os/protocol", "--",
            "src/backend/android17/os/protocol/android/graphics/Rect.aidl"]
        return subprocess.run(command, cwd=ROOT, text=True, capture_output=True, check=False)

    def test_real_projection_generates_all_outputs(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory)
            result = self.generate(output)
            self.assertEqual(result.returncode, 0, result.stderr)
            schema = result.stdout.strip().removeprefix("schema=")
            self.assertRegex(schema, r"^[0-9a-f]{64}$")
            self.assertIn(schema, (output / "rect.h").read_text())
            self.assertIn(schema, (output / "rect_llvm.hpp").read_text())
            self.assertIn("std::expected<", (output / "rect.hpp").read_text())

    def test_manifest_cannot_substitute_other_java_fields(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory)
            data = json.loads(MANIFEST.read_text())
            data["fields"][0]["name"] = "invented_field"
            source = output / data["projection"]["path"]
            source.parent.mkdir(parents=True)
            shutil.copyfile(MANIFEST.parent / data["projection"]["path"], source)
            manifest = output / "projection.json"
            manifest.write_text(json.dumps(data))
            result = self.generate(output, manifest)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("field disagrees with its manifest", result.stderr)
            self.assertFalse((output / "rect.h").exists())

    def test_android17_target_rejects_unimplemented_entry_methods(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory)
            data = json.loads(MANIFEST.read_text())
            data["methods"]["reader"]["name"] = "otherVersionReader"
            source = output / data["projection"]["path"]
            source.parent.mkdir(parents=True)
            shutil.copyfile(MANIFEST.parent / data["projection"]["path"], source)
            manifest = output / "projection.json"
            manifest.write_text(json.dumps(data))
            result = self.generate(output, manifest)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("does not implement these DEX entry methods", result.stderr)
            self.assertFalse((output / "rect.h").exists())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--generator", type=Path, required=True)
    options, remaining = parser.parse_known_args()
    GENERATOR = options.generator.absolute()
    unittest.main(argv=[sys.argv[0], *remaining])
