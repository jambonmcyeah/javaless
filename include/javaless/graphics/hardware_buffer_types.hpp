#pragma once

#include <javaless/backend/backend.hpp>
#include <javaless/backend/selected.hpp>

namespace jl::graphics {

// These names expose the selected component's actual public value types.
// Backends translate private errors or formats before returning this interface.
template<backend::HardwareBufferProvider T = DefaultBackend>
using HardwareBufferError = typename T::HardwareBuffer::Error;
template<backend::HardwareBufferProvider T = DefaultBackend>
using HardwareBufferErrorCode = typename T::HardwareBuffer::Error::Code;
template<backend::HardwareBufferProvider T = DefaultBackend>
using HardwareBufferDescription = typename T::HardwareBuffer::Description;
template<backend::HardwareBufferProvider T = DefaultBackend>
using HardwareBufferFormat = typename T::HardwareBuffer::Description::Format;
template<backend::HardwareBufferProvider T = DefaultBackend>
using HardwareBufferUsage = typename T::HardwareBuffer::Usage;
template<backend::HardwareBufferProvider T = DefaultBackend>
using HardwareBufferUsageFlag = typename T::HardwareBuffer::Usage::Flag;

} // namespace jl::graphics
