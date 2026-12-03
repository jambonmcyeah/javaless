#pragma once

#include <backend/contracts/backend.hpp>
#include <backend/selected.hpp>

namespace sdk::hardware {

// These names expose the selected component's actual public value types.
// Backends translate private errors or formats before returning this interface.
template<backend::contracts::hardware::HardwareBufferProvider T = backend::DefaultBackend>
using HardwareBufferError = typename T::HardwareBuffer::Error;
template<backend::contracts::hardware::HardwareBufferProvider T = backend::DefaultBackend>
using HardwareBufferErrorCode = decltype(T::HardwareBuffer::Error::code);
template<backend::contracts::hardware::HardwareBufferProvider T = backend::DefaultBackend>
using HardwareBufferDescription = typename T::HardwareBuffer::Description;
template<backend::contracts::hardware::HardwareBufferProvider T = backend::DefaultBackend>
using HardwareBufferFormat = typename T::HardwareBuffer::Description::Format;
template<backend::contracts::hardware::HardwareBufferProvider T = backend::DefaultBackend>
using HardwareBufferUsage = typename T::HardwareBuffer::Usage;
template<backend::contracts::hardware::HardwareBufferProvider T = backend::DefaultBackend>
using HardwareBufferUsageFlag = typename T::HardwareBuffer::Usage::Flag;

} // namespace sdk::hardware
