#include "backend/android17/os/protocol/framework_protocol.hpp"
#include "backend/android17/os/protocol/protocol_ids.h"

#include <atomic>
#include <cstring>
#include <mutex>
#include <stdexcept>

namespace backend::android17::os::detail {

const std::array<FrameworkMethodSpec, kFrameworkMethodCount> kFrameworkMethodSpecs = {{
    {"android.app.IActivityManager", "attachApplication", protocol::kActivityManagerAttachApplication},
    {"android.app.IActivityManager", "finishAttachApplication", protocol::kActivityManagerFinishAttachApplication},
    {"android.app.IActivityClientController", "activityIdle", protocol::kActivityClientControllerActivityIdle},
    {"android.app.IActivityClientController", "activityResumed", protocol::kActivityClientControllerActivityResumed},
    {"android.app.IActivityClientController", "activityTopResumedStateLost", protocol::kActivityClientControllerActivityTopResumedStateLost},
    {"android.app.IActivityClientController", "activityPaused", protocol::kActivityClientControllerActivityPaused},
    {"android.app.IActivityClientController", "activityStopped", protocol::kActivityClientControllerActivityStopped},
    {"android.app.IActivityClientController", "activityDestroyed", protocol::kActivityClientControllerActivityDestroyed},
    {"android.app.IActivityClientController", "finishActivity", protocol::kActivityClientControllerFinishActivity},
    {"android.app.IActivityTaskManager", "startActivity", protocol::kActivityTaskManagerStartActivity},
    {"android.app.IActivityTaskManager", "getActivityClientController", protocol::kActivityTaskManagerGetActivityClientController},
    {"android.view.IWindowManager", "openSession", protocol::kWindowManagerOpenSession},
    {"android.app.IApplicationThread", "bindApplication", protocol::kApplicationThreadBindApplication},
    {"android.app.IApplicationThread", "scheduleTransaction", protocol::kApplicationThreadScheduleTransaction},
    {"android.app.IApplicationThread", "scheduleExit", protocol::kApplicationThreadScheduleExit},
    {"android.app.IApplicationThread", "scheduleSuicide", protocol::kApplicationThreadScheduleSuicide},
    {"android.app.IApplicationThread", "scheduleCrash", protocol::kApplicationThreadScheduleCrash},
    {"android.view.IWindowSession", "addToDisplay", protocol::kWindowSessionAddToDisplay},
    {"android.view.IWindowSession", "remove", protocol::kWindowSessionRemove},
    {"android.view.IWindowSession", "relayout", protocol::kWindowSessionRelayout},
    {"android.view.IWindowSession", "relayout2", protocol::kWindowSessionRelayout2},
    {"android.view.IWindowSession", "finishDrawing", protocol::kWindowSessionFinishDrawing},
    {"android.view.IWindowSession", "setOnBackInvokedCallbackInfo", protocol::kWindowSessionSetOnBackInvokedCallbackInfo},
    {"android.view.IWindow", "resized", protocol::kWindowResized},
    {"android.view.IWindow", "insetsControlChanged", protocol::kWindowInsetsControlChanged},
    {"android.view.IWindow", "dispatchAppVisibility", protocol::kWindowDispatchAppVisibility},
    {"android.view.IWindow", "dispatchGetNewSurface", protocol::kWindowDispatchGetNewSurface},
    {"android.window.IOnBackInvokedCallback", "onBackInvoked", protocol::kOnBackInvokedCallbackOnBackInvoked},
}};

namespace {
FrameworkTransactionIds installed_ids{};
std::atomic<bool> installed{false};
std::mutex installation_mutex;
bool Fail(std::string* error, const std::string& message) {
    if (error) *error = message;
    return false;
}
}

FrameworkTransactionIds PinnedFrameworkTransactions() {
    FrameworkTransactionIds ids{};
    for (std::size_t i = 0; i < ids.size(); ++i) ids[i] = kFrameworkMethodSpecs[i].pinned_code;
    return ids;
}

bool ValidateFrameworkTransactions(const FrameworkTransactionIds& ids, std::string* error) {
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const auto& spec = kFrameworkMethodSpecs[i];
        const std::string name = std::string(spec.descriptor) + "." + spec.method;
        if (ids[i] == 0 || ids[i] > 0x00ffffffU)
            return Fail(error, "invalid or missing transaction code for " + name);
        for (std::size_t j = 0; j < i; ++j) {
            if (std::strcmp(spec.descriptor, kFrameworkMethodSpecs[j].descriptor) == 0 &&
                ids[i] == ids[j])
                return Fail(error, "duplicate transaction code within " +
                            std::string(spec.descriptor) + ": " + spec.method + " and " +
                            kFrameworkMethodSpecs[j].method);
        }
    }
    return true;
}

bool InstallFrameworkProtocol(const FrameworkTransactionIds& ids, std::string* error) {
    if (!ValidateFrameworkTransactions(ids, error)) return false;
    std::lock_guard<std::mutex> lock(installation_mutex);
    if (installed.load(std::memory_order_relaxed))
        return Fail(error, "framework transaction table already installed");
    installed_ids = ids;
    installed.store(true, std::memory_order_release);
    return true;
}

uint32_t FrameworkCode(FrameworkMethod method) {
    if (!installed.load(std::memory_order_acquire))
        throw std::logic_error("framework transaction table is not installed");
    return installed_ids.at(static_cast<std::size_t>(method));
}

const char* FrameworkMethodName(const char* descriptor, uint32_t code) {
    if (!descriptor || !installed.load(std::memory_order_acquire)) return "unknown";
    for (std::size_t i = 0; i < installed_ids.size(); ++i) {
        if (installed_ids[i] == code &&
            std::strcmp(kFrameworkMethodSpecs[i].descriptor, descriptor) == 0)
            return kFrameworkMethodSpecs[i].method;
    }
    return "unknown";
}

}  // namespace backend::android17::os::detail
