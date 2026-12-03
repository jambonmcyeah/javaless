#include "backend/android17/app/runtime/framework_calls.hpp"

#include "backend/android17/os/protocol/framework_protocol.hpp"
#include "backend/android17/os/parcel/parcel_reader.hpp"
#include "backend/android17/os/runtime/platform_binder.hpp"

#include <string>

namespace backend::android17::app::detail::framework {
namespace {

constexpr char kActivityManager[] = "android.app.IActivityManager";
constexpr char kActivityTaskManager[] = "android.app.IActivityTaskManager";
constexpr char kActivityClientController[] = "android.app.IActivityClientController";
constexpr char kWindowManager[] = "android.view.IWindowManager";

backend::android17::os::detail::BinderCall prepare(const ::ndk::SpAIBinder& target, const char* descriptor) {
  std::string error;
  if (!backend::android17::os::detail::associateRemote(target, descriptor, &error)) throw backend::android17::os::detail::WireError(error);
  return backend::android17::os::detail::BinderCall(target);
}

void send(backend::android17::os::detail::BinderCall& call, const char* descriptor, backend::android17::os::detail::FrameworkMethod method,
          bool oneway = false) {
  const auto code = backend::android17::os::detail::FrameworkCode(method);
  try {
    call.transact(code, oneway);
  } catch (const backend::android17::os::detail::WireError& error) {
    throw backend::android17::os::detail::WireError(std::string(descriptor) + "." + backend::android17::os::detail::FrameworkMethodName(descriptor, code) +
                    " code=" + std::to_string(code) + ": " + error.what());
  }
}

void sendToken(const ::ndk::SpAIBinder& controller, const ::ndk::SpAIBinder& token,
               backend::android17::os::detail::FrameworkMethod method, bool oneway) {
  auto call = prepare(controller, kActivityClientController);
  backend::android17::os::detail::writeBinder(call.input(), token);
  send(call, kActivityClientController, method, oneway);
}

}  // namespace

void attachApplication(const ::ndk::SpAIBinder& manager,
                       const ::ndk::SpAIBinder& application_thread, int64_t start_seq) {
  auto call = prepare(manager, kActivityManager);
  backend::android17::os::detail::writeBinder(call.input(), application_thread);
  backend::android17::os::detail::writeLong(call.input(), start_seq);
  send(call, kActivityManager, backend::android17::os::detail::FrameworkMethod::ActivityManagerAttachApplication);
}

void finishAttachApplication(const ::ndk::SpAIBinder& manager, int64_t start_seq,
                             int64_t application_on_create_ns) {
  auto call = prepare(manager, kActivityManager);
  backend::android17::os::detail::writeLong(call.input(), start_seq);
  backend::android17::os::detail::writeLong(call.input(), application_on_create_ns);
  send(call, kActivityManager, backend::android17::os::detail::FrameworkMethod::ActivityManagerFinishAttachApplication);
}

::ndk::SpAIBinder getActivityClientController(const ::ndk::SpAIBinder& task_manager) {
  auto call = prepare(task_manager, kActivityTaskManager);
  send(call, kActivityTaskManager, backend::android17::os::detail::FrameworkMethod::ActivityTaskManagerGetActivityClientController);
  backend::android17::os::detail::ParcelReader reply(call.reply());
  return reply.binder(true);
}

void activityIdle(const ::ndk::SpAIBinder& controller, const ::ndk::SpAIBinder& token) {
  auto call = prepare(controller, kActivityClientController);
  backend::android17::os::detail::writeBinder(call.input(), token);
  backend::android17::os::detail::writeInt(call.input(), 0);  // Null Configuration presence, not a configuration payload.
  backend::android17::os::detail::writeInt(call.input(), 0);  // stopProfiling=false.
  send(call, kActivityClientController, backend::android17::os::detail::FrameworkMethod::ActivityClientControllerActivityIdle, true);
}

void activityResumed(const ::ndk::SpAIBinder& controller, const ::ndk::SpAIBinder& token) {
  auto call = prepare(controller, kActivityClientController);
  backend::android17::os::detail::writeBinder(call.input(), token);
  backend::android17::os::detail::writeInt(call.input(), 0);  // handleSplashScreenExit=false; WMS owns splash removal.
  send(call, kActivityClientController, backend::android17::os::detail::FrameworkMethod::ActivityClientControllerActivityResumed, true);
}

void activityTopResumedStateLost(const ::ndk::SpAIBinder& controller,
                                 const ::ndk::SpAIBinder& token) {
  sendToken(controller, token, backend::android17::os::detail::FrameworkMethod::ActivityClientControllerActivityTopResumedStateLost,
             false);
}

void activityPaused(const ::ndk::SpAIBinder& controller, const ::ndk::SpAIBinder& token) {
  sendToken(controller, token, backend::android17::os::detail::FrameworkMethod::ActivityClientControllerActivityPaused, false);
}

void activityStopped(const ::ndk::SpAIBinder& controller, const ::ndk::SpAIBinder& token) {
  auto call = prepare(controller, kActivityClientController);
  backend::android17::os::detail::writeBinder(call.input(), token);
  backend::android17::os::detail::writeInt(call.input(), 0);  // Null Bundle state.
  backend::android17::os::detail::writeInt(call.input(), 0);  // Null PersistableBundle.
  backend::android17::os::detail::writeInt(call.input(), 0);  // Null HandoffActivityData.
  backend::android17::os::detail::writeInt(call.input(), 0);  // Null CharSequence description.
  send(call, kActivityClientController, backend::android17::os::detail::FrameworkMethod::ActivityClientControllerActivityStopped, true);
}

void activityDestroyed(const ::ndk::SpAIBinder& controller, const ::ndk::SpAIBinder& token) {
  sendToken(controller, token, backend::android17::os::detail::FrameworkMethod::ActivityClientControllerActivityDestroyed, true);
}

bool finishActivity(const ::ndk::SpAIBinder& controller, const ::ndk::SpAIBinder& token,
                    int32_t result_code, int32_t finish_task) {
  auto call = prepare(controller, kActivityClientController);
  backend::android17::os::detail::writeBinder(call.input(), token);
  backend::android17::os::detail::writeInt(call.input(), result_code);
  backend::android17::os::detail::writeInt(call.input(), 0);  // Null result Intent presence.
  backend::android17::os::detail::writeInt(call.input(), finish_task);
  send(call, kActivityClientController, backend::android17::os::detail::FrameworkMethod::ActivityClientControllerFinishActivity);
  backend::android17::os::detail::ParcelReader reply(call.reply());
  return reply.boolean();
}

::ndk::SpAIBinder openWindowSession(const ::ndk::SpAIBinder& window_manager,
                                  const ::ndk::SpAIBinder& callback) {
  auto call = prepare(window_manager, kWindowManager);
  backend::android17::os::detail::writeBinder(call.input(), callback);
  send(call, kWindowManager, backend::android17::os::detail::FrameworkMethod::WindowManagerOpenSession);
  backend::android17::os::detail::ParcelReader reply(call.reply());
  return reply.binder(true);
}

}  // namespace backend::android17::app::detail::framework
