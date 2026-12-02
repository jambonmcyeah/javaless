#pragma once

#include <javaless/core/result.hpp>

#include <cstddef>
#include <cstdint>
#include <span>

namespace javaless::graphics {

struct Extent {
    std::int32_t width;
    std::int32_t height;
    friend bool operator==(Extent, Extent) noexcept = default;
};

struct Rect {
    std::int32_t x;
    std::int32_t y;
    std::int32_t width;
    std::int32_t height;
};

struct Color {
    std::uint8_t red;
    std::uint8_t green;
    std::uint8_t blue;
    std::uint8_t alpha = 255;
};

// A borrowed, writable view of RGBA8888 pixels. The storage must remain mapped
// for this view's entire lifetime. Drawing replaces pixels; it does not blend.
class Canvas {
public:
    [[nodiscard]] static Result<Canvas> from_rgba8888(
        std::span<std::byte> storage, Extent extent, std::size_t stride_bytes) noexcept;

    [[nodiscard]] Extent extent() const noexcept { return extent_; }
    [[nodiscard]] std::size_t stride_bytes() const noexcept { return stride_bytes_; }

    // Returns the visible pixels, excluding row padding. Out-of-range rows are
    // empty. A returned span has the same borrowed lifetime as this canvas.
    [[nodiscard]] std::span<std::byte> row(std::int32_t y) const noexcept;
    void clear(Color color) noexcept;
    void fill_rect(Rect rectangle, Color color) noexcept;

private:
    Canvas(std::span<std::byte> storage, Extent extent, std::size_t stride_bytes) noexcept
        : storage_(storage), extent_(extent), stride_bytes_(stride_bytes) {}

    std::span<std::byte> storage_;
    Extent extent_;
    std::size_t stride_bytes_;
};

} // namespace javaless::graphics
