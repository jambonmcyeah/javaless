#pragma once

#include <javaless/content/context.hpp>

namespace javaless::integration {

// Composition-only access. Application code obtains its Context from an
// Activity callback; backend state construction is absent from that API.
struct ContextAccess final {
    template<backend::ContextBackend T = Backend>
    [[nodiscard]] static JAVALESS_FORCE_INLINE content::Context<T> create(ref<typename T::State> state) noexcept {
        return content::Context<T>(state);
    }
};

} // namespace javaless::integration
