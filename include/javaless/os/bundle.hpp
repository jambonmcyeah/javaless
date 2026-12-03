#pragma once

#include <javaless/backend/backend.hpp>
#include <javaless/backend/selected.hpp>

namespace jl::os {

// Intentional export of the selected provider's actual Bundle value. Merely
// declaring this association does not install a reader or writer; Parcel's
// typed operations independently check the provider-selected codec.
template<backend::Backend T = DefaultBackend>
    requires requires { typename T::Bundle; }
using Bundle = typename T::Bundle;

} // namespace jl::os
