#pragma once

#include <javaless/backend/backend.hpp>
#include <javaless/backend/selected.hpp>

#include <expected>

namespace jl::content {
template<backend::Backend T>
    requires backend::ContextProvider<T>
class Context;
}

namespace jl::view {

// A copied Window is a borrowed view of the same platform-owned window. It
// neither retains that window nor extends the associated Context's lifetime.
template<backend::Backend T = DefaultBackend>
    requires backend::ContextProvider<T>
class [[clang::trivial_abi]] Window final {
    using Implementation = typename T::Context::Window;

public:
    using Error = typename Implementation::Error;
    using Extent = typename Implementation::Extent;

    Window() noexcept = default;
    ~Window() noexcept = default;
    Window(const Window&) noexcept = default;
    Window& operator=(const Window&) noexcept = default;
    Window(Window&&) noexcept = default;
    Window& operator=(Window&&) noexcept = default;

    [[clang::always_inline]] inline void release() noexcept { backend_.release(); }
    [[nodiscard, clang::always_inline]] inline Extent extent() const noexcept {
        return backend_.extent();
    }

    // Requests a later frame. The backend may coalesce requests; it must not
    // synchronously re-enter application drawing from this operation.
    [[nodiscard, clang::always_inline]] inline std::expected<void, Error> redraw() const noexcept {
        return backend_.redraw();
    }

private:
    friend class content::Context<T>;
    explicit Window(Implementation window) noexcept : backend_(window) {}
    Implementation backend_{};
};

} // namespace jl::view
