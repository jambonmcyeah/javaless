#pragma once

#include <javaless/backend/backend.hpp>
#include <javaless/backend/selected.hpp>

namespace jl::os {

// Intentional backend exports. A capability describes implementation support;
// permission, current device presence, and operation results are separate.
template<backend::Backend T = DefaultBackend>
    requires backend::ContextProvider<T>
using Capabilities = typename T::Context::Capabilities;

template<backend::Backend T = DefaultBackend>
    requires backend::ContextProvider<T>
using Capability = typename Capabilities<T>::Capability;

} // namespace jl::os
