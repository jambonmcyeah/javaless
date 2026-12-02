"""Shared, selected libbase sources used by the DEX and Binder ports."""

ANDROID_BASE_INCLUDE_DIRS = ["upstream/libbase/include"]

ANDROID_BASE_LINKOPTS = select({
    "@platforms//os:android": ["-llog"],
    "//conditions:default": [],
})

ANDROID_BASE_SRCS = [
    "adapters/logging.cpp",
    "upstream/libbase/file.cpp",
    "upstream/libbase/parsebool.cpp",
    "upstream/libbase/posix_strerror_r.cpp",
    "upstream/libbase/properties.cpp",
    "upstream/libbase/stringprintf.cpp",
    "upstream/libbase/strings.cpp",
    "upstream/libbase/threads.cpp",
]
