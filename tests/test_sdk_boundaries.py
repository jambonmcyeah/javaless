"""Focused regression cases for the existing SDK architecture guard."""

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
        return path

    def basic_tree(self):
        self.write("include/javaless/core/ref.hpp", "#include <concepts>\n")
        self.write("include/javaless/core/result.hpp", "#include <expected>\n")
        self.write("include/javaless/backend/contracts.hpp", '#include <javaless/core/ref.hpp>\n')
        self.write("include/javaless/backend/selected.hpp", '#include JAVALESS_BACKEND_CONFIG\n#include <javaless/backend/contracts.hpp>\n')
        self.write("include/javaless/core/error.hpp", '#include <javaless/backend/selected.hpp>\n#include <javaless/core/result.hpp>\n')
        self.write("include/javaless/content/context.hpp", '#include <javaless/core/error.hpp>\n')
        self.write("include/javaless/backend/ndk/buffer.hpp", '#include <android/hardware_buffer.h>\n#include <javaless/core/result.hpp>\n')
        self.write("include/javaless/backend/android17/backend.hpp", '#include <javaless/backend/contracts.hpp>\n#include <javaless/backend/ndk/buffer.hpp>\n')
        self.write("include/javaless/backend/android17/config.hpp", '#include "backend.hpp"\n')

    def test_frontend_backend_and_integration_are_explicit(self):
        self.basic_tree()
        self.write("src/platform/ndk/buffer.cpp", '#include <javaless/backend/ndk/buffer.hpp>\n')
        self.write("include/javaless/backend/jni/context.hpp", '#include <jni.h>\n#include <javaless/backend/contracts.hpp>\n')
        self.write("src/platform/jni/context.cpp", '#include <javaless/backend/jni/context.hpp>\n')
        self.write("src/platform/android17/runtime/wire.hpp", '#include <javaless/backend/android17/backend.hpp>\n')
        self.write("src/integration/android17/main.cpp", '#include <javaless/content/context.hpp>\n#include "runtime/wire.hpp"\n')
        self.write("include/javaless/integration/context.hpp", '#include <javaless/content/context.hpp>\n')
        self.write("src/sdk/canvas.cpp", '#include <javaless/core/error.hpp>\n')
        self.assertEqual(CHECKER.check(self.root), [])

    def test_frontend_cannot_include_concrete_backend_or_platform_headers(self):
        self.basic_tree()
        for dependency in ("android/native_window.h", "javaless/backend/ndk/buffer.hpp", "jni.h",
                           "javaless/backend/android17/config.hpp"):
            self.write("include/javaless/view/window.hpp", f"#include <{dependency}>\n")
            with self.subTest(dependency=dependency):
                self.assertTrue(CHECKER.check(self.root))

    def test_frontend_associated_types_are_allowed_but_concrete_types_are_not(self):
        self.basic_tree()
        path = "include/javaless/graphics/buffer.hpp"
        self.write(path, "template<class T> struct Buffer { typename T::HardwareBuffer value; };\n")
        self.assertEqual(CHECKER.check(self.root), [])
        for name in ("AParcel", "jl::backend::ndk::Parcel", "backend::jni::State", "execapp::Runtime"):
            self.write(path, f"using BackendObject = {name};\n")
            with self.subTest(name=name):
                self.assertTrue(CHECKER.check(self.root))

    def test_neutral_core_cannot_depend_on_frontend_or_selection(self):
        self.basic_tree()
        for dependency in ("javaless/core/error.hpp", "javaless/content/context.hpp",
                           "javaless/backend/selected.hpp", "javaless/backend/contracts.hpp"):
            self.write("include/javaless/core/utility.hpp", f"#include <{dependency}>\n")
            with self.subTest(dependency=dependency):
                self.assertTrue(CHECKER.check(self.root))

    def test_generic_contract_cannot_depend_on_frontend_or_concrete_provider(self):
        self.basic_tree()
        for dependency in ("javaless/core/error.hpp", "javaless/backend/selected.hpp",
                           "javaless/backend/ndk/buffer.hpp"):
            self.write("include/javaless/backend/resource_types.hpp", f"#include <{dependency}>\n")
            with self.subTest(dependency=dependency):
                self.assertTrue(CHECKER.check(self.root))

    def test_backend_cannot_include_frontend_or_integration(self):
        self.basic_tree()
        self.write("include/javaless/integration/context.hpp", '#include <javaless/content/context.hpp>\n')
        for dependency in ("javaless/core/error.hpp", "javaless/content/context.hpp",
                           "javaless/integration/context.hpp", "javaless/backend/selected.hpp"):
            self.write("src/platform/ndk/buffer.cpp", f"#include <{dependency}>\n")
            with self.subTest(dependency=dependency):
                self.assertTrue(CHECKER.check(self.root))

    def test_backend_cannot_expose_frontend_domain_types_without_includes(self):
        self.basic_tree()
        for source in ("jl::Status<> draw();", "graphics::Extent<> extent();",
                       "using Domain = semantic::FrontendDomain<Provider>;",
                       "jl::content::Context<>* context;"):
            self.write("src/platform/android17/runtime/buffer.hpp", source)
            with self.subTest(source=source):
                self.assertTrue(CHECKER.check(self.root))

    def test_shared_backend_components_cannot_reach_into_versioned_backend(self):
        self.basic_tree()
        self.write("src/platform/android17/wire.hpp", "// private\n")
        for component in ("ndk", "jni", "android18"):
            path = self.write(f"src/platform/{component}/buffer.cpp", '#include "../android17/wire.hpp"\n')
            with self.subTest(component=component):
                self.assertTrue(CHECKER.check(self.root))
            path.unlink()

    def test_relative_path_escape_and_symlink_cannot_hide_frontend_dependency(self):
        self.basic_tree()
        self.write("src/platform/android17/wire.hpp", "// private\n")
        source = self.write("src/sdk/window.cpp", '#include "../platform/android17/wire.hpp"\n')
        self.assertTrue(CHECKER.check(self.root))
        source.unlink()
        self.write("include/javaless/core/escape.hpp", "").unlink()
        (self.root / "include/javaless/core/escape.hpp").symlink_to(self.root / "include/javaless/backend/ndk/buffer.hpp")
        self.write("include/javaless/view/window.hpp", '#include <javaless/core/escape.hpp>\n')
        self.assertTrue(CHECKER.check(self.root))

    def test_only_selected_header_accepts_exact_config_include(self):
        self.basic_tree()
        self.assertEqual(CHECKER.check(self.root), [])
        for name in ("PRIVATE_BACKEND_HEADER", "OTHER_CONFIG", "JAVALESS_BACKEND_CONFIG EXTRA"):
            self.write("include/javaless/backend/selected.hpp", f"#include {name}\n")
            with self.subTest(name=name):
                self.assertTrue(CHECKER.check(self.root))
        self.write("include/javaless/backend/selected.hpp", "#include JAVALESS_BACKEND_CONFIG\n")
        self.write("include/javaless/content/context.hpp", "#include JAVALESS_BACKEND_CONFIG\n")
        self.assertTrue(CHECKER.check(self.root))

    def test_native_owner_friend_exception_is_narrow(self):
        self.basic_tree()
        declarations = """namespace jl::graphics {
template<backend::HardwareBufferProvider> class HardwareBuffer;
template<backend::HardwareBufferProvider> class SyncFence;
}
class NativeOwner {
private:
    template<backend::HardwareBufferProvider> friend class graphics::HardwareBuffer;
    template<backend::HardwareBufferProvider> friend class graphics::SyncFence;
};
"""
        owner = "include/javaless/backend/ndk/hardware_buffer.hpp"
        self.write(owner, declarations)
        self.assertEqual(CHECKER.check(self.root), [])
        self.write(owner, declarations + "graphics::HardwareBuffer<Provider> public_frontend();\n")
        self.assertTrue(CHECKER.check(self.root))
        self.write(owner, declarations)
        self.write("include/javaless/backend/jni/other.hpp", declarations)
        self.assertTrue(CHECKER.check(self.root))

    def test_real_frontend_definition_is_not_a_forward_declaration_exception(self):
        self.basic_tree()
        self.write("include/javaless/backend/ndk/hardware_buffer.hpp", """namespace jl::graphics {
template<backend::HardwareBufferProvider> class HardwareBuffer { int storage; };
}
""")
        self.assertTrue(CHECKER.check(self.root))

    def test_comments_and_diagnostic_strings_are_not_domain_dependencies(self):
        self.basic_tree()
        self.write("include/javaless/content/context.hpp", """// AParcel belongs in the backend.
/* backend::android17::Provider is an implementation. */
const char* diagnostic = "AParcel uses // inside this diagnostic";
""")
        self.assertEqual(CHECKER.check(self.root), [])

    def test_upstream_source_evidence_is_not_project_implementation(self):
        self.basic_tree()
        self.write("src/platform/android17/protocol/input-sources/Upstream.cpp", "#include UPSTREAM_CONFIG\n")
        self.assertEqual(CHECKER.check(self.root), [])
        self.write("src/platform/android17/protocol/new_project_adapter.hpp", '#include <javaless/core/error.hpp>\n')
        self.assertTrue(CHECKER.check(self.root))

    def test_vendor_backend_header_is_not_confused_with_frontend(self):
        self.basic_tree()
        self.write("src/platform/android17/bootstrap/catalog.cpp", "#include <javaless/aosp_dex.h>\n#include <dex/dex_file.h>\n")
        self.assertEqual(CHECKER.check(self.root), [])
        self.write("include/javaless/content/catalog.hpp", "#include <javaless/aosp_dex.h>\n")
        self.assertTrue(CHECKER.check(self.root))

    def test_old_version_roots_and_ndk_location_are_rejected(self):
        self.write("src/runtime/main.cpp", "// old backend\n")
        self.assertTrue(CHECKER.check(self.root))
        (self.root / "src/runtime/main.cpp").unlink()
        self.assertEqual(CHECKER.check(self.root), [])
        self.write("include/javaless/ndk/parcel.hpp", "// old NDK location\n")
        self.assertTrue(CHECKER.check(self.root))

    def test_repository_respects_its_dependency_boundaries(self):
        self.assertEqual(CHECKER.check(ROOT), [])


if __name__ == "__main__":
    unittest.main()
