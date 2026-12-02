#pragma once

#include <javaless/core/error.hpp>

#include <algorithm>
#include <limits>
#include <cstddef>
#include <cstdint>
#include <span>

namespace jl::graphics {

template<class T = Backend>
using Extent = semantic::Extent<semantic::FrontendDomain<T>>;

template<class T = Backend>
struct Rect {
    std::int32_t x;
    std::int32_t y;
    std::int32_t width;
    std::int32_t height;
};

template<class T = Backend>
struct Color {
    std::uint8_t red;
    std::uint8_t green;
    std::uint8_t blue;
    std::uint8_t alpha = 255;
};

// A borrowed, writable view of RGBA8888 pixels. The storage must remain mapped
// for this view's entire lifetime. Drawing replaces pixels; it does not blend.
template<class T = Backend>
class Canvas {
public:
    [[nodiscard]] static Result<Canvas, Error<T>> from_rgba8888(
        std::span<std::byte> storage, Extent<T> extent, std::size_t stride_bytes) noexcept;

    [[nodiscard]] [[clang::always_inline]] inline Extent<T> extent() const noexcept { return extent_; }
    [[nodiscard]] [[clang::always_inline]] inline std::size_t stride_bytes() const noexcept { return stride_bytes_; }

    // Returns the visible pixels, excluding row padding. Out-of-range rows are
    // empty. A returned span has the same borrowed lifetime as this canvas.
    [[nodiscard]] std::span<std::byte> row(std::int32_t y) const noexcept;
    void clear(Color<T> color) noexcept;
    void fill_rect(Rect<T> rectangle, Color<T> color) noexcept;

private:
    Canvas(std::span<std::byte> storage, Extent<T> extent, std::size_t stride_bytes) noexcept
        : storage_(storage), extent_(extent), stride_bytes_(stride_bytes) {}

    std::span<std::byte> storage_;
    Extent<T> extent_;
    std::size_t stride_bytes_;
};

template<class T>
Result<Canvas<T>, Error<T>> Canvas<T>::from_rgba8888(std::span<std::byte> storage, Extent<T> extent,
                                    std::size_t stride_bytes) noexcept {
    if (extent.width <= 0 || extent.height <= 0) {
        return std::unexpected(Error<T>{ErrorCode<T>::invalid_argument(), "Canvas dimensions must be positive"});
    }
    const auto width = static_cast<std::size_t>(extent.width);
    const auto height = static_cast<std::size_t>(extent.height);
    constexpr auto maximum = std::numeric_limits<std::size_t>::max();
    if (width > maximum / 4 || stride_bytes < width * 4) {
        return std::unexpected(Error<T>{ErrorCode<T>::invalid_argument(), "Canvas stride is smaller than its pixels"});
    }
    const auto row_bytes = width * 4;
    if (height - 1 > (maximum - row_bytes) / stride_bytes ||
        storage.size() < (height - 1) * stride_bytes + row_bytes) {
        return std::unexpected(Error<T>{ErrorCode<T>::invalid_argument(), "Canvas storage does not cover its pixels"});
    }
    return Canvas<T>(storage, extent, stride_bytes);
}

template<class T>
std::span<std::byte> Canvas<T>::row(std::int32_t y) const noexcept {
    if (y < 0 || y >= extent_.height) {
        return {};
    }
    return storage_.subspan(static_cast<std::size_t>(y) * stride_bytes_,
                            static_cast<std::size_t>(extent_.width) * 4);
}

template<class T>
void Canvas<T>::clear(Color<T> color) noexcept {
    fill_rect({0, 0, extent_.width, extent_.height}, color);
}

template<class T>
void Canvas<T>::fill_rect(Rect<T> rectangle, Color<T> color) noexcept {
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

} // namespace jl::graphics
