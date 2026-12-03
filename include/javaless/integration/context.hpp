#pragma once

#include <javaless/content/context.hpp>

namespace jl::integration {

// Composition-only access. Application code obtains its Context from an
// Activity callback; backend state construction is absent from that API.
struct ContextAccess final {
    template<backend::ContextBackend T = Backend>
    [[nodiscard]] [[clang::always_inline]] static inline content::Context<T> create(ref<typename T::State> state) noexcept {
        return content::Context<T>(state);
    }
};

} // namespace jl::integration
