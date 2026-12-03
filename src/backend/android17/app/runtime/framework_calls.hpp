#pragma once

#include <android/binder_auto_utils.h>

#include <cstdint>

namespace backend::android17::app::detail::framework {

// Small private-framework calls using the installed, device-derived transaction
// IDs. Payloads retain the reviewed Android 17 shapes. These wrappers replace
// generated NDK proxies whose transaction numbers were fixed at compile time.
void attachApplication(const ::ndk::SpAIBinder& manager,
                       const ::ndk::SpAIBinder& application_thread, int64_t start_seq);
void finishAttachApplication(const ::ndk::SpAIBinder& manager, int64_t start_seq,
                             int64_t application_on_create_ns);
::ndk::SpAIBinder getActivityClientController(const ::ndk::SpAIBinder& task_manager);
void activityIdle(const ::ndk::SpAIBinder& controller, const ::ndk::SpAIBinder& token);
void activityResumed(const ::ndk::SpAIBinder& controller, const ::ndk::SpAIBinder& token);
void activityTopResumedStateLost(const ::ndk::SpAIBinder& controller,
                                 const ::ndk::SpAIBinder& token);
void activityPaused(const ::ndk::SpAIBinder& controller, const ::ndk::SpAIBinder& token);
void activityStopped(const ::ndk::SpAIBinder& controller, const ::ndk::SpAIBinder& token);
void activityDestroyed(const ::ndk::SpAIBinder& controller, const ::ndk::SpAIBinder& token);
bool finishActivity(const ::ndk::SpAIBinder& controller, const ::ndk::SpAIBinder& token,
                    int32_t result_code, int32_t finish_task);
::ndk::SpAIBinder openWindowSession(const ::ndk::SpAIBinder& window_manager,
                                  const ::ndk::SpAIBinder& callback);

}  // namespace backend::android17::app::detail::framework
