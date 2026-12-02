"""Native AOSP DEX archives and provenance for bootstrap and host tests."""

load(":aosp_native.bzl", "aosp_native_dependency")
load("//third_party/aosp_dex:build_config.bzl", "AOSP_DEX_INCLUDE_DIRS")
load("//third_party/android_support:build_config.bzl", "ANDROID_BASE_INCLUDE_DIRS")

def aosp_dex_dependency(name, platform, **kwargs):
    aosp_native_dependency(
        name = name,
        platform = platform,
        kind = "aosp_dex",
        display_name = "AOSP libdexfile subset",
        dependency = "//third_party/aosp_dex:dexfile",
        source_manifest = "//third_party/aosp_dex:UPSTREAM.json",
        source_files = "//third_party/aosp_dex:source_files",
        include_roots = (["third_party/aosp_dex/" + path for path in AOSP_DEX_INCLUDE_DIRS] +
                         ["third_party/android_support/" + path for path in ANDROID_BASE_INCLUDE_DIRS]),
        **kwargs
    )
