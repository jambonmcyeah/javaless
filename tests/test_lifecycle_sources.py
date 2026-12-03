"""Verify exact AOSP sources used by the Android 17 lifecycle adapter."""

import hashlib
import json
from pathlib import Path
import unittest

ROOT = Path(__file__).absolute().parents[1]
PROTOCOL = ROOT / "src/backend/android17/os/protocol"


class LifecycleSourceTests(unittest.TestCase):
    def test_sources_match_the_framework_commit_and_recorded_bytes(self):
        framework = json.loads((PROTOCOL / "android17-lock.json").read_text())
        lock = json.loads((PROTOCOL / "lifecycle-sources-lock.json").read_text())
        self.assertEqual(lock["tag"], framework["tag"])
        self.assertEqual(lock["frameworks_base_commit"], framework["frameworks_base_commit"])
        self.assertEqual(len(lock["sources"]), 4)
        for source in lock["sources"]:
            with self.subTest(source=source["snapshot"]):
                data = (PROTOCOL / source["snapshot"]).read_bytes()
                self.assertEqual(hashlib.sha256(data).hexdigest(), source["sha256"])
                blob = b"blob " + str(len(data)).encode() + b"\0" + data
                self.assertEqual(hashlib.sha1(blob).hexdigest(), source["git_blob_sha1"])
                self.assertIn("/" + framework["frameworks_base_commit"] + "/", source["source_url"])


if __name__ == "__main__":
    unittest.main()
