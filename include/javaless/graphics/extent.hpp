#pragma once

#include <javaless/backend/backend.hpp>
#include <javaless/backend/selected.hpp>
#include <javaless/core/semantic.hpp>

namespace jl::graphics {

template<backend::Backend T = DefaultBackend>
using Extent = semantic::Extent<semantic::FrontendDomain<T>>;

} // namespace jl::graphics
