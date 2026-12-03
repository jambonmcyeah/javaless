#pragma once

#include <javaless/backend/context/context.hpp>
#include <javaless/backend/hardware_buffer/hardware_buffer.hpp>
#include <javaless/backend/parcel/parcel.hpp>

namespace jl::backend {

// A provider declares the components it supplies. Each frontend checks its own
// component; an unrelated missing or invalid alias does not disable a valid one.
// An empty provider supplies no usable component and is not a Backend.
template<class Provider>
concept Backend = ContextProvider<Provider> || HardwareBufferProvider<Provider> || ParcelProvider<Provider>;

} // namespace jl::backend
