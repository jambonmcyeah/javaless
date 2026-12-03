#pragma once

#include <core/semantic.hpp>

#include <cstdint>
#include <expected>

namespace backend::android17::view::detail {

// WindowManager coordinates are signed 32-bit values. Subtract in a wider
// domain and validate before narrowing or committing new window state.
[[nodiscard]] inline std::expected<core::semantic::Extent, core::semantic::Error<>> window_extent(
        std::int32_t left, std::int32_t top, std::int32_t right, std::int32_t bottom) noexcept {
    const auto width = static_cast<std::int64_t>(right) - left;
    const auto height = static_cast<std::int64_t>(bottom) - top;
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384) {
        return std::unexpected(core::semantic::Error<>{core::semantic::ErrorCode::invalid_argument(),
            "Window dimensions must be within 1..16384"});
    }
    return core::semantic::Extent{static_cast<std::int32_t>(width), static_cast<std::int32_t>(height)};
}

} // namespace backend::android17::view::detail
