#pragma once

#include <javaless/core/ref.hpp>

#include "runtime/input_channel.h"

#include <javaless/view/input_event.hpp>

#include <optional>

namespace execapp {

// The private transport has already validated the packet. Unsupported actions
// are left unhandled rather than fabricated as another public input event.
[[nodiscard]] std::optional<javaless::view::InputEvent<>> to_sdk_input(
    javaless::ref<const InputEvent> event) noexcept;

} // namespace execapp
