#pragma once

#include <javaless/backend/contracts.hpp>
#include <javaless/core/error.hpp>
#include <javaless/core/ref.hpp>
#include <javaless/graphics/canvas.hpp>

namespace javaless::content {
template<backend::ContextBackend T>
class Context;
}

namespace javaless::view {

// A borrowed facade. The selected backend state must outlive every copy.
// Assignment is deleted because ref assignment writes through its binding.
template<backend::WindowBackend T = Backend>
class Window final {
public:
    Window(const Window&) noexcept = default;
    Window(Window&&) noexcept = default;
    Window& operator=(const Window&) = delete;
    Window& operator=(Window&&) = delete;

    [[nodiscard]] JAVALESS_FORCE_INLINE graphics::Extent<T> extent() const noexcept {
        return semantic::map_extent<semantic::FrontendDomain<T>>(T::extent(state_));
    }
    // Schedules a frame after the current callback returns; requests may be coalesced.
    [[nodiscard]] JAVALESS_FORCE_INLINE Status<T> redraw() noexcept {
        return semantic::map_status<semantic::FrontendDomain<T>>(T::redraw(state_));
    }

private:
    explicit Window(ref<typename T::State> state) noexcept : state_(state) {}
    template<backend::ContextBackend U>
    friend class content::Context;
    ref<typename T::State> state_;
};

} // namespace javaless::view
