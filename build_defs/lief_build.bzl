"""Build LIEF with rules_foreign_cc and publish its normalized installation."""

load("@execapp_lief_source//:build_config.bzl", "LIEF_BUILD_ENV", "LIEF_BUNDLED_ARCHIVES", "LIEF_CMAKE_OPTIONS")
load("@rules_foreign_cc//foreign_cc:defs.bzl", "cmake")
load(":native_dependencies.bzl", "native_foreign_install")

def lief_dependency(
        name,
        platform = "host",
        toolchain_config = None,
        toolchain_files = None,
        toolchain_file = None,
        visibility = None):
    """Declare a source-built host/Android LIEF dependency in the APK/test DAG.

    Android uses the SDK repository's CMake wrapper. The wrapper clears foreign
    host compiler environment flags before including the NDK toolchain. Labels
    are resolved only for Android targets; host tests require no SDK or NDK.
    """
    if platform not in ["host", "android"]:
        fail("LIEF platform must be host or android")
    if platform == "android" and (not toolchain_config or not toolchain_files or not toolchain_file):
        fail("Android LIEF requires its toolchain config, declared files, and CMake wrapper")
    if platform == "host" and (toolchain_config or toolchain_files or toolchain_file):
        fail("Host LIEF must not depend on Android toolchain files")

    cache = dict(LIEF_CMAKE_OPTIONS)
    cache.update({
        "CMAKE_BUILD_TYPE": "MinSizeRel",
        "CMAKE_INSTALL_LIBDIR": "lib",
        "CMAKE_POSITION_INDEPENDENT_CODE": "ON",
        "CMAKE_C_FLAGS": "-ffunction-sections -fdata-sections",
        "CMAKE_CXX_FLAGS": "-ffunction-sections -fdata-sections",
        "FETCHCONTENT_UPDATES_DISCONNECTED": "ON",
    })
    env = dict(LIEF_BUILD_ENV)
    data = ["@execapp_lief_source//:source.json", "//:third_party/lief.lock.json"]
    for archive in LIEF_BUNDLED_ARCHIVES:
        label = "@execapp_lief_source//:src/" + archive["path"]
        data.append(label)
        # rules_foreign_cc expands execpath into an absolute input path before
        # changing directories. FetchContent only unpacks these pinned ZIPs.
        cache[archive["cmake_url_variable"]] = "$(execpath " + label + ")"

    if platform == "android":
        data += [toolchain_config, toolchain_files, toolchain_file]
        cache.update({
            "CMAKE_TOOLCHAIN_FILE": "$(execpath " + str(toolchain_file) + ")",
            "CMAKE_SYSTEM_NAME": "Android",
            "CMAKE_SYSTEM_PROCESSOR": "",
            "CMAKE_AR": "",
            "CMAKE_RANLIB": "",
            "CMAKE_CXX_LINK_EXECUTABLE": "",
            "CMAKE_C_ARCHIVE_CREATE": "",
            "CMAKE_CXX_ARCHIVE_CREATE": "",
            "CMAKE_EXE_LINKER_FLAGS": "",
            "CMAKE_MODULE_LINKER_FLAGS": "",
            "CMAKE_SHARED_LINKER_FLAGS": "",
            "CMAKE_STATIC_LINKER_FLAGS": "",
        })
        env.update({"CC": "", "CXX": "", "CFLAGS": "", "CXXFLAGS": "", "ASMFLAGS": ""})

    foreign_name = name + "_cmake"
    cmake(
        name = foreign_name,
        lib_source = "@execapp_lief_source//:all_srcs",
        cache_entries = cache,
        env = env,
        build_data = data,
        generate_args = ["-G Ninja"],
        build_args = ["--parallel", "2"],
        generate_crosstool_file = platform == "host",
        configuration = "MinSizeRel",
        targets = ["LIB_LIEF"],
        install = True,
        out_include_dir = "include",
        out_lib_dir = "lib",
        out_static_libs = ["libLIEF.a"],
        set_file_prefix_map = True,
        visibility = ["//visibility:private"],
    )
    arguments = {
        "name": name,
        "dependency": ":" + foreign_name,
        "platform": platform,
        "source_manifest": "@execapp_lief_source//:source.json",
        "lock": "//:third_party/lief.lock.json",
        "finalizer": "//:tools/build_lief.py",
        "visibility": visibility,
    }
    if platform == "android":
        arguments.update({"toolchain_config": toolchain_config, "toolchain_files": toolchain_files})
    native_foreign_install(**arguments)
