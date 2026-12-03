"""Pinned Android 17 semantic schemas and synchronized native codec outputs."""

load("@rules_cc//cc:cc_library.bzl", "cc_library")
load("//tools/aidl_codegen:defs.bzl", "aidl_bindings")

def android17_rect_codec_bindings():
    """Called from the root package; these generated headers are real APK inputs."""
    native.filegroup(
        name = "android17_rect_source_inputs",
        srcs = [
            "src/backend/android17/os/protocol/android/graphics/Rect.aidl",
            "src/backend/android17/os/protocol/semantic/android/graphics/Rect.aidl",
            "src/backend/android17/os/protocol/semantic/rect-projection.json",
            "tests/frameworks/nothing-metroid/framework.jar",
            "tests/frameworks/pixel-6/framework.jar",
        ],
    )
    aidl_bindings(
        name = "android17_rect_bindings",
        generator = "//:android17_codec_generator",
        srcs = ["src/backend/android17/os/protocol/android/graphics/Rect.aidl"],
        include_roots = ["src/backend/android17/os/protocol"],
        platform = "android17",
        revision = "94b4c163b7dfe5ce3607f7bb8456f9573f7de57d",
        unit = "android17_rect",
        semantic_projection = "src/backend/android17/os/protocol/semantic/rect-projection.json",
        semantic_schemas = ["src/backend/android17/os/protocol/semantic/android/graphics/Rect.aidl"],
        semantic_evidence = [
            "tests/frameworks/nothing-metroid/framework.jar",
            "tests/frameworks/pixel-6/framework.jar",
        ],
    )
    native.filegroup(
        name = "android17_rect_c",
        srcs = [":android17_rect_bindings"],
        output_group = "c",
    )
    native.filegroup(
        name = "android17_rect_cpp",
        srcs = [":android17_rect_bindings"],
        output_group = "cpp",
    )
    native.filegroup(
        name = "android17_rect_llvm_header",
        srcs = [":android17_rect_bindings"],
        output_group = "llvm",
    )
    cc_library(
        name = "android17_rect_abi",
        hdrs = [":android17_rect_c", ":android17_rect_cpp"],
        deps = [":codec_abi"],
    )
    cc_library(
        name = "android17_rect_llvm",
        hdrs = [":android17_rect_llvm_header"],
        deps = [":android17_rect_abi", ":codec_schema"],
    )
