#pragma once

#include <javaless/core/result.hpp>
#include <javaless/graphics/canvas.hpp>

namespace javaless::view {

class Window {
public:
    virtual ~Window() noexcept = default;
    [[nodiscard]] virtual graphics::Extent extent() const noexcept = 0;
    // Schedules a frame after the current callback returns; requests may be coalesced.
    [[nodiscard]] virtual Status redraw() noexcept = 0;
};

} // namespace javaless::view
