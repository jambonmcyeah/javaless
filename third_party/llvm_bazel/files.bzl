"""Versioned build definitions applied to the pinned LLVM source repository."""

def llvm_bazel_overlay_path(path):
    # Build templates must not create nested packages in this repository.
    return "overlay/" + path + (".in" if path.endswith("BUILD.bazel") else "")

LLVM_BAZEL_OVERLAY_FILES = [
    "BUILD.bazel",
    "vars.bzl",
    "workspace_root.bzl",
    "llvm/BUILD.bazel",
    "llvm/binary_alias.bzl",
    "llvm/cc_plugin_library.bzl",
    "llvm/config.bzl",
    "llvm/enum_targets_gen.bzl",
    "llvm/lit_test.bzl",
    "llvm/targets.bzl",
    "llvm/tblgen.bzl",
    "llvm/include/llvm/Config/config.h",
    "llvm/include/llvm/Config/llvm-config.h",
    "lld/BUILD.bazel",
]
