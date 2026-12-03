#pragma once

#include <android/binder_auto_utils.h>
#include <cstdint>

namespace backend::android17::os::detail { class PlatformBinder; }

namespace backend::android17::app::detail {

// Replaces this POC's own stale activity/task after a same-PID framework exec.
// Uses the newly attached IApplicationThread, normal app-UID authorization, and
// an explicit component. Returns ActivityManager's start result; transport and
// parcel failures throw WireError. The caller must issue this at most once.
int32_t requestOwnActivityRestart(const backend::android17::os::detail::PlatformBinder& platform,
                                  const ::ndk::SpAIBinder& application_thread);

}  // namespace backend::android17::app::detail
