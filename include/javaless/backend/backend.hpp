#pragma once

#include <javaless/backend/contracts.hpp>
#include <javaless/backend/hardware_buffer_types.hpp>
#include <javaless/backend/parcel.hpp>

#include <type_traits>

namespace jl::backend {

// A provider composition names every component. void explicitly means that a
// component is unavailable; any provided component must satisfy its complete
// contract. Frontend templates additionally require the component they use.
// A resource-only provider has State = void and needs no context operations.
template<class T>
concept Backend = requires {
    typename T::State;
    typename T::HardwareBuffer;
    typename T::Parcel;
} && (std::is_void_v<typename T::State> || Context<T>) &&
     (std::is_void_v<typename T::HardwareBuffer> || HardwareBufferProvider<T>) &&
     (std::is_void_v<typename T::Parcel> || ParcelProvider<T>);

} // namespace jl::backend
