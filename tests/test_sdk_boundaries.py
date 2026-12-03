"""Regression tests for portable contracts and explicit backend dependencies."""

import importlib.util
from pathlib import Path
import tempfile
import unittest


ROOT = Path(__file__).absolute().parents[1]
SPEC = importlib.util.spec_from_file_location("sdk_boundaries", ROOT / "tools/check_sdk_boundaries.py")
CHECKER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(CHECKER)


class SdkBoundaryTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)

    def write(self, name, contents):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(contents)

    def assert_rejected_at(self, path):
        self.assertTrue(any(error.startswith(path + ":") for error in CHECKER.check(self.root)))

    def runfiles_checker(self):
        self.write("tools/check_sdk_boundaries.py", Path(CHECKER.__file__).read_text())
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        runfiles = Path(temporary.name) / "_main"
        for source in self.root.rglob("*"):
            if source.is_file():
                target = runfiles / source.relative_to(self.root)
                target.parent.mkdir(parents=True, exist_ok=True)
                target.symlink_to(source)
        specification = importlib.util.spec_from_file_location(
            "runfiles_sdk_boundaries", runfiles / "tools/check_sdk_boundaries.py")
        checker = importlib.util.module_from_spec(specification)
        specification.loader.exec_module(checker)
        return checker, runfiles

    def test_runfiles_symlinks_preserve_declared_dependency_roles(self):
        self.write("include/core/value.hpp", "#include <cstdint>\n")
        self.write("include/backend/contracts/os/value.hpp", "#include <core/value.hpp>\n")
        self.write("include/sdk/os/value.hpp", "#include <backend/contracts/os/value.hpp>\n")
        self.write("src/sdk/os/value.cpp", "#include <sdk/os/value.hpp>\n")
        self.write("include/backend/ndk/os/parcel.hpp", "#include <android/binder_parcel.h>\n")
        self.write("src/backend/common/os/parcel.cpp", "#include <backend/ndk/os/parcel.hpp>\n")
        self.write("src/backend/android17/os/wire.hpp", "// private\n")
        self.write("include/backend/android17/os/bundle.hpp",
                   '#include <backend/ndk/os/parcel.hpp>\n#include "backend/android17/os/wire.hpp"\n')
        checker, runfiles = self.runfiles_checker()
        self.assertEqual(checker.ROOT, runfiles)
        self.assertEqual(checker.check(runfiles), [])

    def test_standard_c_abi_headers_are_portable(self):
        self.write("include/backend/ndk/os/codec_abi.h",
                   "#include <stddef.h>\n#include <stdint.h>\n")
        self.assertEqual(CHECKER.check(self.root), [])

    def test_runfiles_keep_native_private_and_symlink_escapes_rejected(self):
        self.write("include/backend/ndk/os/parcel.hpp", "// native backend\n")
        self.write("src/backend/android17/os/wire.hpp", "// private backend\n")
        self.write("include/core/value.hpp", "// portable\n")
        alias = self.root / "include/core/alias.hpp"
        alias.symlink_to(self.root / "include/backend/ndk/os/parcel.hpp")
        path = "include/sdk/os/value.hpp"
        self.write(path, "#include <core/value.hpp>\n")
        checker, runfiles = self.runfiles_checker()
        self.assertEqual(checker.check(runfiles), [])
        for contents in ('#include <backend/ndk/os/parcel.hpp>\n',
                         '#include "../../backend/ndk/os/parcel.hpp"\n',
                         '#include "../../../src/backend/android17/os/wire.hpp"\n',
                         '#include <core/alias.hpp>\n', 'struct AParcel;\n'):
            with self.subTest(contents=contents):
                self.write(path, contents)
                self.assertTrue(any(error.startswith(path + ":") for error in checker.check(runfiles)))

    def test_runfiles_cannot_fall_back_to_undeclared_checkout_headers(self):
        self.write("include/core/value.hpp", "// portable\n")
        path = "include/sdk/os/value.hpp"
        self.write(path, "#include <core/value.hpp>\n")
        checker, runfiles = self.runfiles_checker()
        (runfiles / "include/core/value.hpp").unlink()
        self.assertTrue((self.root / "include/core/value.hpp").is_file())
        self.assertTrue(any(error.startswith(path + ":") for error in checker.check(runfiles)))

    def test_portable_api_and_ndk_backend_build_separately(self):
        self.write("include/core/result.hpp", "#include <expected>\n")
        self.write("include/backend/contracts/os/parcel.hpp", "#include <core/result.hpp>\n")
        self.write("include/sdk/os/parcel.hpp", "#include <backend/contracts/os/parcel.hpp>\n")
        self.write("src/sdk/app/activity.cpp", "#include <sdk/os/parcel.hpp>\n")
        self.write("include/backend/ndk/os/parcel.hpp", "#include <android/binder_parcel.h>\n")
        self.write("include/backend/ndk/ndk.h", "#include <backend/ndk/os/parcel.hpp>\n")
        self.write("src/backend/ndk/os/parcel.cpp", "#include <backend/ndk/os/parcel.hpp>\n")
        self.assertEqual(CHECKER.check(self.root), [])

    def test_portable_layers_cannot_include_concrete_backends_or_native_apis(self):
        self.write("include/backend/ndk/os/parcel.hpp", "#include <android/binder_parcel.h>\n")
        for path in ("include/core/value.hpp", "include/backend/contracts/os/parcel.hpp",
                     "include/sdk/os/parcel.hpp", "src/sdk/app/activity.cpp"):
            for dependency in ("backend/ndk/os/parcel.hpp", "android/binder_parcel.h", "jni.h", "elf.h", "linux/memfd.h"):
                with self.subTest(path=path, dependency=dependency):
                    self.write(path, f"#include <{dependency}>\n")
                    self.assert_rejected_at(path)
                    self.write(path, "// portable\n")

    def test_core_and_contracts_do_not_depend_on_frontends(self):
        self.write("include/sdk/graphics/extent.hpp", "#include <cstdint>\n")
        self.write("include/backend/contracts/graphics/extent.hpp", "#include <cstdint>\n")
        for path, dependency in (("include/core/extent.hpp", "sdk/graphics/extent.hpp"),
                                 ("include/core/extent.hpp", "backend/contracts/graphics/extent.hpp"),
                                 ("include/backend/contracts/graphics/extent.hpp", "sdk/graphics/extent.hpp")):
            with self.subTest(path=path, dependency=dependency):
                self.write(path, f"#include <{dependency}>\n")
                self.assert_rejected_at(path)
                self.write(path, "// neutral\n")

    def test_audio_contract_cannot_import_native_operations(self):
        self.write("include/backend/ndk/media/audio.hpp", "#include <aaudio/AAudio.h>\n")
        path = "include/backend/contracts/media/audio.hpp"
        for contents in ("#include <backend/ndk/media/audio.hpp>\n", "#include <aaudio/AAudio.h>\n",
                         "struct AAudioStream;\n", "struct AAudioStreamBuilder;\n"):
            with self.subTest(contents=contents):
                self.write(path, contents)
                self.assert_rejected_at(path)

    def test_hardware_contract_stays_portable(self):
        self.write("include/backend/ndk/hardware/hardware_buffer.hpp", "#include <android/hardware_buffer.h>\n")
        path = "include/backend/contracts/hardware/hardware_buffer.hpp"
        for contents in ("#include <backend/ndk/hardware/hardware_buffer.hpp>\n", "struct AHardwareBuffer;\n"):
            with self.subTest(contents=contents):
                self.write(path, contents)
                self.assert_rejected_at(path)

    def test_parcel_contract_and_value_headers_stay_portable(self):
        self.write("include/backend/ndk/os/parcel.hpp", "#include <android/binder_parcel.h>\n")
        for path in ("include/backend/contracts/os/parcel.hpp", "include/backend/contracts/os/parcel_codec.hpp",
                     "include/core/parcel_semantics.hpp", "include/core/bundle_data.hpp"):
            with self.subTest(path=path):
                self.write(path, "#include <backend/ndk/os/parcel.hpp>\n")
                self.assert_rejected_at(path)
                self.write(path, "// portable\n")

    def test_common_composition_can_use_checked_ndk_wrappers(self):
        self.write("include/backend/ndk/os/parcel.hpp", "#include <android/binder_parcel.h>\n")
        self.write("src/backend/common/os/parcel_arrays.cpp", "#include <backend/ndk/os/parcel.hpp>\n")
        self.assertEqual(CHECKER.check(self.root), [])

    def test_common_bootstrap_can_use_compiler_dependencies(self):
        self.write("src/backend/common/os/bootstrap/schema.hpp", "#include <cstdint>\n")
        self.write("src/backend/common/os/bootstrap/compiler.cpp",
                   '#include "backend/common/os/bootstrap/schema.hpp"\n'
                   '#include <llvm/IR/LLVMContext.h>\n#include <lld/Common/Driver.h>\n'
                   '#include <dex/dex_file.h>\n#include <aosp_dex/memory_loader.hpp>\n'
                   'llvm::LLVMContext* context; art::DexFile* dex; lld::Result* result;\n')
        self.assertEqual(CHECKER.check(self.root), [])

    def test_runtime_and_public_headers_cannot_import_compiler_dependencies(self):
        self.write("src/backend/common/os/bootstrap/schema.hpp", "#include <cstdint>\n")
        for path in ("include/core/value.hpp", "include/backend/contracts/os/value.hpp",
                     "include/sdk/os/value.hpp", "include/backend/ndk/os/value.hpp",
                     "include/backend/android17/os/value.hpp", "src/sdk/os/value.cpp",
                     "src/backend/ndk/os/value.cpp", "src/backend/common/os/value.cpp"):
            for contents in ('#include <llvm/IR/LLVMContext.h>\n',
                             '#include <dex/dex_file.h>\n',
                             '#include "backend/common/os/bootstrap/schema.hpp"\n',
                             'llvm::LLVMContext* context;\n', 'art::DexFile* dex;\n'):
                with self.subTest(path=path, contents=contents):
                    self.write(path, contents)
                    self.assert_rejected_at(path)
                    self.write(path, "// runtime or public API\n")

    def test_common_bootstrap_remains_independent_of_version_and_native_apis(self):
        self.write("src/backend/android17/os/wire.hpp", "// versioned protocol\n")
        path = "src/backend/common/os/bootstrap/compiler.cpp"
        for contents in ('#include "backend/android17/os/wire.hpp"\n',
                         '#include <android/binder_parcel.h>\n',
                         'backend::android17::os::detail::WireRect value;\n',
                         'AParcel_readInt32(parcel, &value);\n', 'LIEF::Binary* binary;\n'):
            with self.subTest(contents=contents):
                self.write(path, contents)
                self.assert_rejected_at(path)

    def test_common_composition_cannot_use_native_or_version_operations(self):
        self.write("include/backend/ndk/os/parcel.hpp", "#include <android/binder_parcel.h>\n")
        self.write("src/backend/android17/os/wire.hpp", "// private\n")
        path = "src/backend/common/os/parcel_arrays.cpp"
        for contents in ('#include "backend/android17/os/wire.hpp"\n',
                         '#include <android/binder_parcel.h>\n',
                         '#include <backend/ndk/os/parcel.hpp>\nAParcel_readInt32(parcel, &value);\n',
                         'backend::android17::os::detail::WireRect value;\n'):
            with self.subTest(contents=contents):
                self.write(path, contents)
                self.assert_rejected_at(path)

    def test_version_backend_can_compose_ndk_and_private_version_headers(self):
        self.write("src/backend/android17/os/wire.hpp", "// private\n")
        self.write("include/backend/ndk/os/parcel.hpp", "#include <android/binder_parcel.h>\n")
        self.write("include/backend/android17/os/bundle_codec.hpp",
                   '#include <backend/ndk/os/parcel.hpp>\n#include "backend/android17/os/wire.hpp"\n')
        self.write("include/backend/android17/android17.h", "#include <backend/android17/os/bundle_codec.hpp>\n")
        self.assertEqual(CHECKER.check(self.root), [])

    def test_ndk_backend_cannot_depend_on_version_backend(self):
        self.write("src/backend/android17/os/wire.hpp", "// private\n")
        self.write("include/backend/android17/os/bundle_codec.hpp", "// version backend\n")
        for path in ("include/backend/ndk/os/parcel.hpp", "src/backend/ndk/os/parcel.cpp"):
            for include in ("backend/android17/os/wire.hpp", "backend/android17/os/bundle_codec.hpp"):
                with self.subTest(path=path, include=include):
                    self.write(path, f'#include "{include}"\n')
                    self.assert_rejected_at(path)
                    self.write(path, "// stable native backend\n")

    def test_relative_path_escape_and_private_declarations_are_rejected(self):
        self.write("src/backend/android17/os/wire.hpp", "// private\n")
        path = "include/sdk/os/value.hpp"
        for contents in ('#include "../../../src/backend/android17/os/wire.hpp"\n',
                         'struct AParcel;\n', 'backend::android17::os::detail::WireRect value;\n'):
            with self.subTest(contents=contents):
                self.write(path, contents)
                self.assert_rejected_at(path)

    def test_frontend_cannot_import_shared_platform_composition(self):
        self.write("src/backend/common/os/helper.hpp", "// shared platform composition\n")
        path = "src/sdk/os/parcel.cpp"
        self.write(path, '#include "backend/common/os/helper.hpp"\n')
        self.assert_rejected_at(path)

    def test_obsolete_public_prefix_and_platform_root_are_rejected(self):
        path = "include/sdk/os/value.hpp"
        self.write(path, "#include <javaless/core/result.hpp>\n")
        self.assert_rejected_at(path)
        (self.root / path).unlink()
        self.write("src/platform/android17/runtime/main.cpp", "// obsolete\n")
        self.assertTrue(CHECKER.check(self.root))

    def test_only_selected_configuration_accepts_its_include_macro(self):
        path = "include/backend/selected.hpp"
        self.write(path, "#include JAVALESS_BACKEND_CONFIG\n")
        self.assertEqual(CHECKER.check(self.root), [])
        self.write(path, "#include ANOTHER_BACKEND_CONFIG\n")
        self.assert_rejected_at(path)
        self.write(path, "#include JAVALESS_BACKEND_CONFIG\n")
        frontend = "include/sdk/os/parcel.hpp"
        self.write(frontend, "#include JAVALESS_BACKEND_CONFIG\n")
        self.assert_rejected_at(frontend)

    def test_repository_respects_its_dependency_boundaries(self):
        self.assertEqual(CHECKER.check(ROOT), [])


if __name__ == "__main__":
    unittest.main()
