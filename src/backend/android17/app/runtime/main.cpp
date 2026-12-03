#include "backend/android17/os/handoff/bootstrap_state.hpp"
#include "backend/android17/os/protocol/framework_protocol.hpp"
#include "backend/android17/os/parcel/native_parcel.hpp"
#include "backend/android17/app/runtime/activity_restart.hpp"
#include "backend/android17/app/runtime/client_transaction.hpp"
#include "backend/android17/app/runtime/framework_calls.hpp"
#include "backend/android17/util/log.hpp"
#include "backend/android17/os/runtime/platform_binder.hpp"
#include "backend/android17/view/runtime/sdk_input.hpp"
#include "backend/android17/app/runtime/sdk_lifecycle.hpp"
#include "backend/android17/view/runtime/window_session.hpp"
#include "backend/android17/os/protocol/protocol_ids.h"

#include <sdk/app/activity_session.hpp>
#include <sdk/view/input_channel.hpp>
#include <sdk/view/input_dispatch.hpp>
#include <sdk/view/surface_control.hpp>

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

namespace backend::android17::app::detail {
namespace {

struct Message {
  enum class Kind { Bound, Transaction, Window, Exit, Failure } kind;
  std::vector<ClientEvent> events;
  std::string error;
  std::map<std::string, ::ndk::SpAIBinder> services = {};
};

void require(core::Status status, std::string_view operation) {
  if (!status) throw backend::android17::os::detail::WireError(std::string(operation) + ": " + status.error().message);
}

class Runtime final : public sdk::content::Context, public sdk::view::Window {
 public:
  Runtime(const backend::android17::os::detail::LaunchOptions& options, std::unique_ptr<sdk::app::Activity> activity)
      : options_(options), wake_fd_(eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)),
        activity_(std::move(activity)), activity_session_(*activity_, *this),
        window_([this](ClientEvent event) {
          Message message{Message::Kind::Window, {}, {}};
          message.events.push_back(std::move(event)); post(std::move(message));
        }) {}

  sdk::view::Window& window() override { return *this; }

  core::semantic::Extent extent() const noexcept override { return window_.extent(); }

  core::Status redraw() override {
    if (std::this_thread::get_id() != application_thread_) {
      return std::unexpected(core::Error{core::ErrorCode::invalid_state,
                                            "Window.redraw must run on the application thread"});
    }
    if (!window_.exists() || activity_session_.state() == sdk::app::ActivityState::destroyed) {
      return std::unexpected(core::Error{core::ErrorCode::invalid_state,
                                            "Window.redraw requires a live activity window"});
    }
    redraw_requested_ = true;
    wake();
    return {};
  }

  core::Status finish() override {
    if (std::this_thread::get_id() != application_thread_ ||
        !controller_.get() || !activity_token_.get()) {
      return std::unexpected(core::Error{core::ErrorCode::invalid_state,
          "Context.finish requires a launched activity on the application thread"});
    }
    try {
      const bool accepted = framework::finishActivity(controller_, activity_token_, 0, 0);
      EXECAPP_INFO("event=back_finish accepted=%d", accepted);
      if (!accepted) {
        return std::unexpected(core::Error{core::ErrorCode::invalid_state,
                                              "The framework rejected finishActivity"});
      }
      return {};
    } catch (const std::exception& error) {
      return std::unexpected(core::Error{core::ErrorCode::platform_error, error.what()});
    }
  }

  // The current APK integration, restart Intent, and LayoutParams all use this
  // application ID. General package/component metadata needs a handoff field.
  std::string_view package_name() const noexcept override { return "dev.execapp"; }

  const sdk::os::Capabilities& capabilities() const noexcept override { return capabilities_; }

