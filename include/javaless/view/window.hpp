#pragma once

#include <javaless/backend/backend.hpp>
#include <javaless/core/error.hpp>
#include <javaless/core/ref.hpp>
#include <javaless/graphics/extent.hpp>

namespace jl::content {
template<backend::Backend T>
    requires backend::Context<T>
class Context;
}

namespace jl::view {

// A borrowed facade. The selected backend state must outlive every copy.
// Assignment is deleted because ref assignment writes through its binding.
template<backend::Backend T = DefaultBackend>
    requires backend::Window<T>
class Window final {
public:
    Window(const Window&) noexcept = default;
    Window(Window&&) noexcept = default;
    Window& operator=(const Window&) = delete;
    Window& operator=(Window&&) = delete;

    [[nodiscard]] [[clang::always_inline]] inline graphics::Extent<T> extent() const noexcept {
        return semantic::map_extent<semantic::FrontendDomain<T>>(T::extent(state_));
    }
    // Schedules a frame after the current callback returns; requests may be coalesced.
    [[nodiscard]] [[clang::always_inline]] inline Status<T> redraw() noexcept {
        return semantic::map_status<semantic::FrontendDomain<T>>(T::redraw(state_));
    }

private:
    explicit Window(ref<typename T::State> state) noexcept : state_(state) {}
    template<backend::Backend U>
        requires backend::Context<U>
    friend class content::Context;
    ref<typename T::State> state_;
};

} // namespace jl::view
