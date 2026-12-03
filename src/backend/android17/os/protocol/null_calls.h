#pragma once

#include <aidl/android/app/IActivityClientController.h>

namespace backend::android17::os::detail {

// The private framework interfaces use null Parcelable presence markers here.
// Keep the literal zero slots behind these wrappers; they are not payload values.
inline ::ndk::ScopedAStatus activityIdleNull(
    aidl::android::app::IActivityClientController& controller,
    const ::ndk::SpAIBinder& token, bool stop_profiling = false) {
  return controller.activityIdleNull(token, 0, stop_profiling);
}

inline ::ndk::ScopedAStatus activityStoppedNull(
    aidl::android::app::IActivityClientController& controller,
    const ::ndk::SpAIBinder& token) {
  return controller.activityStoppedNull(token, 0, 0, 0, 0);
}

inline ::ndk::ScopedAStatus finishActivityNull(
    aidl::android::app::IActivityClientController& controller,
    const ::ndk::SpAIBinder& token, int32_t result_code, int32_t finish_task,
    bool* accepted) {
  return controller.finishActivityNull(token, result_code, 0, finish_task, accepted);
}

}  // namespace backend::android17::os::detail
