#pragma once

#include "backend/android17/view/runtime/input_channel.hpp"

#include <sdk/view/input_event.hpp>

#include <optional>

namespace backend::android17::view::detail {

// The private transport has already validated the packet. Unsupported actions
// are left unhandled rather than fabricated as another public input event.
[[nodiscard]] std::optional<sdk::view::InputEvent> to_sdk_input(const InputEvent& event);

} // namespace backend::android17::view::detail
