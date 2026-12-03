#pragma once

#include <sdk/app/activity_session.hpp>

namespace backend::android17::app::detail {

enum class LifecycleTarget { started, resumed, paused, stopped, destroyed };

// Follows the Android 17 TransactionExecutor path before completing the
// requested callback. Intermediate callbacks do not send framework ACKs.
// A failed callback stops the path and retains the last completed SDK state.
// The caller reports only the requested transaction after this succeeds.
[[nodiscard]] core::Status apply_lifecycle_request(
    sdk::app::ActivitySession& session, LifecycleTarget target) noexcept;

} // namespace backend::android17::app::detail
