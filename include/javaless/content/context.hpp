#pragma once

#include <javaless/backend/backend.hpp>
#include <javaless/core/error.hpp>
#include <javaless/core/ref.hpp>
#include <javaless/os/capabilities.hpp>
#include <javaless/view/window.hpp>

#include <string_view>

namespace jl::integration { struct ContextAccess; }

namespace jl::content {

// Runtime owns the backend state. This facade stores one state borrow inside
// its window. Returned references and string views must not outlive that state;
// the window reference must also not outlive this facade.
template<backend::Backend T = DefaultBackend>
    requires backend::Context<T>
class Context final {
public:
    Context(const Context&) noexcept = default;
    Context(Context&&) noexcept = default;
    Context& operator=(const Context&) = delete;
    Context& operator=(Context&&) = delete;

    [[nodiscard]] [[clang::always_inline]] inline ref<view::Window<T>> window() & noexcept { return window_; }
    [[nodiscard]] [[clang::always_inline]] inline ref<const view::Window<T>> window() const & noexcept { return window_; }
    ref<view::Window<T>> window() && = delete;
    ref<const view::Window<T>> window() const && = delete;

    [[nodiscard]] [[clang::always_inline]] inline Status<T> finish() noexcept {
        return semantic::map_status<semantic::FrontendDomain<T>>(T::finish(window_.state_));
    }
    [[nodiscard]] [[clang::always_inline]] inline std::string_view package_name() const noexcept {
        return T::package_name(window_.state_);
    }
    [[nodiscard]] [[clang::always_inline]] inline os::Capabilities<T> capabilities() const noexcept {
        return semantic::map_capabilities<semantic::FrontendDomain<T>>(
            T::capabilities(window_.state_));
    }

private:
    friend struct integration::ContextAccess;
    explicit Context(ref<typename T::State> state) noexcept : window_(state) {}
    view::Window<T> window_;
};

} // namespace jl::content
