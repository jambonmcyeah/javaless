#pragma once

#include <javaless/view/window.hpp>

#include <expected>
#include <string_view>

namespace jl::integration { struct ContextAccess; }

namespace jl::content {

// A platform-owned context is borrowed by value. This frontend contains only
// the selected backend view: its operations have no virtual backend dispatch.
// The platform keeps the referenced state alive for every use of the view.
template<backend::Backend T = DefaultBackend>
    requires backend::ContextProvider<T>
class [[clang::trivial_abi]] Context final {
    using Implementation = typename T::Context;

public:
    using Error = typename Implementation::Error;
    using Capabilities = typename Implementation::Capabilities;
    using Capability = typename Capabilities::Capability;
    using Window = view::Window<T>;

    Context() noexcept = default;
    ~Context() noexcept = default;
    Context(const Context&) noexcept = default;
    Context& operator=(const Context&) noexcept = default;
    Context(Context&&) noexcept = default;
    Context& operator=(Context&&) noexcept = default;

    [[clang::always_inline]] inline void release() noexcept { backend_.release(); }
    [[nodiscard, clang::always_inline]] inline Window window() const noexcept {
        return Window{backend_.window()};
    }
    [[nodiscard, clang::always_inline]] inline std::expected<void, Error> finish() const noexcept {
        return backend_.finish();
    }
    [[nodiscard, clang::always_inline]] inline std::string_view package_name() const noexcept {
        return backend_.package_name();
    }
    [[nodiscard, clang::always_inline]] inline Capabilities capabilities() const noexcept {
        return backend_.capabilities();
    }

private:
    friend struct integration::ContextAccess;
    explicit Context(Implementation context) noexcept : backend_(context) {}
    Implementation backend_{};
};

} // namespace jl::content
