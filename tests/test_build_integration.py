"""Local toolchain selection and actual post-exec ELF audit behavior."""
from __future__ import annotations

from pathlib import Path
import shlex
import sys
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import apk_common
import configure


class BuildIntegrationTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.ndk = self.root / "ndk"

    @staticmethod
    def write(path, text):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)

    def test_official_bazel_configuration_uses_the_same_local_tools(self):
        project = self.root / "project with spaces"
        project.mkdir()
        sdk = self.root / "sdk's path"
        ndk = self.root / "selected ndk"
        ndk.mkdir()
        java = self.root / "java with spaces"
        configuration_path = project / "selected toolchain.json"
        config = {
            "sdk_root": str(sdk), "ndk_root": str(ndk),
            "java_home": str(java), "platform_directory": "android-37.0",
        }
        configure.write_bazel_configuration(project, config, configuration_path)
        self.assertEqual((project / "android-ndk").resolve(), ndk.resolve())
        lines = (project / "android-toolchain.bazelrc").read_text().splitlines()
        arguments = [shlex.split(line) for line in lines if not line.startswith("#")]
        for name in ("android_arm64", "android_x86_64"):
            selected = [line[1] for line in arguments if line[0] == "build:" + name]
            self.assertEqual(selected, [
                "--@androidsdk//:api_level=37.0",
                "--repo_env=ANDROID_HOME=" + str(sdk),
                "--repo_env=ANDROID17_TOOLCHAIN_CONFIG=" + str(configuration_path.resolve()),
                "--repo_env=JAVA_HOME=" + str(java),
            ])
        replacement = self.root / "updated ndk"
        replacement.mkdir()
        configure.write_bazel_configuration(project, config | {"ndk_root": str(replacement)},
                                             configuration_path)
        self.assertEqual((project / "android-ndk").resolve(), replacement.resolve())


    def test_official_bazel_configuration_preserves_user_directory(self):
        project = self.root / "project"
        existing = project / "android-ndk"
        existing.mkdir(parents=True)
        self.write(existing / "keep.txt", "user data\n")
        with self.assertRaisesRegex(ValueError, "Refusing to replace non-symlink"):
            configure.write_bazel_configuration(project, {"ndk_root": str(self.ndk)},
                                                 project / "toolchain.json")
        self.assertEqual((existing / "keep.txt").read_text(), "user data\n")
        self.assertFalse((project / "android-toolchain.bazelrc").exists())


    def test_runtime_binary_gate_rejects_compilers_vm_interpreter_and_stripping(self):
        dynamic = "0x0000000000000001 (NEEDED) Shared library: [libc.so]\n"
        symbols = "Symbol table '.symtab' contains 2 entries:\n 1: 0000 32 FUNC LOCAL DEFAULT 1 backend::android17::os::detail::ReadWireValue()\n"
        def audit(dynamic_text=dynamic, symbol_text=symbols):
            runner = mock.Mock(side_effect=[dynamic_text, symbol_text])
            return apk_common.verify_runtime_engine(self.root / "libnative_app.so", {"readelf": "readelf"}, {}, runner=runner)
        self.assertTrue(audit()["compiler_vm_interpreter_symbols_absent"])
        for name in ("libLLVM.so", "liblldELF.so", "liblldCommon.so", "libdexfile.so", "libart.so", "libwasm3.so"):
            with self.subTest(library=name), self.assertRaisesRegex(ValueError, "compiler/VM libraries"):
                audit(dynamic + " (NEEDED) Shared library: [" + name + "]\n")
        for symbol in ("llvm::IRBuilderBase::clear()", "art::DexFile::Open()", "art::Instruction::DumpString()", "backend::android17::os::detail::DexCatalog::find_method()",
                       "lld::lldMain()", "lld::elf::link()", "backend::android17::os::detail::link_native_parcel_elf()",
                       "backend::android17::os::detail::validate_native_parcel_elf()", "backend::android17::os::detail::embedded_binder_link_stub()",
                       "backend::android17::os::detail::link_native_codec_elf()",
                       "backend::android17::os::detail::validate_native_codec_elf()",
                       "backend::android17::os::detail::compile_native_codecs()",
                       "backend::android17::os::detail::build_codec_llvm_bindings()",
                       "backend::android17::os::detail::bind_codec_record()",
                       "backend::android17::os::detail::validate_codec_record_plan()", "tools::aidl::codegen::emit()",
                       "LLVMInitializeAArch64Target", "backend::android17::os::detail::CompileNativeParcelLayouts()",
                       "backend::android17::os::detail::parcel_program::RunProgram()", "backend::android17::os::detail::CompileNativeParcel()",
                       "wasm_runtime_instantiate", "m3_Call"):
            with self.subTest(symbol=symbol), self.assertRaisesRegex(ValueError, "interpreter symbols"):
                audit(symbol_text=symbols + " 2: 0010 32 FUNC LOCAL DEFAULT 1 " + symbol + "\n")
        with self.assertRaisesRegex(ValueError, "unstripped"):
            audit(symbol_text="Symbol table '.dynsym' contains 0 entries:\n")

    def test_runtime_binary_gate_rejects_bootstrap_facades_without_upstream_symbols(self):
        # A statically linked facade can survive after every recognizable
        # upstream implementation symbol has been hidden or optimized away.
        dynamic = " (NEEDED) Shared library: [libc.so]\n"
        for symbol, category in (
            ("aosp_dex::open_memory()", "compiler/VM/interpreter symbols"),
            ("aosp_binder::android17::connect_kernel_service_manager()", "vendored Binder"),
        ):
            symbols = ("Symbol table '.symtab' contains 2 entries:\n"
                       " 1: 0010 32 FUNC LOCAL DEFAULT 1 " + symbol + "\n")
            runner = mock.Mock(side_effect=[dynamic, symbols])
            with self.subTest(symbol=symbol), self.assertRaisesRegex(ValueError, category):
                apk_common.verify_runtime_engine(
                    self.root / "libnative_app.so", {"readelf": "readelf"}, {}, runner=runner)

    def test_runtime_binary_gate_excludes_vendored_binder_but_accepts_ndk(self):
        dynamic = " (NEEDED) Shared library: [libbinder_ndk.so]\n"
        symbols = ("Symbol table '.symtab' contains 2 entries:\n"
                   " 1: 0000 0 FUNC GLOBAL DEFAULT UND AParcel_readInt32\n")

        def audit(dynamic_text=dynamic, symbol_text=symbols):
            runner = mock.Mock(side_effect=[dynamic_text, symbol_text])
            return apk_common.verify_runtime_engine(
                self.root / "libnative_app.so", {"readelf": "readelf"}, {}, runner=runner)

        self.assertTrue(audit()["vendored_binder_support_symbols_absent"])
        for library in ("libbinder.so", "libutils.so", "libbase.so", "libbinder_rpc.so"):
            with self.subTest(library=library), self.assertRaisesRegex(ValueError, "non-NDK Binder"):
                audit(dynamic_text=dynamic + " (NEEDED) Shared library: [" + library + "]\n")
        for symbol in ("android::Parcel::readInt32()", "android::ProcessState::self()",
                       "android::RefBase::incStrong(void const*)", "android::String8::String8()",
                       "android::base::LogMessage::~LogMessage()", "android::RpcSession::make()",
                       "backend::android17::os::detail::OwnedParcelReader::read_i32()", "backend::android17::os::detail::ParcelMemoryReader::i32()"):
            with self.subTest(symbol=symbol), self.assertRaisesRegex(ValueError, "vendored Binder"):
                audit(symbol_text=symbols + " 2: 0010 32 FUNC LOCAL DEFAULT 1 " + symbol + "\n")
        # Runtime readers, frontend code and generated NDK bindings stay allowed
        # even though compiler-only readers now share the OS detail namespace.
        for symbol in ("aidl::android::app::IActivityManager::readFromParcel()",
                       "backend::android17::os::detail::RunNativeParcel()",
                       "backend::android17::os::detail::NdkParcelReader::i32()",
                       "backend::android17::os::detail::parcel_program::ValidateProgram()",
                       "backend::android17::app::detail::framework::attachApplication()",
                       "backend::ndk::os::Parcel::read_int32()",
                       "backend::android17::os::detail::validate_codec_elf()",
                       "backend::android17::os::detail::CodecModule::load()",
                       "javaless_codec_v1_read_i32",
                       "sdk::media::Audio<backend::ndk::NdkBackend>::Stream::properties()"):
            with self.subTest(symbol=symbol):
                allowed = symbols + " 2: 0010 32 FUNC LOCAL DEFAULT 1 " + symbol + "\n"
                self.assertTrue(audit(symbol_text=allowed)["owned_sample_reader_symbols_absent"])


if __name__ == "__main__":
    unittest.main()
