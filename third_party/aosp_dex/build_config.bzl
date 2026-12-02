"""The selected AOSP DEX source closure; all paths are package-relative."""

AOSP_DEX_INCLUDE_DIRS = [
    "include",
    "upstream/art/libdexfile",
    "upstream/art/libartbase",
    "upstream/libnativehelper/include_jni",
]

AOSP_DEX_DEFINES = ["ART_PAGE_SIZE_AGNOSTIC=1"]

AOSP_DEX_LINKOPTS = ["-lz"]

AOSP_DEX_SRCS = [
    ":enum_operators",
    "adapters/memory_dex_file_loader.cpp",
    "upstream/art/libdexfile/dex/descriptors_names.cc",
    "upstream/art/libdexfile/dex/dex_file.cc",
    "upstream/art/libdexfile/dex/dex_file_exception_helpers.cc",
    "upstream/art/libdexfile/dex/dex_file_verifier.cc",
    "upstream/art/libdexfile/dex/dex_instruction.cc",
    "upstream/art/libdexfile/dex/modifiers.cc",
    "upstream/art/libdexfile/dex/primitive.cc",
    "upstream/art/libdexfile/dex/signature.cc",
    "upstream/art/libdexfile/dex/standard_dex_file.cc",
    "upstream/art/libdexfile/dex/utf.cc",
]
