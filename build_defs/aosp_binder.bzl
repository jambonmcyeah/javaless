"""Native Binder/libutils archive provenance for the owned pre-exec reader."""

load(":aosp_native.bzl", "aosp_native_dependency")
load("//third_party/aosp_binder:build_config.bzl", "AOSP_BINDER_INCLUDE_DIRS")
load("//third_party/android_support:build_config.bzl", "ANDROID_BASE_INCLUDE_DIRS")

def aosp_binder_dependency(name, platform, **kwargs):
    aosp_native_dependency(
        name = name,
        platform = platform,
        kind = "aosp_binder",
        display_name = "AOSP Binder and libutils subset",
        dependency = "//third_party/aosp_binder:binder_kernel",
        source_manifest = "//third_party/aosp_binder:UPSTREAM.json",
        source_files = "//third_party/aosp_binder:source_files",
        include_roots = (["third_party/aosp_binder/" + path for path in AOSP_BINDER_INCLUDE_DIRS] +
                         (["third_party/aosp_binder/host_include"] if platform == "host" else []) +
                         ["third_party/android_support/" + path for path in ANDROID_BASE_INCLUDE_DIRS]),
        **kwargs
    )
