"""Native-only packaging guards without requiring an installed Android SDK.

Tool calls are mocked here; an actual SDK signing/alignment smoke test is a
separate integration check. Payload tests verify byte preservation and gates.
"""

import argparse
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock
import zipfile


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import package_native_apk as package


class NativePackagingTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="native-package-tests-", dir=os.environ.get("TEST_TMPDIR"))
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.native = {}
        for name in ("libbootstrap.so", "libnative_app.so"):
            path = self.root / name
            path.write_bytes(("distinct native fixture: " + name).encode())
            self.native[name] = str(path)
        self.license = self.root / "license.txt"
        self.license.write_text("license fixture\n")
        self.jar = self.root / "android.jar"
        self.jar.write_bytes(b"same declared SDK framework fixture")
        self.config = self.root / "toolchain.json"
        self.config.write_text(json.dumps({"schema_version": 1, "platform_api": 37, "native_api": 37,
                                           "abi": "arm64-v8a", "build_tools": "37.0.0"}))
        self.plan = {
            "schema_version": 1, "application_id": "dev.execapp", "abi": "arm64-v8a",
            "toolchain_config": str(self.config), "build_tools_version": "37.0.0",
            "android_jar": str(self.jar), "configured_android_jar": str(self.jar),
            "native_libraries": self.native, "generated_aidl": {}, "dependencies": {},
            "licenses": {f"assets/licenses/{name}.txt": str(self.license) for name in ("AOSP", "LLVM")},
            "reflection_start_seq": False, "wire_feature_flags": {},
        }
        self.recipe = self.root / "recipe.json"
        self.save_recipe()
        self.audit = self.root / "audit.json"
        self.audit.write_text("{}")
        self.resources = self.root / "resources.apk"
        with zipfile.ZipFile(self.resources, "w") as archive:
            archive.writestr("AndroidManifest.xml", b"binary manifest fixture")
        self.assembled = self.root / "assembled.apk"

    def save_recipe(self):
        self.recipe.write_text(json.dumps(self.plan))

    def assemble(self):
        package.assemble(argparse.Namespace(recipe=self.recipe, audit=self.audit,
                                            resources_apk=self.resources, output=self.assembled))

    def test_assembly_preserves_both_distinct_payloads_and_modes(self):
        self.assemble()
        with zipfile.ZipFile(self.assembled) as archive:
            self.assertEqual({name for name in archive.namelist() if name.startswith("lib/")},
                             {"lib/arm64-v8a/" + name for name in self.native})
            for name, source in self.native.items():
                entry = archive.getinfo("lib/arm64-v8a/" + name)
                self.assertEqual(archive.read(entry), Path(source).read_bytes())
                self.assertEqual(entry.external_attr >> 16, 0o100755)
            self.assertEqual(archive.read("AndroidManifest.xml"), b"binary manifest fixture")

    def test_resource_archive_cannot_inject_dex_native_files_or_overwrite_assets(self):
        for name in ("classes.dex", "lib/arm64-v8a/libunexpected.so", "assets/licenses/AOSP.txt"):
            with self.subTest(name=name):
                with zipfile.ZipFile(self.resources, "w") as archive:
                    archive.writestr("AndroidManifest.xml", b"manifest")
                    archive.writestr(name, b"unexpected")
                with self.assertRaises(ValueError):
                    self.assemble()

    def test_duplicate_resource_entries_are_rejected(self):
        with zipfile.ZipFile(self.resources, "w") as archive:
            archive.writestr("AndroidManifest.xml", b"manifest")
            with self.assertWarns(UserWarning):
                archive.writestr("AndroidManifest.xml", b"duplicate")
        with self.assertRaisesRegex(ValueError, "duplicate"):
            self.assemble()

    def test_archive_paths_and_payload_contract_are_checked(self):
        for name in ("../escape", "/absolute", "a/../b", "a\\b", "a//b", "a/"):
            with self.subTest(name=name), self.assertRaises(ValueError):
                package.checked_entries({name: str(self.license)})
        self.plan["native_libraries"]["libLLVM.so"] = str(self.license)
        self.save_recipe()
        with self.assertRaisesRegex(ValueError, "exactly"):
            package.recipe(self.recipe)

    def test_sdk_mismatch_fails_before_native_or_signing_actions(self):
        args = argparse.Namespace(recipe=self.recipe, readelf=Path("unused"), output=self.audit)
        mismatched = self.root / "other.jar"
        mismatched.write_bytes(b"different SDK")
        for key, value, message in (("build_tools_version", "38.0.0", "build tools"),
                                    ("configured_android_jar", str(mismatched), "android.jar")):
            original = self.plan[key]
            self.plan[key] = value
            self.save_recipe()
            with self.subTest(key=key), mock.patch.object(package, "verify_elf") as native:
                with self.assertRaisesRegex(ValueError, message):
                    package.audit(args)
                native.assert_not_called()
            self.plan[key] = original

    def test_native_dependency_provenance_must_match_target(self):
        dependency = self.root / "llvm-build.json"
        dependency.write_text(json.dumps({"target": {"abi": "x86_64", "api": 37}}))
        self.plan["dependencies"] = {"llvm": str(dependency)}
        self.save_recipe()
        with mock.patch.object(package, "verify_elf", return_value={}), \
                mock.patch.object(package, "verify_runtime_engine", return_value={}):
            with self.assertRaisesRegex(ValueError, "provenance"):
                package.audit(argparse.Namespace(recipe=self.recipe, readelf=Path("unused"), output=self.audit))

    def test_two_payload_contract_rejects_unbundled_cpp_runtime(self):
        package.require_static_cpp_runtime(["libandroid.so", "libbinder_ndk.so", "libc.so"])
        with self.assertRaisesRegex(ValueError, "statically linked"):
            package.require_static_cpp_runtime(["libc++_shared.so", "libc.so"])

    def sign_args(self):
        return argparse.Namespace(config=self.config, development_keystore=self.root / "public.keystore",
                                  input=self.assembled, output=self.root / "signed.apk",
                                  signing_report=self.root / "signing.json", apksigner=Path("apksigner"))

    def test_signing_keeps_private_passwords_in_environment(self):
        self.config.write_text(json.dumps({"signing": {"keystore": "private.keystore", "alias": "project",
                                                       "storepass_env": "TEST_STORE_PASS", "keypass_env": "TEST_KEY_PASS"}}))
        with mock.patch.dict(os.environ, {"TEST_STORE_PASS": "private-test-value"}, clear=True), \
                mock.patch.object(package, "run") as command:
            package.sign(self.sign_args())
        argv = list(map(str, command.call_args.args[0]))
        self.assertNotIn("private-test-value", argv)
        self.assertIn("env:TEST_STORE_PASS", argv)
        self.assertIn("env:TEST_KEY_PASS", argv)
        self.assertEqual(command.call_args.kwargs["env"]["TEST_KEY_PASS"], "private-test-value")
        self.assertEqual(package.read_json(self.root / "signing.json")["mode"], "configured-keystore")
        with mock.patch.dict(os.environ, {}, clear=True), mock.patch.object(package, "run") as command:
            with self.assertRaisesRegex(ValueError, "TEST_STORE_PASS"):
                package.sign(self.sign_args())
            command.assert_not_called()

    def test_default_signing_is_identified_as_development(self):
        with mock.patch.object(package, "run"):
            package.sign(self.sign_args())
        self.assertEqual(package.read_json(self.root / "signing.json")["mode"], "bazel-development-key")

    @staticmethod
    def manifest_dump(package_name="dev.execapp", debuggable="true"):
        return f'''A: package="{package_name}" (Raw: "{package_name}")
A: http://schemas.android.com/apk/res/android:debuggable(0x0101000f)={debuggable}
A: http://schemas.android.com/apk/res/android:hasCode(0x0101000c)=false
A: http://schemas.android.com/apk/res/android:extractNativeLibs(0x010104ea)=true
A: http://schemas.android.com/apk/res/android:minSdkVersion(0x0101020c)=37
A: http://schemas.android.com/apk/res/android:targetSdkVersion(0x01010270)=37
'''

    def verify_variant(self, manifest=None):
        def command(argv, **_kwargs):
            return manifest or self.manifest_dump() if "dump" in argv else "verified"
        with mock.patch.object(package, "run", side_effect=command):
            return package.verify_variant(self.assembled, debuggable=True, plan=self.plan,
                                           aapt2=Path("aapt2"), zipalign=Path("zipalign"), apksigner=Path("apksigner"))

    def test_final_gate_checks_compiled_manifest_payload_bytes_and_extra_libraries(self):
        self.assemble()
        self.assertFalse(self.verify_variant()["has_dex"])
        for manifest in (self.manifest_dump(package_name="wrong.package"),
                         self.manifest_dump(debuggable="false"),
                         self.manifest_dump().replace("hasCode(0x0101000c)=false", "hasCode(0x0101000c)=true")):
            with self.subTest(manifest=manifest), self.assertRaisesRegex(ValueError, "manifest"):
                self.verify_variant(manifest)
        Path(self.native["libnative_app.so"]).write_bytes(b"modified after assembly")
        with self.assertRaisesRegex(ValueError, "differs"):
            self.verify_variant()
        self.assemble()
        with zipfile.ZipFile(self.assembled, "a") as archive:
            archive.writestr("lib/arm64-v8a/libLLVM.so", b"unexpected")
        with self.assertRaisesRegex(ValueError, "exactly"):
            self.verify_variant()


if __name__ == "__main__":
    unittest.main()
