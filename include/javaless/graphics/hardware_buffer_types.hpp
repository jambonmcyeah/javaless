#pragma once

#include <javaless/backend/backend.hpp>
#include <javaless/backend/selected.hpp>
#include <javaless/core/hardware_buffer_semantics.hpp>

namespace jl::graphics {

template<backend::Backend T = DefaultBackend>
using HardwareBufferFormat = semantic::HardwareBufferFormat<semantic::FrontendDomain<T>>;
template<backend::Backend T = DefaultBackend>
using HardwareBufferUsageFlag = semantic::HardwareBufferUsageFlag<semantic::FrontendDomain<T>>;
template<backend::Backend T = DefaultBackend>
using HardwareBufferUsage = semantic::HardwareBufferUsage<semantic::FrontendDomain<T>>;
template<backend::Backend T = DefaultBackend>
using HardwareBufferDescription = semantic::HardwareBufferDescription<semantic::FrontendDomain<T>>;

} // namespace jl::graphics
