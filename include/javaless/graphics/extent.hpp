#pragma once

#include <javaless/backend/selected.hpp>
#include <javaless/core/semantic.hpp>

namespace jl::graphics {

template<class T = Backend>
using Extent = semantic::Extent<semantic::FrontendDomain<T>>;

} // namespace jl::graphics
