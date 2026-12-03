#pragma once

#include <core/semantic.hpp>

#include <cstdint>
#include <expected>

struct AIBinder;

namespace backend::android17::view::detail {

// Native IWindowSession.finishDrawing wire operation. Binders are borrowed for
// this synchronous submission; code is captured from the installed protocol.
[[nodiscard]] std::expected<void, core::semantic::Error<>> acknowledge_frame(
    AIBinder* session, AIBinder* window, std::uint32_t code, std::int32_t sequence) noexcept;

} // namespace backend::android17::view::detail
