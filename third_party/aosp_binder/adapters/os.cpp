// SPDX-License-Identifier: Apache-2.0
// Platform adaptation for the upstream OS.h ABI. No service or Binder transport
// operations are implemented here. Fallible upstream ABI calls return errno.
#include "../upstream/frameworks-native/libs/binder/OS.h"

#include <binder/PortConfig.h>
#include <utils/misc.h>

#include <cerrno>
#include <fcntl.h>
#include <sys/syscall.h>
#include <unistd.h>

#if defined(__ANDROID__)
#include <android/trace.h>
#endif

namespace android::binder::os {

void trace_begin(uint64_t, const char* name) noexcept {
#if defined(__ANDROID__)
    ATrace_beginSection(name);
#else
    (void)name;
#endif
}

void trace_end(uint64_t) noexcept {
#if defined(__ANDROID__)
    ATrace_endSection();
#endif
}

void trace_int(uint64_t, const char* name, int32_t value) noexcept {
#if defined(__ANDROID__)
    ATrace_setCounter(name, value);
#else
    (void)name;
    (void)value;
#endif
}

uint64_t get_trace_enabled_tags() noexcept {
#if defined(__ANDROID__)
    return ATrace_isEnabled() ? UINT64_MAX : 0;
#else
    return 0;  // No Android tracing backend exists on the host.
#endif
}

uint64_t GetThreadId() noexcept {
    return static_cast<uint64_t>(syscall(SYS_gettid));
}

bool report_sysprop_change() noexcept {
    // Upstream callback registration has a C function-pointer ABI. An unexpected
    // exception from a callback or its implementation is intentionally fatal.
    android::report_sysprop_change();
    return true;
}

#if !JAVALESS_BINDER_ENABLE_RPC
// The RPC-enabled build obtains this same implementation from OS_unix_base.cpp.
status_t dupFileDescriptor(int old_fd, int* new_fd) noexcept {
    const int result = fcntl(old_fd, F_DUPFD_CLOEXEC, 0);
    if (result < 0) return -errno;
    *new_fd = result;
    return OK;
}
#endif

}  // namespace android::binder::os
