#include "runtime/framework/framework_calls.hpp"

#include "common/framework/framework_protocol.hpp"
#include "runtime/parcel/parcel_reader.hpp"
#include "runtime/binder/platform_binder.hpp"

#include <string>

namespace execapp::framework {
namespace {

constexpr char kActivityManager[] = "android.app.IActivityManager";
constexpr char kActivityTaskManager[] = "android.app.IActivityTaskManager";
constexpr char kActivityClientController[] = "android.app.IActivityClientController";
constexpr char kWindowManager[] = "android.view.IWindowManager";

BinderCall prepare(const ndk::SpAIBinder& target, const char* descriptor) {
  std::string error;
  if (!associateRemote(target, descriptor, &error)) throw WireError(error);
  return BinderCall(target);
}

void send(BinderCall& call, const char* descriptor, FrameworkMethod method,
          bool oneway = false) {
  const auto code = FrameworkCode(method);
  try {
    call.transact(code, oneway);
  } catch (const WireError& error) {
    throw WireError(std::string(descriptor) + "." + FrameworkMethodName(descriptor, code) +
                    " code=" + std::to_string(code) + ": " + error.what());
  }
}

void sendToken(const ndk::SpAIBinder& controller, const ndk::SpAIBinder& token,
               FrameworkMethod method, bool oneway) {
  auto call = prepare(controller, kActivityClientController);
  writeBinder(call.input(), token);
  send(call, kActivityClientController, method, oneway);
}

}  // namespace

void attachApplication(const ndk::SpAIBinder& manager,
                       const ndk::SpAIBinder& application_thread, int64_t start_seq) {
  auto call = prepare(manager, kActivityManager);
  writeBinder(call.input(), application_thread);
  writeLong(call.input(), start_seq);
  send(call, kActivityManager, FrameworkMethod::ActivityManagerAttachApplication);
}

void finishAttachApplication(const ndk::SpAIBinder& manager, int64_t start_seq,
                             int64_t application_on_create_ns) {
  auto call = prepare(manager, kActivityManager);
  writeLong(call.input(), start_seq);
  writeLong(call.input(), application_on_create_ns);
  send(call, kActivityManager, FrameworkMethod::ActivityManagerFinishAttachApplication);
}

ndk::SpAIBinder getActivityClientController(const ndk::SpAIBinder& task_manager) {
  auto call = prepare(task_manager, kActivityTaskManager);
  send(call, kActivityTaskManager, FrameworkMethod::ActivityTaskManagerGetActivityClientController);
  ParcelReader reply(call.reply());
  return reply.binder(true);
}

void activityIdle(const ndk::SpAIBinder& controller, const ndk::SpAIBinder& token) {
  auto call = prepare(controller, kActivityClientController);
  writeBinder(call.input(), token);
  writeInt(call.input(), 0);  // Null Configuration presence, not a configuration payload.
  writeInt(call.input(), 0);  // stopProfiling=false.
  send(call, kActivityClientController, FrameworkMethod::ActivityClientControllerActivityIdle, true);
}

void activityResumed(const ndk::SpAIBinder& controller, const ndk::SpAIBinder& token) {
  auto call = prepare(controller, kActivityClientController);
  writeBinder(call.input(), token);
  writeInt(call.input(), 0);  // handleSplashScreenExit=false; WMS owns splash removal.
  send(call, kActivityClientController, FrameworkMethod::ActivityClientControllerActivityResumed, true);
}

void activityTopResumedStateLost(const ndk::SpAIBinder& controller,
                                 const ndk::SpAIBinder& token) {
  sendToken(controller, token, FrameworkMethod::ActivityClientControllerActivityTopResumedStateLost,
             false);
}

void activityPaused(const ndk::SpAIBinder& controller, const ndk::SpAIBinder& token) {
  sendToken(controller, token, FrameworkMethod::ActivityClientControllerActivityPaused, false);
}

void activityStopped(const ndk::SpAIBinder& controller, const ndk::SpAIBinder& token) {
  auto call = prepare(controller, kActivityClientController);
  writeBinder(call.input(), token);
  writeInt(call.input(), 0);  // Null Bundle state.
  writeInt(call.input(), 0);  // Null PersistableBundle.
  writeInt(call.input(), 0);  // Null HandoffActivityData.
  writeInt(call.input(), 0);  // Null CharSequence description.
  send(call, kActivityClientController, FrameworkMethod::ActivityClientControllerActivityStopped, true);
}

void activityDestroyed(const ndk::SpAIBinder& controller, const ndk::SpAIBinder& token) {
  sendToken(controller, token, FrameworkMethod::ActivityClientControllerActivityDestroyed, true);
}

bool finishActivity(const ndk::SpAIBinder& controller, const ndk::SpAIBinder& token,
                    int32_t result_code, int32_t finish_task) {
  auto call = prepare(controller, kActivityClientController);
  writeBinder(call.input(), token);
  writeInt(call.input(), result_code);
  writeInt(call.input(), 0);  // Null result Intent presence.
  writeInt(call.input(), finish_task);
  send(call, kActivityClientController, FrameworkMethod::ActivityClientControllerFinishActivity);
  ParcelReader reply(call.reply());
  return reply.boolean();
}

ndk::SpAIBinder openWindowSession(const ndk::SpAIBinder& window_manager,
                                  const ndk::SpAIBinder& callback) {
  auto call = prepare(window_manager, kWindowManager);
  writeBinder(call.input(), callback);
  send(call, kWindowManager, FrameworkMethod::WindowManagerOpenSession);
  ParcelReader reply(call.reply());
  return reply.binder(true);
}

}  // namespace execapp::framework
