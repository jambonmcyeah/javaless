#pragma once

#include <javaless/content/context.hpp>

namespace jl::integration {

// Composition entry point for the platform integration. Application-facing
// Context has no constructor or accessor exposing its concrete backend view.
struct ContextAccess final {
    template<backend::Backend T = DefaultBackend>
        requires backend::ContextProvider<T>
    [[nodiscard, clang::always_inline]] static inline content::Context<T> create(
        typename T::Context context) noexcept {
        return content::Context<T>{context};
    }
};

} // namespace jl::integration
