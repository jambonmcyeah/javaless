#include "common/bootstrap_state.h"
#include "common/framework_protocol.h"
#include "common/native_parcel.h"
#include "runtime/activity_restart.h"
#include "runtime/client_transaction.h"
#include "runtime/framework_calls.h"
#include "runtime/log.h"
#include "runtime/platform_binder.h"
#include "integration/android17/sdk_input.h"
#include "integration/android17/sdk_lifecycle.h"
#include "runtime/window_session.h"
#include "protocol_ids.h"

#include <javaless/app/activity_session.hpp>
#include <javaless/integration/context.hpp>

#include <android/api-level.h>
#include <android/binder_ibinder.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/prctl.h>
#include <sys/system_properties.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace execapp {
namespace android17 = jl::backend::android17;
namespace {

struct Message {
  enum class Kind { Bound, Transaction, Window, Exit, Failure } kind;
  std::vector<ClientEvent> events;
  std::string error;
  std::map<std::string, ndk::SpAIBinder> services = {};
};

void require(jl::Status<> status, std::string_view operation) {
  if (!status) throw WireError(std::string(operation) + ": " + status.error().message);
}

} // namespace

class Runtime final {
 public:
  Runtime(const LaunchOptions& options, std::unique_ptr<jl::app::Activity<>> activity) noexcept
      : options_(options), wake_fd_(eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)),
        backend_state_(*this, "dev.execapp", {
            android17::Provider::Capability::activity_lifecycle(),
            android17::Provider::Capability::software_window(),
            android17::Provider::Capability::primary_pointer(),
            android17::Provider::Capability::keyboard()}),
        context_(jl::integration::ContextAccess::create<>(backend_state_)),
        activity_(std::move(activity)), activity_session_(*activity_, context_),
        window_([this](ClientEvent event) noexcept {
          Message message{Message::Kind::Window, {}, {}};
          message.events.push_back(std::move(event)); post(std::move(message));
        }, [this](jl::ref<RgbaFrame> frame) noexcept -> android17::Provider::Status {
          redraw_requested_ = false;
          backend_state_.extent = frame->extent;
          // The NDK mapping validates the allocated buffer's bounds and stride.
          // Rendering belongs to the application; this callback only forwards
          // the live mapped storage and translates the two domains' metadata.
          return jl::semantic::map_status<android17::Domain>(activity_session_.draw(
              frame->storage,
              jl::semantic::map_extent<jl::semantic::FrontendDomain<jl::DefaultBackend>>(frame->extent),
              frame->stride_bytes));
        }) {}

  android17::Provider::Status redraw() noexcept {
    if (std::this_thread::get_id() != application_thread_) {
      return std::unexpected(android17::Provider::Error{android17::Provider::ErrorCode::invalid_state(),
                                            "Window.redraw must run on the application thread"});
    }
    if (!window_.exists() || activity_session_.state() == jl::app::ActivityState<>::destroyed) {
      return std::unexpected(android17::Provider::Error{android17::Provider::ErrorCode::invalid_state(),
                                            "Window.redraw requires a live activity window"});
    }
    redraw_requested_ = true;
    wake();
    return {};
  }

  android17::Provider::Status finish() noexcept {
    if (std::this_thread::get_id() != application_thread_ ||
        !controller_.get() || !activity_token_.get()) {
      return std::unexpected(android17::Provider::Error{android17::Provider::ErrorCode::invalid_state(),
          "Context.finish requires a launched activity on the application thread"});
    }
    auto accepted = framework::finishActivity(controller_, activity_token_, 0, 0);
    if (!accepted) return std::unexpected(std::move(accepted.error()));
    EXECAPP_INFO("event=back_finish accepted=%d", *accepted);
    if (!*accepted) {
      return std::unexpected(android17::Provider::Error{android17::Provider::ErrorCode::invalid_state(),
                                                    "The framework rejected finishActivity"});
    }
    return {};
  }

  int run() {
    try {
      if (wake_fd_ < 0) throw WireError("eventfd: " + std::string(strerror(errno)));
      std::string error;
      // Release captures these numbers from the phone's existing Java Stubs
      // before exec. Install them before Binder workers can receive callbacks.
      // The wrapped route runs before Java and explicitly uses the source pin.
      const auto transactions = options_.mode == LaunchMode::Wrapped
          ? PinnedFrameworkTransactions() : options_.state.framework_transactions;
      if (!InstallFrameworkProtocol(transactions, &error)) throw WireError(error);
      EXECAPP_INFO("event=framework_protocol source=%s count=%zu attach_application=%u finish_attach_application=%u bind_application=%u schedule_transaction=%u",
                   options_.mode == LaunchMode::Wrapped ? "pinned" : "bootstrap",
                   transactions.size(), FrameworkCode(FrameworkMethod::ActivityManagerAttachApplication),
                   FrameworkCode(FrameworkMethod::ActivityManagerFinishAttachApplication),
                   FrameworkCode(FrameworkMethod::ApplicationThreadBindApplication),
                   FrameworkCode(FrameworkMethod::ApplicationThreadScheduleTransaction));
      if (options_.mode == LaunchMode::Handoff) {
        if (!InstallNativeParcelLayouts(options_.state.framework_layouts, &error)) throw WireError(error);
        EXECAPP_INFO("event=framework_layouts source=bootstrap execution=elf_aot application_info_bytes=%zu configuration_bytes=%zu application_info_module=%s configuration_module=%s",
                     options_.state.framework_layouts.application_info.code.size(),
                     options_.state.framework_layouts.configuration.code.size(),
                     options_.state.framework_layouts.application_info.module_name.c_str(),
                     options_.state.framework_layouts.configuration.module_name.c_str());
      }
      if (!platform_.initialize(&error)) throw WireError(error);
      static const AIBinder_Class* app_class = AIBinder_Class_define(
          protocol::kApplicationThreadDescriptor, onCreate, onDestroy, onTransact);
      app_thread_ = ndk::SpAIBinder(AIBinder_new(app_class, this));
      auto service = platform_.service("activity", &error);
      if (!service.get()) throw WireError(error);
      manager_ = service;
      framework::attachApplication(manager_, app_thread_, options_.state.start_seq);
      EXECAPP_INFO("event=attach_returned pid=%d seq=%lld mode=%s", getpid(),
                   static_cast<long long>(options_.state.start_seq), mode());

      const auto attach_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
      auto heartbeat = std::chrono::steady_clock::now();
      while (!exit_) {
        pollfd descriptors[2] = {{wake_fd_, POLLIN, 0}, {window_.input().fd(), POLLIN, 0}};
        if (window_.input().wantsWrite()) descriptors[1].events |= POLLOUT;
        const int polled = poll(descriptors, 2, 1000);
        if (polled < 0) {
          if (errno == EINTR) continue;
          throw WireError("poll: " + std::string(strerror(errno)));
        }
        if (descriptors[0].revents & POLLIN) {
          uint64_t value;
          while (read(wake_fd_, &value, sizeof(value)) < 0 && errno == EINTR) {}
          std::deque<Message> ready;
          { std::lock_guard lock(mutex_); ready.swap(messages_); }
          for (auto& message : ready) {
            handle(message);
            if (exit_) break;
          }
        }
        // Destroy/Exit can remove the input socket while processing the wakeup
        // above. Readiness belongs to the FD captured before poll, not a newly
        // opened channel or a channel whose peer was closed during teardown.
        if (exit_) break;
        if (descriptors[1].fd >= 0 && descriptors[1].fd == window_.input().fd() &&
            (descriptors[1].revents & (POLLIN | POLLOUT | POLLHUP | POLLERR))) {
          if (!window_.input().drain([this](const InputEvent& event) { return input(event); }, &error))
            throw WireError("input: " + error);
        }
        // Application callbacks can request another frame. Defer it until the
        // callback has returned so ActivitySession never sees callback re-entry.
        if (std::exchange(redraw_requested_, false) && !window_.draw(&error))
          throw WireError("application draw: " + error);
        const auto now = std::chrono::steady_clock::now();
        if (!bound_ && now >= attach_deadline) throw WireError("bindApplication callback timeout");
        maybeRestartActivity(now);
        if (now >= heartbeat) {
          EXECAPP_INFO("event=heartbeat pid=%d bound=%d launched=%d resumed=%d keepalive_fds=%zu",
                       getpid(), bound_, launched_, resumed_, options_.state.binder_keepalive_fds.size());
          heartbeat = now + std::chrono::seconds(5);
        }
      }
      if (launched_) require(activity_session_.destroy(), "activity destroy");
      window_.remove();
      EXECAPP_INFO("event=native_exit code=0");
      return 0;
    } catch (const std::exception& e) {
      EXECAPP_ERROR("event=fatal reason=%s", e.what());
      return 1;
    }
  }

 private:
  const char* mode() const { return options_.mode == LaunchMode::Wrapped ? "wrapped" : "handoff"; }
  void maybeRestartActivity(std::chrono::steady_clock::time_point now) {
    if (options_.mode != LaunchMode::Handoff || !bound_ || launched_ ||
        restart_requested_ || now < restart_deadline_) return;
    {
      // Give an already queued framework replay priority over our one-shot
      // recreation. Never hold this mutex during a synchronous Binder call.
      std::lock_guard lock(mutex_);
      if (!messages_.empty()) return;
    }
    // AMS treats the second application-thread attachment as an old process
    // death. On this build its old ActivityRecord can remain DESTROYED with a
    // stale resumed pointer, so finishAttach alone does not replay the launch.
    // Ask for a fresh instance in our own task, once, after allowing replay.
    restart_requested_ = true;
    EXECAPP_INFO("event=activity_restart_requested pid=%d mode=%s", getpid(), mode());
    const int32_t result = requestOwnActivityRestart(platform_, app_thread_);
    EXECAPP_INFO("event=activity_restart_result result=%d", result);
    if (result < 0) throw WireError("replacement startActivity returned " + std::to_string(result));
  }
  static void* onCreate(void* data) { return data; }
  static void onDestroy(void*) {}

  static binder_status_t onTransact(AIBinder* binder, transaction_code_t code,
                                   const AParcel* input, AParcel*) {
    auto* self = static_cast<Runtime*>(AIBinder_getUserData(binder));
    // Only system_server is expected to drive this deliberately small endpoint.
    // The interface header is checked by libbinder_ndk before this callback.
    const uid_t uid = AIBinder_getCallingUid();
    if (uid != 1000 && uid != getuid()) return STATUS_PERMISSION_DENIED;
    EXECAPP_INFO("event=application_callback method=%s code=%u",
                 FrameworkMethodName(protocol::kApplicationThreadDescriptor, code), code);
    if (code == FrameworkCode(FrameworkMethod::ApplicationThreadBindApplication)) {
      // The service map carries capabilities (notably WindowManager) that an
      // app may use but cannot rediscover through service_manager find.
      auto decoded = decodeBindApplicationServices(input);
      if (!decoded.prefix_complete) {
        self->post({Message::Kind::Failure, {}, "bindApplication: " + decoded.error});
        return STATUS_BAD_VALUE;
      }
      Message message{Message::Kind::Bound, {}, {}};
      message.services = std::move(decoded.services);
      self->post(std::move(message));
      return STATUS_OK;
    }
    if (code == FrameworkCode(FrameworkMethod::ApplicationThreadScheduleTransaction)) {
      DecodeResult decoded = decodeClientTransaction(input, decodeWindowItem);
      if (!decoded.complete) {
        self->post({Message::Kind::Failure, {}, "ClientTransaction: " + decoded.error});
        return STATUS_BAD_VALUE;
      }
      self->post({Message::Kind::Transaction, std::move(decoded.events), {}});
      return STATUS_OK;
    }
    if (code == FrameworkCode(FrameworkMethod::ApplicationThreadScheduleExit) ||
        code == FrameworkCode(FrameworkMethod::ApplicationThreadScheduleSuicide)) {
      self->post({Message::Kind::Exit, {}, {}});
      return STATUS_OK;
    }
    if (code == FrameworkCode(FrameworkMethod::ApplicationThreadScheduleCrash)) {
      self->post({Message::Kind::Failure, {}, "system_server requested scheduleCrash (inspect system logs)"});
      return STATUS_OK;
    }
    // Settings, process-state and memory notifications require no lifecycle ACK
    // for this single-activity backend. Incoming FDs are released with Parcel.
    // Requests for services/providers/receivers are outside the manifest's scope.
    return STATUS_OK;
  }

  void post(Message message) {
    { std::lock_guard lock(mutex_); messages_.push_back(std::move(message)); }
    wake();
  }

  void wake() {
    const uint64_t one = 1;
    ssize_t written;
    do { written = write(wake_fd_, &one, sizeof(one)); } while (written < 0 && errno == EINTR);
    // EAGAIN means the eventfd is already readable. No wakeup is lost.
    if (written < 0 && errno != EAGAIN) EXECAPP_ERROR("event=wakeup_failed errno=%d", errno);
  }

  void handle(Message& message) {
    if (message.kind == Message::Kind::Failure) throw WireError(message.error);
    if (message.kind == Message::Kind::Exit) { exit_ = true; return; }
    if (message.kind == Message::Kind::Bound) {
      if (bound_) throw WireError("unexpected duplicate bindApplication");
      const auto window_service = message.services.find("window");
      if (window_service == message.services.end() || !window_service->second.get())
        throw WireError("bindApplication did not supply the window service");
      EXECAPP_INFO("event=bound_services count=%zu window=1", message.services.size());
      platform_.setServiceCache(std::move(message.services));
      bound_ = true;
      framework::finishAttachApplication(manager_, options_.state.start_seq, 0);
      EXECAPP_INFO("event=native_bound pid=%d seq=%lld mode=%s", getpid(),
                   static_cast<long long>(options_.state.start_seq), mode());
      restart_deadline_ = std::chrono::steady_clock::now() + std::chrono::seconds(1);
      return;
    }
    for (const auto& event : message.events) {
      if (exit_) break;
      EXECAPP_INFO("event=lifecycle kind=%s", clientEventName(event.kind));
      std::string error;
      if (event.kind == ClientEventKind::Unknown) throw WireError(event.class_name);
      if (event.class_name == "back-invoked") { dispatchBack(); continue; }
      if (event.kind == ClientEventKind::WindowResize || event.kind == ClientEventKind::WindowInsets) {
        if (!window_.resize(event, &error)) throw WireError("window update: " + error);
        backend_state_.extent = window_.extent();
        continue;
      }
      if (event.kind == ClientEventKind::Launch) {
        if (launched_) throw WireError("second simultaneous activity unsupported");
        activity_token_ = event.token;
        if (event.activity_client_controller.get()) {
          controller_ = event.activity_client_controller;
        }
        if (!controller_.get()) {
          auto task_service = platform_.service("activity_task", &error);
          if (!task_service.get()) throw WireError(error);
          controller_ = framework::getActivityClientController(task_service);
        }
        if (!controller_.get()) throw WireError("launch did not provide IActivityClientController");
        if (!associateRemote(controller_, "android.app.IActivityClientController", &error))
          throw WireError(error);
        if (!window_.create(platform_, event, &error)) throw WireError("create window: " + error);
        backend_state_.extent = window_.extent();
        launched_ = true;
        require(activity_session_.create(), "activity create");
        window_.setDrawingEnabled(true);
        redraw_requested_ = true;
        EXECAPP_INFO("event=native_launched display=%d ident=%d", event.display_id, event.ident);
        continue;
      }
      if (!controller_.get() || !activity_token_.get() || event.token.get() != activity_token_.get())
        throw WireError("lifecycle callback for unknown activity");
      switch (event.kind) {
        case ClientEventKind::Start:
          require(apply_lifecycle_request(activity_session_, LifecycleTarget::started), "activity start");
          window_.setDrawingEnabled(true);
          if (!window_.relayout(true, &error)) throw WireError("start: " + error);
          backend_state_.extent = window_.extent();
          resumed_ = false;
          break;
        case ClientEventKind::Resume:
          require(apply_lifecycle_request(activity_session_, LifecycleTarget::resumed), "activity resume");
          window_.setDrawingEnabled(true);
          if (!window_.relayout(true, &error)) throw WireError("resume: " + error);
          backend_state_.extent = window_.extent();
          framework::activityResumed(controller_, activity_token_);
          framework::activityIdle(controller_, activity_token_);
          resumed_ = true;
          EXECAPP_INFO("event=native_resumed pid=%d", getpid());
          break;
        case ClientEventKind::Pause:
          require(apply_lifecycle_request(activity_session_, LifecycleTarget::paused), "activity pause");
          window_.setDrawingEnabled(true);
          if (!event.dont_report) framework::activityPaused(controller_, activity_token_);
          resumed_ = false;
          break;
        case ClientEventKind::Stop:
          require(apply_lifecycle_request(activity_session_, LifecycleTarget::stopped), "activity stop");
          window_.setDrawingEnabled(false);
          if (!window_.relayout(false, &error)) throw WireError("stop: " + error);
          backend_state_.extent = window_.extent();
          framework::activityStopped(controller_, activity_token_);
          resumed_ = false;
          break;
        case ClientEventKind::Destroy:
          require(apply_lifecycle_request(activity_session_, LifecycleTarget::destroyed), "activity destroy");
          window_.remove();
          if (event.finished) framework::activityDestroyed(controller_, activity_token_);
          launched_ = false; resumed_ = false;
          // This backend is one launch per native process. Finishing releases the
          // old Binder keepalive only by exiting the whole process.
          exit_ = true;
          break;
        case ClientEventKind::TopResumed:
          if (!event.on_top) framework::activityTopResumedStateLost(controller_, activity_token_);
          break;
        default: throw WireError("unsupported lifecycle event");
      }
    }
  }

  bool input(const InputEvent& event) {
    // The framework may send focus/control notifications before resume. They
    // still receive transport ACKs, but inactive applications get no callbacks.
    if (activity_session_.state() != jl::app::ActivityState<>::resumed) return false;
    auto translated = to_sdk_input(event);
    if (!translated) return false;
    auto handled = activity_session_.input(*translated);
    if (!handled) throw WireError("application input: " + handled.error().message);
    EXECAPP_INFO("event=application_input kind=%s action=%d handled=%d seq=%u",
                 inputEventName(event.kind), event.action, *handled, event.seq);
    if (*handled) return true;
    if (event.kind == InputEventKind::Key && event.key_code == 4 && event.action == 1 &&
        (event.flags & 0x20) == 0) {
      return dispatchBack();
    }
    return false;
  }

  bool dispatchBack() {
    if (activity_session_.state() != jl::app::ActivityState<>::resumed) return false;
    auto handled = activity_session_.back();
    if (!handled) throw WireError("application back: " + handled.error().message);
    if (!*handled) require(context_.finish(), "activity finish");
    return true;
  }

  LaunchOptions options_;
  int wake_fd_;
  PlatformBinder platform_;
  ndk::SpAIBinder app_thread_;
  ndk::SpAIBinder manager_;
  ndk::SpAIBinder controller_;
  ndk::SpAIBinder activity_token_;
  android17::State backend_state_;
  jl::content::Context<> context_;
  std::unique_ptr<jl::app::Activity<>> activity_;
  jl::app::ActivitySession<> activity_session_;
  WindowSession window_;
  const std::thread::id application_thread_ = std::this_thread::get_id();
  std::mutex mutex_;
  std::deque<Message> messages_;
  bool bound_ = false;
  bool launched_ = false;
  bool resumed_ = false;
  bool restart_requested_ = false;
  std::chrono::steady_clock::time_point restart_deadline_{};
  bool exit_ = false;
  bool redraw_requested_ = false;
};

}  // namespace execapp

