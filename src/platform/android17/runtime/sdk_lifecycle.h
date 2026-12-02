#pragma once

#include <javaless/app/activity_session.hpp>

namespace execapp {

enum class LifecycleTarget { started, resumed, paused, stopped, destroyed };

// Follows the Android 17 TransactionExecutor path before completing the
// requested callback. Intermediate callbacks do not send framework ACKs.
// A failed callback stops the path and retains the last completed SDK state.
// The caller reports only the requested transaction after this succeeds.
[[nodiscard]] javaless::Status<> apply_lifecycle_request(
    javaless::ref<javaless::app::ActivitySession<>> session, LifecycleTarget target) noexcept;

} // namespace execapp
