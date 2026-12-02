from __future__ import annotations

import os
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).absolute().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from native_host_inputs import merge_host_inputs


class NativeHostInputsTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="javaless-host-inputs-",
                                                      dir=os.environ.get("TEST_TMPDIR"))
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.archives = {}
        for name in ("dex", "binder", "base"):
            path = self.root / (name + ".a")
            path.write_bytes(b"!<arch>\n")
            self.archives[name] = path
        self.include = self.root / "include"
        self.include.mkdir()

    def dependency(self, libraries, *, defines=(), flags=()):
        return {"libraries": [self.archives[name] for name in libraries],
                "include_roots": [self.include], "defines": list(defines), "link_flags": list(flags)}

    def test_shared_base_is_linked_once_after_both_consumers(self):
        dex = self.dependency(["dex", "base"], defines=["SHARED=1", "DEX=1"], flags=["-lz"])
        binder = self.dependency(["binder", "base"], defines=["SHARED=1", "BINDER=1"], flags=["-pthread"])
        combined = merge_host_inputs(dex, binder)
        self.assertEqual(combined["libraries"], [self.archives[name] for name in ("dex", "binder", "base")])
        self.assertEqual(combined["include_roots"], [self.include])
        self.assertEqual(combined["defines"], ["SHARED=1", "DEX=1", "BINDER=1"])
        self.assertEqual(combined["link_flags"], ["-lz", "-pthread"])

    def test_symlink_identity_is_deduplicated_but_declared_paths_are_retained(self):
        declared = self.root / "declared-base.a"
        declared.symlink_to(self.archives["base"])
        dex = self.dependency(["dex", "base"])
        dex["libraries"][1] = declared
        combined = merge_host_inputs(dex, self.dependency(["binder", "base"]))
        self.assertEqual(combined["libraries"], [self.archives["dex"], self.archives["binder"], declared])

    def test_incompatible_macro_definitions_cannot_silently_choose_an_abi(self):
        with self.assertRaisesRegex(ValueError, "incompatible SHARED"):
            merge_host_inputs(self.dependency(["dex"], defines=["SHARED=1"]),
                              self.dependency(["binder"], defines=["SHARED=0"]))

    def test_conflicting_archive_order_fails_instead_of_emitting_an_invalid_command(self):
        with self.assertRaisesRegex(ValueError, "conflicting static archive order"):
            merge_host_inputs(self.dependency(["dex", "base"]),
                              self.dependency(["base", "dex"]))

    def test_ordered_link_option_pairs_are_not_token_deduplicated(self):
        flags = ["-Xlinker", "--as-needed", "-Xlinker", "--no-as-needed"]
        combined = merge_host_inputs(self.dependency(["dex"], flags=flags), self.dependency(["binder"]))
        self.assertEqual(combined["link_flags"], flags)


if __name__ == "__main__":
    unittest.main()
