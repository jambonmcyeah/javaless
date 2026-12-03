#include "runtime/framework_calls.h"

#include "common/framework_protocol.h"
#include "runtime/parcel_reader.h"
#include "runtime/platform_binder.h"

#include <javaless/backend/ndk/parcel.hpp>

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

jl::backend::android17::Provider::Result<bool> finishActivity(
    const ndk::SpAIBinder& controller, const ndk::SpAIBinder& token,
    int32_t result_code, int32_t finish_task) noexcept {
  const auto failed = [](std::string message, int native_code = 0) noexcept
      -> jl::backend::android17::Provider::Result<bool> {
    return std::unexpected(jl::backend::android17::Provider::Error{
        jl::backend::android17::Provider::ErrorCode::platform_error(), std::move(message), native_code});
  };
  std::string association_error;
  if (!associateRemote(controller, kActivityClientController, &association_error))
    return failed(std::move(association_error));

  ndk::ScopedAParcel input;
  auto status = AIBinder_prepareTransaction(controller.get(), input.getR());
  if (status != STATUS_OK) return failed("finishActivity: prepareTransaction failed", status);
  status = AParcel_writeStrongBinder(input.get(), token.get());
  if (status != STATUS_OK) return failed("finishActivity: writing the activity token failed", status);
  jl::backend::ndk::ParcelWriter writer(input.get());
  // Null result Intent presence, followed by the finish-task policy.
  for (const auto value : {result_code, int32_t{0}, finish_task}) {
    if (const auto written = writer.write_i32(value); !written)
      return failed("finishActivity: writing request failed", written.error().native_status);
  }

  ndk::ScopedAParcel output;
  status = AIBinder_transact(controller.get(),
      FrameworkCode(FrameworkMethod::ActivityClientControllerFinishActivity),
      input.getR(), output.getR(), 0);
  if (status != STATUS_OK) return failed("finishActivity: transaction failed", status);
  ndk::ScopedAStatus remote;
  status = AParcel_readStatusHeader(output.get(), remote.getR());
  if (status != STATUS_OK) return failed("finishActivity: reading status failed", status);
  if (!remote.isOk()) {
    const auto code = remote.getExceptionCode() == EX_SECURITY
        ? jl::backend::android17::Provider::ErrorCode::permission_denied()
        : jl::backend::android17::Provider::ErrorCode::platform_error();
    return std::unexpected(jl::backend::android17::Provider::Error{
        code, remote.getDescription(), remote.getExceptionCode()});
  }
  jl::backend::ndk::ParcelReader reply(output.get());
  auto accepted = reply.read_bool();
  if (!accepted) return failed("finishActivity: invalid reply", accepted.error().native_status);
  return *accepted;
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