  int run() {
    try {
      if (wake_fd_ < 0) throw backend::android17::os::detail::WireError("eventfd: " + std::string(strerror(errno)));
      std::string error;
      // Release captures these numbers from the phone's existing Java Stubs
      // before exec. Install them before Binder workers can receive callbacks.
      // The wrapped route runs before Java and explicitly uses the source pin.
      const auto transactions = options_.mode == backend::android17::os::detail::LaunchMode::Wrapped
          ? backend::android17::os::detail::PinnedFrameworkTransactions() : options_.state.framework_transactions;
      if (!backend::android17::os::detail::InstallFrameworkProtocol(transactions, &error)) throw backend::android17::os::detail::WireError(error);
      EXECAPP_INFO("event=framework_protocol source=%s count=%zu attach_application=%u finish_attach_application=%u bind_application=%u schedule_transaction=%u",
                   options_.mode == backend::android17::os::detail::LaunchMode::Wrapped ? "pinned" : "bootstrap",
                   transactions.size(), backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::ActivityManagerAttachApplication),
                   backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::ActivityManagerFinishAttachApplication),
                   backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::ApplicationThreadBindApplication),
                   backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::ApplicationThreadScheduleTransaction));
      if (options_.mode == backend::android17::os::detail::LaunchMode::Handoff) {
        if (!backend::android17::os::detail::InstallNativeParcelLayouts(options_.state.framework_layouts, &error)) throw backend::android17::os::detail::WireError(error);
        EXECAPP_INFO("event=framework_layouts source=bootstrap execution=elf_aot application_info_bytes=%zu configuration_bytes=%zu application_info_module=%s configuration_module=%s",
                     options_.state.framework_layouts.application_info.code.size(),
                     options_.state.framework_layouts.configuration.code.size(),
                     options_.state.framework_layouts.application_info.module_name.c_str(),
                     options_.state.framework_layouts.configuration.module_name.c_str());
      }
      if (!platform_.initialize(&error)) throw backend::android17::os::detail::WireError(error);
      static const AIBinder_Class* app_class = AIBinder_Class_define(
          backend::android17::os::detail::protocol::kApplicationThreadDescriptor, onCreate, onDestroy, onTransact);
      app_thread_ = ::ndk::SpAIBinder(AIBinder_new(app_class, this));
      auto service = platform_.service("activity", &error);
      if (!service.get()) throw backend::android17::os::detail::WireError(error);
      manager_ = service;
      framework::attachApplication(manager_, app_thread_, options_.state.start_seq);
      EXECAPP_INFO("event=attach_returned pid=%d seq=%lld mode=%s", getpid(),
                   static_cast<long long>(options_.state.start_seq), mode());

      const auto attach_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
      auto heartbeat = std::chrono::steady_clock::now();
      while (!exit_) {
        pollfd descriptors[2] = {{wake_fd_, POLLIN, 0}, {window_.input().descriptor(), POLLIN, 0}};
        if (window_.input().pending_acknowledgement()) descriptors[1].events |= POLLOUT;
        const int polled = poll(descriptors, 2, 1000);
        if (polled < 0) {
          if (errno == EINTR) continue;
          throw backend::android17::os::detail::WireError("poll: " + std::string(strerror(errno)));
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
        if (descriptors[1].fd >= 0 && descriptors[1].fd == window_.input().descriptor() &&
            (descriptors[1].revents & (POLLIN | POLLOUT | POLLHUP | POLLERR))) {
          const sdk::view::InputChannel<> channel{window_.input()};
          auto drained = channel.drain([this](const backend::android17::view::InputChannel::Event& event) noexcept {
            return input(event);
          });
          if (!drained) {
            // This reporting boundary consumes the exact native/application
            // alternatives. Ordinary callback failure does not become WireError.
            if (drained.error().index() == 0) {
              const auto& failure = std::get<0>(drained.error());
              EXECAPP_ERROR("event=input_transport_failed native_status=%d reason=%s",
                            failure.native_status, failure.detail.c_str());
            } else {
              const auto& failure = std::get<1>(drained.error());
              EXECAPP_ERROR("event=input_callback_failed native_status=%d reason=%s",
                            failure.native_code, failure.message.c_str());
            }
            exit_code_ = 1;
            exit_ = true;
            break;
          }
        }
        // Application callbacks can request another frame. Defer it until the
        // callback has returned so ActivitySession never sees callback re-entry.
        const bool requested_by_window = window_.take_draw_request();
        const bool requested_by_application = std::exchange(redraw_requested_, false);
        if (drawing_enabled_ && window_.visible() && (requested_by_window || requested_by_application)) {
          auto rendered = render_frame();
          if (!rendered) {
            if (rendered.error().index() == 0) {
              const auto& failure = std::get<0>(rendered.error());
              if (failure.index() == 0) {
                const auto& native = std::get<0>(failure);
                EXECAPP_ERROR("event=surface_failed native_status=%d reason=%s", native.native_status, native.detail.c_str());
              } else if (failure.index() == 1) {
                EXECAPP_ERROR("event=frame_buffer_failed native_status=%d", std::get<1>(failure).native_code());
              } else {
                const auto& callback = std::get<2>(failure);
                EXECAPP_ERROR("event=draw_callback_failed native_status=%d reason=%s", callback.native_code, callback.message.c_str());
              }
            } else {
              const auto& acknowledgement = std::get<1>(rendered.error());
              EXECAPP_ERROR("event=frame_acknowledgement_failed native_status=%d reason=%s",
                            acknowledgement.native_code, acknowledgement.message.c_str());
            }
            exit_code_ = 1;
            exit_ = true;
            break;
          }
        }
        const auto now = std::chrono::steady_clock::now();
        if (!bound_ && now >= attach_deadline) throw backend::android17::os::detail::WireError("bindApplication callback timeout");
        maybeRestartActivity(now);
        if (now >= heartbeat) {
          EXECAPP_INFO("event=heartbeat pid=%d bound=%d launched=%d resumed=%d keepalive_fds=%zu",
                       getpid(), bound_, launched_, resumed_, options_.state.binder_keepalive_fds.size());
          heartbeat = now + std::chrono::seconds(5);
        }
      }
      if (launched_ && exit_code_ == 0) require(activity_session_.destroy(), "activity destroy");
      window_.remove();
      EXECAPP_INFO("event=native_exit code=%d", exit_code_);
      return exit_code_;
    } catch (const std::exception& e) {
      EXECAPP_ERROR("event=fatal reason=%s", e.what());
      return 1;
    }
  }

 private:
  const char* mode() const { return options_.mode == backend::android17::os::detail::LaunchMode::Wrapped ? "wrapped" : "handoff"; }
  void maybeRestartActivity(std::chrono::steady_clock::time_point now) {
    if (options_.mode != backend::android17::os::detail::LaunchMode::Handoff || !bound_ || launched_ ||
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
    if (result < 0) throw backend::android17::os::detail::WireError("replacement startActivity returned " + std::to_string(result));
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
                 backend::android17::os::detail::FrameworkMethodName(backend::android17::os::detail::protocol::kApplicationThreadDescriptor, code), code);
    if (code == backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::ApplicationThreadBindApplication)) {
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
    if (code == backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::ApplicationThreadScheduleTransaction)) {
      DecodeResult decoded = decodeClientTransaction(input, backend::android17::view::detail::decodeWindowItem);
      if (!decoded.complete) {
        self->post({Message::Kind::Failure, {}, "ClientTransaction: " + decoded.error});
        return STATUS_BAD_VALUE;
      }
      self->post({Message::Kind::Transaction, std::move(decoded.events), {}});
      return STATUS_OK;
    }
    if (code == backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::ApplicationThreadScheduleExit) ||
        code == backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::ApplicationThreadScheduleSuicide)) {
      self->post({Message::Kind::Exit, {}, {}});
      return STATUS_OK;
    }
    if (code == backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::ApplicationThreadScheduleCrash)) {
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
    if (message.kind == Message::Kind::Failure) throw backend::android17::os::detail::WireError(message.error);
    if (message.kind == Message::Kind::Exit) { exit_ = true; return; }
    if (message.kind == Message::Kind::Bound) {
      if (bound_) throw backend::android17::os::detail::WireError("unexpected duplicate bindApplication");
      const auto window_service = message.services.find("window");
      if (window_service == message.services.end() || !window_service->second.get())
        throw backend::android17::os::detail::WireError("bindApplication did not supply the window service");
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
      if (event.kind == ClientEventKind::Unknown) throw backend::android17::os::detail::WireError(event.class_name);
      if (event.class_name == "back-invoked") {
        auto handled = dispatchBack();
        if (!handled) {
          EXECAPP_ERROR("event=back_callback_failed native_status=%d reason=%s",
                        handled.error().native_code, handled.error().message.c_str());
          exit_code_ = 1;
          exit_ = true;
          return;
        }
        continue;
      }
      if (event.kind == ClientEventKind::WindowResize || event.kind == ClientEventKind::WindowInsets) {
        if (!window_.resize(event, &error)) throw backend::android17::os::detail::WireError("window update: " + error);
        continue;
      }
      if (event.kind == ClientEventKind::Launch) {
        if (launched_) throw backend::android17::os::detail::WireError("second simultaneous activity unsupported");
        activity_token_ = event.token;
        if (event.activity_client_controller.get()) {
          controller_ = event.activity_client_controller;
        }
        if (!controller_.get()) {
          auto task_service = platform_.service("activity_task", &error);
          if (!task_service.get()) throw backend::android17::os::detail::WireError(error);
          controller_ = framework::getActivityClientController(task_service);
        }
        if (!controller_.get()) throw backend::android17::os::detail::WireError("launch did not provide IActivityClientController");
        if (!backend::android17::os::detail::associateRemote(controller_, "android.app.IActivityClientController", &error))
          throw backend::android17::os::detail::WireError(error);
        if (!window_.create(platform_, event, &error)) throw backend::android17::os::detail::WireError("create window: " + error);
        launched_ = true;
        require(activity_session_.create(), "activity create");
        drawing_enabled_ = true;
        redraw_requested_ = true;
        EXECAPP_INFO("event=native_launched display=%d ident=%d", event.display_id, event.ident);
        continue;
      }
      if (!controller_.get() || !activity_token_.get() || event.token.get() != activity_token_.get())
        throw backend::android17::os::detail::WireError("lifecycle callback for unknown activity");
      switch (event.kind) {
        case ClientEventKind::Start:
          require(apply_lifecycle_request(activity_session_, LifecycleTarget::started), "activity start");
          drawing_enabled_ = true;
          if (!window_.relayout(true, &error)) throw backend::android17::os::detail::WireError("start: " + error);
          resumed_ = false;
          break;
        case ClientEventKind::Resume:
          require(apply_lifecycle_request(activity_session_, LifecycleTarget::resumed), "activity resume");
          drawing_enabled_ = true;
          if (!window_.relayout(true, &error)) throw backend::android17::os::detail::WireError("resume: " + error);
          framework::activityResumed(controller_, activity_token_);
          framework::activityIdle(controller_, activity_token_);
          resumed_ = true;
          EXECAPP_INFO("event=native_resumed pid=%d", getpid());
          break;
        case ClientEventKind::Pause:
          require(apply_lifecycle_request(activity_session_, LifecycleTarget::paused), "activity pause");
          drawing_enabled_ = true;
          if (!event.dont_report) framework::activityPaused(controller_, activity_token_);
          resumed_ = false;
          break;
        case ClientEventKind::Stop:
          require(apply_lifecycle_request(activity_session_, LifecycleTarget::stopped), "activity stop");
          drawing_enabled_ = false;
          if (!window_.relayout(false, &error)) throw backend::android17::os::detail::WireError("stop: " + error);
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
        default: throw backend::android17::os::detail::WireError("unsupported lifecycle event");
      }
    }
  }

  using DrawFailure = std::variant<backend::DefaultBackend::SurfaceControl::Error,
      backend::DefaultBackend::HardwareBuffer::Status, core::Error>;
  using FrameFailure = std::variant<DrawFailure, core::semantic::Error<>>;

  std::expected<void, FrameFailure> render_frame() noexcept {
    const sdk::view::SurfaceControl<> surface{window_.surface_control()};
    const auto extent = window_.extent();
    auto drawn = surface.draw_rgba(extent, [this](sdk::graphics::RgbaFrame frame) noexcept {
      return activity_session_.draw(frame);
    });
    if (!drawn) return std::unexpected(FrameFailure{std::in_place_index<0>, std::move(drawn.error())});
    auto acknowledged = window_.acknowledge_frame();
    if (!acknowledged) return std::unexpected(FrameFailure{std::in_place_index<1>, std::move(acknowledged.error())});
    EXECAPP_INFO("event=frame_submitted width=%d height=%d", extent.width, extent.height);
    return {};
  }

  core::Result<bool> input(const backend::android17::view::InputChannel::Event& event) noexcept {
    // The framework may send focus/control notifications before resume. They
    // still receive transport ACKs, but inactive applications get no callbacks.
    auto translated = backend::android17::view::detail::to_sdk_input(event);
    if (!translated) return false;
    auto handled = sdk::view::dispatch_input(activity_session_, *this, *translated);
    if (!handled) return std::unexpected(std::move(handled.error()));
    EXECAPP_INFO("event=application_input kind=%s action=%d handled=%d seq=%u",
                 backend::android17::view::detail::input_event_name(event.kind), event.action, *handled, event.seq);
    return *handled;
  }

  core::Result<bool> dispatchBack() noexcept {
    return sdk::view::dispatch_back(activity_session_, *this);
  }

  backend::android17::os::detail::LaunchOptions options_;
  int wake_fd_;
  backend::android17::os::detail::PlatformBinder platform_;
  ::ndk::SpAIBinder app_thread_;
  ::ndk::SpAIBinder manager_;
  ::ndk::SpAIBinder controller_;
  ::ndk::SpAIBinder activity_token_;
  std::unique_ptr<sdk::app::Activity> activity_;
  sdk::app::ActivitySession activity_session_;
  backend::android17::view::detail::WindowSession window_;
  const std::thread::id application_thread_ = std::this_thread::get_id();
  const sdk::os::Capabilities capabilities_{
      sdk::os::Capability::activity_lifecycle,
      sdk::os::Capability::software_window,
      sdk::os::Capability::primary_pointer,
      sdk::os::Capability::keyboard};
  std::mutex mutex_;
  std::deque<Message> messages_;
  bool bound_ = false;
  bool launched_ = false;
  bool resumed_ = false;
  bool restart_requested_ = false;
  std::chrono::steady_clock::time_point restart_deadline_{};
  bool exit_ = false;
  int exit_code_ = 0;
  bool redraw_requested_ = false;
  bool drawing_enabled_ = false;
};

}  // namespace
}  // namespace backend::android17::app::detail

