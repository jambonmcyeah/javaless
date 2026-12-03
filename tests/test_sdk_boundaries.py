"""Regression cases for SDK code reaching through a version/NDK boundary."""

import importlib.util
import os
from pathlib import Path
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("check_sdk_boundaries", ROOT / "tools/check_sdk_boundaries.py")
CHECKER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(CHECKER)


class SdkBoundaryTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="sdk-boundary-", dir=os.environ.get("TEST_TMPDIR"))
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)

    def write(self, relative, text):
        path = self.root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)

    def test_portable_api_and_explicit_ndk_wrapper_can_build_separately(self):
        self.write("include/javaless/core/result.hpp", "#include <expected>\n")
        self.write("src/sdk/context.cpp", '#include "javaless/core/result.hpp"\n')
        self.write("include/javaless/backend/hardware_buffer/hardware_buffer.hpp", '#include <android/hardware_buffer.h>\n#include "javaless/core/result.hpp"\n')
        self.write("src/platform/ndk/buffer.cpp", '#include "javaless/backend/hardware_buffer/hardware_buffer.hpp"\n')
        self.write("include/javaless/backend/parcel/parcel.hpp", '#include <android/binder_parcel.h>\n')
        self.write("src/platform/ndk/parcel.cpp", '#include "javaless/backend/parcel/parcel.hpp"\n')
        self.write("src/platform/android17/runtime.cpp", '#include "private_protocol.h"\n')
        self.assertEqual(CHECKER.check(self.root), [])

    def test_audio_component_native_header_is_classified_explicitly(self):
        self.write("include/javaless/backend/audio/contracts.hpp", "#include <concepts>\n")
        self.write("include/javaless/backend/audio/audio.hpp",
                   '#include <aaudio/AAudio.h>\n#include "javaless/backend/audio/contracts.hpp"\n')
        self.write("include/javaless/media/audio.hpp",
                   '#include "javaless/backend/audio/contracts.hpp"\n')
        self.write("src/platform/ndk/media/audio.cpp",
                   '#include "javaless/backend/audio/audio.hpp"\n')
        self.assertEqual(CHECKER.check(self.root), [])

    def test_audio_contract_neighbor_cannot_import_native_operations(self):
        self.write("include/javaless/backend/audio/audio.hpp", "#include <aaudio/AAudio.h>\n")
        for dependency in ("aaudio/AAudio.h", "javaless/backend/audio/audio.hpp"):
            self.write("include/javaless/backend/audio/contracts.hpp", f"#include <{dependency}>\n")
            with self.subTest(dependency=dependency):
                self.assertTrue(any("backend/audio/contracts.hpp:" in error
                                    for error in CHECKER.check(self.root)))

    def test_core_cannot_include_ndk_even_through_public_wrapper(self):
        self.write("include/javaless/backend/hardware_buffer/hardware_buffer.hpp", "#include <android/hardware_buffer.h>\n")
        self.write("include/javaless/backend/parcel/parcel.hpp", "#include <android/binder_parcel.h>\n")
        for dependency in ("android/native_window.h", "javaless/backend/hardware_buffer/hardware_buffer.hpp",
                           "javaless/backend/parcel/parcel.hpp", "jni.h"):
            self.write("src/sdk/window.cpp", f"#include <{dependency}>\n")
            with self.subTest(dependency=dependency):
                self.assertTrue(CHECKER.check(self.root))

    def test_obsolete_public_header_directories_are_rejected_even_without_native_code(self):
        for directory in ("ndk", "backend/ndk"):
            path = f"include/javaless/{directory}/buffer.hpp"
            with self.subTest(directory=directory):
                self.write(path, "#include <cstdint>\n")
                self.assertTrue(any(error.startswith(path + ":") for error in CHECKER.check(self.root)))
                (self.root / path).unlink()

    def test_obsolete_ndk_include_spellings_are_rejected_in_every_checked_layer(self):
        for directory in ("ndk", "backend/ndk"):
            header = f"javaless/{directory}/buffer.hpp"
            self.write("include/" + header, "#include <cstdint>\n")
            for source in ("include/javaless/buffer.hpp", "src/sdk/buffer.cpp",
                           "src/platform/ndk/buffer.cpp", "src/platform/common/buffer.cpp"):
                with self.subTest(header=header, source=source):
                    self.write(source, f'#include "{header}"\n')
                    self.assertTrue(any(error.startswith(source + ":") and "obsolete NDK header path" in error
                                        for error in CHECKER.check(self.root)))
                    (self.root / source).unlink()
            (self.root / "include" / header).unlink()

    def test_hardware_buffer_native_header_does_not_exempt_neighbor_contracts(self):
        contract = "include/javaless/backend/hardware_buffer/contracts.hpp"
        implementation = "include/javaless/backend/hardware_buffer/hardware_buffer.hpp"
        frontend = "src/sdk/buffer.cpp"
        self.write(contract, "#include <concepts>\n")
        self.write(implementation, "#include <android/hardware_buffer.h>\n")
        self.write(frontend, "#include <javaless/backend/hardware_buffer/contracts.hpp>\n")
        self.write("src/platform/ndk/hardware_buffer.cpp",
                   "#include <javaless/backend/hardware_buffer/hardware_buffer.hpp>\n")
        self.assertEqual(CHECKER.check(self.root), [])
        for path in (contract, frontend):
            with self.subTest(portable_header=path):
                self.write(path, "#include <javaless/backend/hardware_buffer/hardware_buffer.hpp>\n")
                self.assertTrue(CHECKER.check(self.root))
                self.write(path, "#include <concepts>\n")

    def test_relative_path_escape_and_private_forward_declarations_are_rejected(self):
        self.write("src/platform/android17/wire.hpp", "// private\n")
        self.write("src/sdk/window.cpp", '#include "../platform/android17/wire.hpp"\n')
        self.assertTrue(CHECKER.check(self.root))
        self.write("src/sdk/window.cpp", "struct AParcel;\n")
        self.assertTrue(CHECKER.check(self.root))

    def test_ndk_wrappers_cannot_depend_on_an_android_version_backend(self):
        self.write("src/platform/android17/wire.hpp", "// private\n")
        self.write("src/platform/ndk/buffer.cpp", '#include "../android17/wire.hpp"\n')
        self.assertTrue(CHECKER.check(self.root))

    def test_common_platform_composition_can_use_checked_ndk_wrappers(self):
        self.write("include/javaless/backend/parcel/parcel.hpp", "#include <android/binder_parcel.h>\n")
        self.write("src/platform/common/parcel/parcel_arrays.cpp",
                   "#include <javaless/backend/parcel/parcel.hpp>\n")
        self.assertEqual(CHECKER.check(self.root), [])

    def test_common_platform_composition_cannot_use_native_or_version_operations(self):
        self.write("include/javaless/backend/parcel/parcel.hpp", "#include <android/binder_parcel.h>\n")
        self.write("src/platform/android17/wire.hpp", "// private\n")
        for contents in ('#include "../../android17/wire.hpp"\n',
                         '#include <android/binder_parcel.h>\n',
                         '#include <javaless/backend/parcel/parcel.hpp>\nAParcel_readInt32(parcel, &value);\n'):
            with self.subTest(contents=contents):
                self.write("src/platform/common/parcel/parcel_arrays.cpp", contents)
                self.assertTrue(CHECKER.check(self.root))

    def test_parcel_contract_neighbors_remain_portable(self):
        self.write("include/javaless/backend/parcel/parcel.hpp", "#include <android/binder_parcel.h>\n")
        self.assertEqual(CHECKER.check(self.root), [])
        for name in ("contracts.hpp", "codec.hpp"):
            path = "include/javaless/backend/parcel/" + name
            for contents in ("#include <javaless/backend/parcel/parcel.hpp>\n",
                             "#include <android/binder_parcel.h>\n", "struct AParcel;\n"):
                with self.subTest(header=name, contents=contents):
                    self.write(path, contents)
                    self.assertTrue(any(error.startswith(path + ":") for error in CHECKER.check(self.root)))
                    self.write(path, "// portable contract\n")

    def test_parcel_value_headers_cannot_import_native_backend(self):
        self.write("include/javaless/backend/parcel/parcel.hpp", "#include <android/binder_parcel.h>\n")
        for name in ("semantics.hpp", "bundle_data.hpp"):
            path = "include/javaless/parcel/" + name
            with self.subTest(header=name):
                self.write(path, "#include <javaless/backend/parcel/parcel.hpp>\n")
                self.assertTrue(any(error.startswith(path + ":") for error in CHECKER.check(self.root)))
                self.write(path, "// portable value\n")

    def test_parcel_native_header_cannot_import_android_version_header(self):
        self.write("src/platform/android17/wire.hpp", "// private\n")
        self.write("include/javaless/backend/parcel/parcel.hpp",
                   '#include "../../../../src/platform/android17/wire.hpp"\n')
        self.assertTrue(CHECKER.check(self.root))

    def test_nonliteral_include_and_old_version_roots_are_rejected(self):
        self.write("include/javaless/app.hpp", "#include PRIVATE_BACKEND_HEADER\n")
        self.assertTrue(CHECKER.check(self.root))
        (self.root / "include/javaless/app.hpp").unlink()
        self.write("src/runtime/main.cpp", "// misplaced old backend\n")
        self.assertTrue(CHECKER.check(self.root))

    def test_only_the_selected_configuration_header_accepts_its_include_macro(self):
        path = "include/javaless/backend/selected.hpp"
        self.write(path, "#include JAVALESS_BACKEND_CONFIG\n")
        self.assertEqual(CHECKER.check(self.root), [])
        self.write(path, "#include ANOTHER_BACKEND_CONFIG\n")
        self.assertTrue(CHECKER.check(self.root))
        self.write(path, "#include JAVALESS_BACKEND_CONFIG\n")
        self.write("include/javaless/parcel/parcel.hpp", "#include JAVALESS_BACKEND_CONFIG\n")
        self.assertTrue(CHECKER.check(self.root))

    def test_repository_respects_its_dependency_boundaries(self):
        self.assertEqual(CHECKER.check(ROOT), [])


if __name__ == "__main__":
    unittest.main()
