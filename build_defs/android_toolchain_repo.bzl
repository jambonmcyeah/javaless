"""Exposes an explicitly configured local Android SDK/NDK to Bazel actions."""

def _android17_toolchain_repository_impl(ctx):
    workspace_root = ctx.path(ctx.attr.workspace_anchor).dirname
    config_override = ctx.os.environ.get("ANDROID17_TOOLCHAIN_CONFIG", "")
    config_path = ctx.path(config_override) if config_override else workspace_root.get_child("android-toolchain.json")
    if not config_path.exists:
        fail("Android toolchain not configured. Run tools/configure.py --sdk /path/to/sdk --ndk /path/to/ndk")
    config = json.decode(ctx.read(config_path))
    if config.get("schema_version") != 1:
        fail("Unsupported android-toolchain.json schema; rerun tools/configure.py")

    for field in ["sdk_root", "ndk_root", "host_tag", "build_tools", "platform_api", "native_api", "abi"]:
        if field not in config:
            fail("android-toolchain.json is missing " + field)

    # The official NDK repository and the CMake dependencies must use the same
    # installation, including after a local symlink is changed by hand.
    official_ndk = workspace_root.get_child("android-ndk")
    ctx.watch(official_ndk)
    if not official_ndk.exists or official_ndk.realpath != ctx.path(config["ndk_root"]).realpath:
        fail("The official android-ndk link differs from android-toolchain.json; rerun tools/configure.py")
    if config["native_api"] != 37:
        fail("The registered Android NDK toolchain requires native API 37")

    ctx.symlink(config["sdk_root"], "sdk")
    ctx.symlink(config["ndk_root"], "ndk")
    local_config = dict(config)
    local_config["sdk_root"] = "sdk"
    local_config["ndk_root"] = "ndk"
    local_config.pop("lief_prefix", None)
    local_config.pop("llvm_prefix", None)

    # The helper C++ headers ship beside the SDK AIDL compiler, not necessarily
    # inside the NDK. Keep the selected exact header tree as a declared input.
    if config.get("aidl_cpp_headers"):
        ctx.symlink(config["aidl_cpp_headers"], "aidl_cpp_headers")
        local_config["aidl_cpp_headers"] = "aidl_cpp_headers"
    if config.get("java_home"):
        ctx.symlink(config["java_home"], "jdk")
        local_config["java_home"] = "jdk"
    signing = config.get("signing")
    if signing:
        ctx.symlink(signing["keystore"], "signing.keystore")
        local_signing = dict(signing)
        local_signing["keystore"] = "signing.keystore"
        local_config["signing"] = local_signing

    ctx.file("toolchain.json", json.encode_indent(local_config) + "\n")
    # Native library compilation is independent of SDK packaging and signing.
    # Keep those files and unrelated configuration out of LLVM/LIEF cache keys.
    ctx.file("native-toolchain.json", json.encode_indent({
        "schema_version": 1,
        "ndk_root": "ndk",
        "platform_api": config["platform_api"],
        "native_api": config["native_api"],
        "abi": config["abi"],
    }) + "\n")
    ctx.file("lief-toolchain.cmake", """# Android input to rules_foreign_cc; host compiler flags are inapplicable.
foreach(variable CC CXX CFLAGS CXXFLAGS ASMFLAGS)
  unset(ENV{${variable}})
endforeach()
set(ANDROID_ABI %s CACHE STRING "" FORCE)
set(ANDROID_PLATFORM android-%s CACHE STRING "" FORCE)
set(ANDROID_STL c++_static CACHE STRING "" FORCE)
set(CMAKE_C_FLAGS "-ffunction-sections -fdata-sections" CACHE STRING "" FORCE)
set(CMAKE_CXX_FLAGS "-ffunction-sections -fdata-sections" CACHE STRING "" FORCE)
include("${CMAKE_CURRENT_LIST_DIR}/ndk/build/cmake/android.toolchain.cmake")
""" % (config["abi"], config["native_api"]))
    sdk_globs = [
        "sdk/build-tools/" + config["build_tools"] + "/**",
        "sdk/platforms/" + config.get("platform_directory", "android-" + str(config["platform_api"])) + "/android.jar",
    ]
    tool_globs = sdk_globs + [
        "ndk/toolchains/llvm/prebuilt/" + config["host_tag"] + "/**",
        "aidl_cpp_headers/**",
        "ndk/source.properties",
        "ndk/build/cmake/**",
        "ndk/meta/**",
        "jdk/**",
        "signing.keystore",
    ]
    ctx.file("BUILD.bazel", """load("@rules_cc//cc:cc_library.bzl", "cc_library")
package(default_visibility = ["//visibility:public"])
exports_files(["toolchain.json", "native-toolchain.json", "lief-toolchain.cmake"])
filegroup(
    name = "files",
    srcs = glob(%s, allow_empty = True) + ["toolchain.json", "lief-toolchain.cmake"],
)
cc_library(
    name = "aidl_cpp_headers",
    hdrs = glob(["aidl_cpp_headers/**/*.h"]),
    includes = ["aidl_cpp_headers"],
)
filegroup(name = "signing_files", srcs = glob(["signing.keystore"], allow_empty = True))
filegroup(name = "android_jar", srcs = ["sdk/platforms/%s/android.jar"])
filegroup(name = "readelf", srcs = ["ndk/toolchains/llvm/prebuilt/%s/bin/llvm-readelf"])
filegroup(
    name = "binder_link_stub_arm64",
    srcs = ["ndk/toolchains/llvm/prebuilt/%s/sysroot/usr/lib/aarch64-linux-android/37/libbinder_ndk.so"],
)
filegroup(
    name = "binder_link_stub_x86_64",
    srcs = ["ndk/toolchains/llvm/prebuilt/%s/sysroot/usr/lib/x86_64-linux-android/37/libbinder_ndk.so"],
)
filegroup(
    name = "native_dependency_files",
    srcs = glob([
        "ndk/toolchains/llvm/prebuilt/%s/**",
        "ndk/source.properties", "ndk/build/cmake/**", "ndk/meta/**",
    ]) + ["native-toolchain.json", "lief-toolchain.cmake"],
)
filegroup(
    name = "readelf_files",
    srcs = glob(["ndk/toolchains/llvm/prebuilt/%s/bin/*", "ndk/toolchains/llvm/prebuilt/%s/lib/**"]),
)
""" % (repr(tool_globs), config.get("platform_directory", "android-" + str(config["platform_api"])),
       config["host_tag"], config["host_tag"], config["host_tag"], config["host_tag"],
       config["host_tag"], config["host_tag"]))

android17_toolchain_repository = repository_rule(
    implementation = _android17_toolchain_repository_impl,
    attrs = {
        "workspace_anchor": attr.label(default = Label("//:MODULE.bazel"), allow_single_file = True),
    },
    environ = ["ANDROID17_TOOLCHAIN_CONFIG"],
    local = True,
    configure = True,
)
