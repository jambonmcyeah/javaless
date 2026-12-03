#pragma once

#include <javaless/backend/backend.hpp>
#include <javaless/backend/selected.hpp>
#include <javaless/core/semantic.hpp>

namespace jl::os {

// These values report implemented operations, not a grant of OS permission.
template<backend::Backend T = DefaultBackend>
using Capability = semantic::Capability<semantic::FrontendDomain<T>>;

template<backend::Backend T = DefaultBackend>
using Capabilities = semantic::Capabilities<semantic::FrontendDomain<T>>;

} // namespace jl::os
