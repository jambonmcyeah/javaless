#pragma once

#include <core/semantic.hpp>

#include <cstddef>
#include <limits>
#include <span>

namespace sdk::graphics {

// Callback-only borrowed pixel storage. This value neither owns a mapping nor
// paints pixels. Only visible bytes of the final row must be present.
struct RgbaFrame final {
    std::span<std::byte> pixels;
    core::semantic::Extent extent{};
    std::size_t stride_bytes = 0;

    [[nodiscard, clang::always_inline]] bool valid() const noexcept {
        if (extent.width <= 0 || extent.height <= 0) return false;
        constexpr auto maximum = std::numeric_limits<std::size_t>::max();
        const auto width = static_cast<std::size_t>(extent.width);
        const auto height = static_cast<std::size_t>(extent.height);
        if (width > maximum / 4) return false;
        const auto row_bytes = width * 4;
        if (stride_bytes < row_bytes || height - 1 > (maximum - row_bytes) / stride_bytes) return false;
        return pixels.size() >= (height - 1) * stride_bytes + row_bytes;
    }
};

} // namespace sdk::graphics
