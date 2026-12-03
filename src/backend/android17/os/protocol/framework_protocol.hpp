#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace backend::android17::os::detail {

// This ordered schema is transferred as plain integers in the sealed handoff.
// Stub.TRANSACTION_* values already include FIRST_CALL_TRANSACTION.
// Bump the schema version whenever entry order or meaning changes.
inline constexpr uint32_t kFrameworkProtocolSchemaVersion = 1;
enum class FrameworkMethod : std::size_t {
    ActivityManagerAttachApplication,
    ActivityManagerFinishAttachApplication,
    ActivityClientControllerActivityIdle,
    ActivityClientControllerActivityResumed,
    ActivityClientControllerActivityTopResumedStateLost,
    ActivityClientControllerActivityPaused,
    ActivityClientControllerActivityStopped,
    ActivityClientControllerActivityDestroyed,
    ActivityClientControllerFinishActivity,
    ActivityTaskManagerStartActivity,
    ActivityTaskManagerGetActivityClientController,
    WindowManagerOpenSession,
    ApplicationThreadBindApplication,
    ApplicationThreadScheduleTransaction,
    ApplicationThreadScheduleExit,
    ApplicationThreadScheduleSuicide,
    ApplicationThreadScheduleCrash,
    WindowSessionAddToDisplay,
    WindowSessionRemove,
    WindowSessionRelayout,
    WindowSessionRelayout2,
    WindowSessionFinishDrawing,
    WindowSessionSetOnBackInvokedCallbackInfo,
    WindowResized,
    WindowInsetsControlChanged,
    WindowDispatchAppVisibility,
    WindowDispatchGetNewSurface,
    OnBackInvokedCallbackOnBackInvoked,
    Count,
};
inline constexpr std::size_t kFrameworkMethodCount =
    static_cast<std::size_t>(FrameworkMethod::Count);
using FrameworkTransactionIds = std::array<uint32_t, kFrameworkMethodCount>;

struct FrameworkMethodSpec {
    const char* descriptor;
    const char* method;
    uint32_t pinned_code;
};
extern const std::array<FrameworkMethodSpec, kFrameworkMethodCount> kFrameworkMethodSpecs;

FrameworkTransactionIds PinnedFrameworkTransactions();
bool ValidateFrameworkTransactions(const FrameworkTransactionIds& ids, std::string* error);

// Called exactly once before starting Binder workers. Release supplies the
// captured platform table; only the early wrapper uses the pinned AOSP table.
bool InstallFrameworkProtocol(const FrameworkTransactionIds& ids, std::string* error);
uint32_t FrameworkCode(FrameworkMethod method);
const char* FrameworkMethodName(const char* descriptor, uint32_t code);

}  // namespace backend::android17::os::detail
