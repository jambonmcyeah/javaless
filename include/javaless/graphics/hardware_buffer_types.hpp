#pragma once

#include <javaless/backend/selected.hpp>
#include <javaless/core/hardware_buffer_semantics.hpp>

namespace javaless::graphics {

template<class T = Backend>
using HardwareBufferFormat = semantic::HardwareBufferFormat<semantic::FrontendDomain<T>>;
template<class T = Backend>
using HardwareBufferUsageFlag = semantic::HardwareBufferUsageFlag<semantic::FrontendDomain<T>>;
template<class T = Backend>
using HardwareBufferUsage = semantic::HardwareBufferUsage<semantic::FrontendDomain<T>>;
template<class T = Backend>
using HardwareBufferDescription = semantic::HardwareBufferDescription<semantic::FrontendDomain<T>>;

} // namespace javaless::graphics
