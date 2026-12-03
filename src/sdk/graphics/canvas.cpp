#include <sdk/graphics/canvas.hpp>

#include <algorithm>
#include <limits>

namespace sdk::graphics {

core::Result<Canvas> Canvas::from_rgba8888(std::span<std::byte> storage, Extent extent,
                                    std::size_t stride_bytes) {
    if (extent.width <= 0 || extent.height <= 0) {
        return std::unexpected(core::Error{core::ErrorCode::invalid_argument, "Canvas dimensions must be positive"});
    }
    const auto width = static_cast<std::size_t>(extent.width);
    const auto height = static_cast<std::size_t>(extent.height);
    constexpr auto maximum = std::numeric_limits<std::size_t>::max();
    if (width > maximum / 4 || stride_bytes < width * 4) {
        return std::unexpected(core::Error{core::ErrorCode::invalid_argument, "Canvas stride is smaller than its pixels"});
    }
    const auto row_bytes = width * 4;
    if (height - 1 > (maximum - row_bytes) / stride_bytes ||
        storage.size() < (height - 1) * stride_bytes + row_bytes) {
        return std::unexpected(core::Error{core::ErrorCode::invalid_argument, "Canvas storage does not cover its pixels"});
    }
    return Canvas(storage, extent, stride_bytes);
}

std::span<std::byte> Canvas::row(std::int32_t y) const noexcept {
    if (y < 0 || y >= extent_.height) {
        return {};
    }
    return storage_.subspan(static_cast<std::size_t>(y) * stride_bytes_,
                            static_cast<std::size_t>(extent_.width) * 4);
}

void Canvas::clear(Color color) noexcept {
    fill_rect({0, 0, extent_.width, extent_.height}, color);
}

void Canvas::fill_rect(Rect rectangle, Color color) noexcept {
    if (rectangle.width <= 0 || rectangle.height <= 0) {
        return;
    }
    const auto left = std::clamp<std::int64_t>(rectangle.x, 0, extent_.width);
    const auto top = std::clamp<std::int64_t>(rectangle.y, 0, extent_.height);
    const auto right = std::clamp<std::int64_t>(
        static_cast<std::int64_t>(rectangle.x) + rectangle.width, 0, extent_.width);
    const auto bottom = std::clamp<std::int64_t>(
        static_cast<std::int64_t>(rectangle.y) + rectangle.height, 0, extent_.height);
    for (auto y = top; y < bottom; ++y) {
        auto pixels = row(static_cast<std::int32_t>(y));
        for (auto x = left; x < right; ++x) {
            const auto offset = static_cast<std::size_t>(x) * 4;
            pixels[offset] = std::byte{color.red};
            pixels[offset + 1] = std::byte{color.green};
            pixels[offset + 2] = std::byte{color.blue};
            pixels[offset + 3] = std::byte{color.alpha};
        }
    }
}

} // namespace sdk::graphics
