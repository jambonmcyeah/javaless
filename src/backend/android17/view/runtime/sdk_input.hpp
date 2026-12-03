#pragma once

#include "backend/android17/view/runtime/input_channel.hpp"

#include <sdk/view/input_event.hpp>

#include <optional>

namespace sdk::app { class ActivitySession; }
namespace sdk::content { class Context; }

namespace backend::android17::view::detail {

// The private transport has already validated the packet. Unsupported actions
// are left unhandled rather than fabricated as another public input event.
[[nodiscard]] std::optional<sdk::view::InputEvent> to_sdk_input(const InputEvent& event) noexcept;

// Bridge returned application failures into the input transport callback's
// result before entering its noexcept drain boundary. The caller checks that
// the session is active; these helpers never turn a failed callback into throw.
[[nodiscard]] InputResult<bool> dispatch_sdk_input(sdk::app::ActivitySession& session,
    const sdk::view::InputEvent& event) noexcept;
[[nodiscard]] InputResult<bool> dispatch_sdk_back(sdk::app::ActivitySession& session,
    sdk::content::Context& context) noexcept;

} // namespace backend::android17::view::detail
