// SPDX-License-Identifier: Apache-2.0
// The Linux host implements the upstream SDK logging ABI with a real stderr sink.
#include <android/log.h>

#include <cstdarg>
#include <cstdio>

extern "C" int __android_log_print(int, const char*, const char* format, ...) noexcept {
    va_list arguments;
    va_start(arguments, format);
    const int written = std::vfprintf(stderr, format, arguments);
    va_end(arguments);
    return written;
}
