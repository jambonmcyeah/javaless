#pragma once

#include <javaless/graphics/extent.hpp>

#include <cstddef>
#include <limits>
#include <span>

namespace jl::graphics {

// Borrowed RGBA8888 bytes for the current software draw callback. The platform
// keeps the mapping alive until the callback returns. This descriptor neither
// owns nor unlocks storage and provides no painting API or native-window claim.
template<backend::Backend T = DefaultBackend>
    requires backend::ContextProvider<T>
struct RgbaFrame {
    std::span<std::byte> pixels;
    Extent<T> extent;
    std::size_t stride_bytes;

    [[nodiscard]] constexpr bool valid() const noexcept {
        if (extent.width <= 0 || extent.height <= 0) return false;
        constexpr auto maximum = std::numeric_limits<std::size_t>::max();
        const auto width = static_cast<std::size_t>(extent.width);
        if (width > maximum / 4) return false;
        const auto visible_row = width * 4;
        if (stride_bytes < visible_row) return false;
        const auto preceding_rows = static_cast<std::size_t>(extent.height - 1);
        if (preceding_rows > (maximum - visible_row) / stride_bytes) return false;
        return preceding_rows * stride_bytes + visible_row <= pixels.size();
    }
};

} // namespace jl::graphics
