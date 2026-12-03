#pragma once

#include <core/result.hpp>
#include <core/semantic.hpp>

namespace sdk::view {

class Window {
public:
    virtual ~Window() = default;
    [[nodiscard]] virtual core::semantic::Extent extent() const noexcept = 0;
    // Schedules a frame after the current callback returns; requests may be coalesced.
    [[nodiscard]] virtual core::Status redraw() = 0;
};

} // namespace sdk::view
