"""Declare a version-checked, content-tracked system LLVM installation."""

def _system_llvm_repository_impl(ctx):
    python = ctx.which("python3")
    requested = ctx.getenv("EXECAPP_LLVM_CONFIG")
    lld_prefix = ctx.getenv("EXECAPP_LLD_PREFIX")
    ctx.getenv("CXX")  # The small installed-library ABI/version probe uses CXX.
    config = ctx.path(requested) if requested else ctx.which("llvm-config-17")
    if not python or not config:
        fail("Install LLVM/LLD 17 development files and tools (Ubuntu: llvm-17-dev llvm-17 liblld-17-dev), or set EXECAPP_LLVM_CONFIG and EXECAPP_LLD_PREFIX")
    arguments = [
        python, ctx.path(ctx.attr._configure), "configure",
        "--llvm-config", config, "--output", ctx.path("."),
    ]
    if lld_prefix:
        arguments += ["--lld-prefix", lld_prefix]
    configured = ctx.execute(arguments, timeout = 600)
    if configured.return_code:
        fail("Could not configure system LLVM: " + configured.stderr)
    metadata = json.decode(configured.stdout)
    for path in metadata["watch_files"]:
        ctx.watch(path)
    for path in metadata["watch_trees"]:
        ctx.watch_tree(path)
    manifest = json.decode(ctx.read("llvm-system.json"))
    ctx.symlink(ctx.path(ctx.attr._system_headers), "system_headers.bzl")
    build = """load("@rules_cc//cc:cc_import.bzl", "cc_import")
load("@rules_cc//cc:cc_library.bzl", "cc_library")
load(":system_headers.bzl", "system_headers")
package(default_visibility = ["//visibility:public"])
exports_files(["llvm-system.json", "bin/llvm-tblgen"])
filegroup(name = "files", srcs = glob(["include/**", "lib/**", "bin/**"]) + ["llvm-system.json"])
# TableGen actions need the recorded executable and its shared-library runtime,
# not the host development headers or LLD static archives.
filegroup(name = "tablegen_runtime", srcs = glob(["lib/*.so", "lib/*.so.*"]) + ["llvm-system.json"])
system_headers(name = "llvm_headers", hdrs = glob(["include/llvm/**", "include/llvm-c/**"]), includes = ["include"])
system_headers(name = "lld_headers", hdrs = glob(["include/lld/**"]), includes = ["include"])
"""
    llvm_imports = []
    for index, library in enumerate(manifest["shared_libraries"]):
        name = "llvm_shared_" + str(index)
        llvm_imports.append(":" + name)
        build += "cc_import(name = %r, shared_library = %r)\n" % (name, library)
    build += """cc_library(
    name = "llvm",
    defines = %r,
    deps = %r,
    linkopts = %r,
    data = glob(["lib/*.so", "lib/*.so.*"]) + ["llvm-system.json"],
)
""" % ([flag[2:] for flag in manifest["preprocessor_flags"] if flag.startswith("-D")], llvm_imports + [":llvm_headers"], manifest["system_libraries"])
    lld_imports = []
    for index, library in enumerate(manifest["lld_static_libraries"]):
        name = "lld_static_" + str(index)
        lld_imports.append(":" + name)
        build += "cc_import(name = %r, static_library = %r)\n" % (name, library)
    build += """cc_library(
    name = "lld_elf",
    deps = %r,
    linkopts = %r,
)
""" % (lld_imports + [":llvm", ":lld_headers"], manifest["lld_system_libraries"])
    ctx.file("BUILD.bazel", build)

system_llvm_repository = repository_rule(
    implementation = _system_llvm_repository_impl,
    attrs = {
        "_configure": attr.label(default = Label("//:tools/system_llvm.py"), allow_single_file = True),
        "_system_headers": attr.label(default = Label("//build_defs:system_headers.bzl"), allow_single_file = True),
    },
    local = True,
    configure = True,
)