int sdk::app::run(int argc, char** argv, std::unique_ptr<Activity> activity) {
  if (!activity) {
    EXECAPP_ERROR("event=launch_arguments_failed reason=null_activity");
    return 2;
  }
  backend::android17::os::detail::LaunchOptions options;
  std::string error;
  if (!backend::android17::os::detail::ParseLaunchArgs(argc, argv, &options, &error)) {
    EXECAPP_ERROR("event=launch_arguments_failed reason=%s", error.c_str());
    fprintf(stderr, "ExecApp: %s\n", error.c_str());
    return 2;
  }
  // WrapperInit's PID pipe has a deadline; report before loading Binder state.
  if (options.mode == backend::android17::os::detail::LaunchMode::Wrapped &&
      !backend::android17::os::detail::ReportWrappedPid(options.wrapper_pid_fd, getpid(), &error)) {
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
               options.mode == backend::android17::os::detail::LaunchMode::Wrapped ? "wrapped" : "handoff", executable, build.c_str());
  if (api != 37) { EXECAPP_ERROR("event=fatal reason=requires_Android_17_API_37"); return 2; }
  // Keep the Runtime alive: Binder workers and platform graphics callbacks can
  // retain userdata until exit. _exit tears them down atomically, before any
  // C++ owner can destroy objects that an outstanding callback still uses.
  auto runtime = std::make_unique<backend::android17::app::detail::Runtime>(options, std::move(activity));
  const int result = runtime->run();
  _exit(result);
}
