#pragma once

#include <javaless/backend/backend.hpp>
#include <javaless/backend/selected.hpp>

namespace jl::graphics {

template<backend::Backend T = DefaultBackend>
    requires backend::ContextProvider<T>
using Extent = typename T::Context::Window::Extent;

} // namespace jl::graphics