namespace jl::backend::android17 {

Provider::Status Provider::redraw(ref<State> state) noexcept {
  return state->runtime->redraw();
}

Provider::Status Provider::finish(ref<State> state) noexcept {
  return state->runtime->finish();
}

}  // namespace jl::backend::android17

int jl::app::run(int argc, char** argv, std::unique_ptr<Activity<>> activity) noexcept {
  using namespace execapp;
  if (!activity) {
    EXECAPP_ERROR("event=launch_arguments_failed reason=null_activity");
    return 2;
  }
  LaunchOptions options;
  std::string error;
  if (!ParseLaunchArgs(argc, argv, &options, &error)) {
    EXECAPP_ERROR("event=launch_arguments_failed reason=%s", error.c_str());
    fprintf(stderr, "ExecApp: %s\n", error.c_str());
    return 2;
  }
  // WrapperInit's PID pipe has a deadline; report before loading Binder state.
  if (options.mode == LaunchMode::Wrapped &&
      !ReportWrappedPid(options.wrapper_pid_fd, getpid(), &error)) {
    EXECAPP_ERROR("event=wrapper_report_failed reason=%s", error.c_str()); return 2;
  }
  if (options.handoff_fd >= 0) close(options.handoff_fd);
  // Never close any options.state.binder_keepalive_fds in the replacement image.
  prctl(PR_SET_NAME, "execapp-native", 0, 0, 0);
  // Read-only properties can exceed PROP_VALUE_MAX. The legacy getter returns
  // an error placeholder for long fingerprints, losing the identity needed to
  // diagnose this deliberately build-specific wire protocol.
  std::string build;
  if (const prop_info* property = __system_property_find("ro.build.fingerprint")) {
    __system_property_read_callback(
        property,
        [](void* cookie, const char*, const char* value, uint32_t) {
          *static_cast<std::string*>(cookie) = value;
        },
        &build);
  }
  char executable[4096]{};
  const ssize_t length = readlink("/proc/self/exe", executable, sizeof(executable) - 1);
  if (length > 0) executable[length] = '\0';
  const int api = android_get_device_api_level();
  EXECAPP_INFO("event=native_entry pid=%d uid=%d api=%d seq=%lld mode=%s exe=%s build=%s",
               getpid(), getuid(), api, static_cast<long long>(options.state.start_seq),
               options.mode == LaunchMode::Wrapped ? "wrapped" : "handoff", executable, build.c_str());
  if (api != 37) { EXECAPP_ERROR("event=fatal reason=requires_Android_17_API_37"); return 2; }
  // Keep the Runtime alive: Binder workers and platform graphics callbacks can
  // retain userdata until exit. _exit tears them down atomically, before any
  // C++ owner can destroy objects that an outstanding callback still uses.
  auto runtime = std::make_unique<Runtime>(options, std::move(activity));
  const int result = runtime->run();
  _exit(result);
}
