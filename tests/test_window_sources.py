"""Integrity checks on the independently reviewed, handwritten window wire formats."""

import hashlib
import json
from pathlib import Path
import unittest

ROOT = Path(__file__).absolute().parents[1]


class WindowSourceTests(unittest.TestCase):
    def test_pinned_window_source_bytes(self):
        lock = json.loads((ROOT / "src/backend/android17/os/protocol/window-sources-lock.json").read_text())
        self.assertEqual(lock["tag"], "android-17.0.0_r1")
        for source in lock["sources"]:
            with self.subTest(source=source["path"]):
                data = (ROOT / "src/backend/android17/os/protocol" / source["snapshot"]).read_bytes()
                self.assertEqual(hashlib.sha256(data).hexdigest(), source["sha256"])
                blob = b"blob " + str(len(data)).encode() + b"\0" + data
                self.assertEqual(hashlib.sha1(blob).hexdigest(), source["git_blob"])


if __name__ == "__main__":
    unittest.main()
