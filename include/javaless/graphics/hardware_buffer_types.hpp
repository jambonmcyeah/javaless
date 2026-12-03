#pragma once

#include <javaless/backend/backend.hpp>
#include <javaless/backend/selected.hpp>

namespace jl::graphics {

// These names expose the selected component's actual public value types.
// Backends translate private errors or formats before returning this interface.
template<backend::Backend T = DefaultBackend>
    requires backend::HardwareBufferProvider<T>
using HardwareBufferError = typename T::HardwareBuffer::Error;
template<backend::Backend T = DefaultBackend>
    requires backend::HardwareBufferProvider<T>
using HardwareBufferErrorCode = typename T::HardwareBuffer::Error::Code;
template<backend::Backend T = DefaultBackend>
    requires backend::HardwareBufferProvider<T>
using HardwareBufferDescription = typename T::HardwareBuffer::Description;
template<backend::Backend T = DefaultBackend>
    requires backend::HardwareBufferProvider<T>
using HardwareBufferFormat = typename T::HardwareBuffer::Description::Format;
template<backend::Backend T = DefaultBackend>
    requires backend::HardwareBufferProvider<T>
using HardwareBufferUsage = typename T::HardwareBuffer::Usage;
template<backend::Backend T = DefaultBackend>
    requires backend::HardwareBufferProvider<T>
using HardwareBufferUsageFlag = typename T::HardwareBuffer::Usage::Flag;

} // namespace jl::graphics
