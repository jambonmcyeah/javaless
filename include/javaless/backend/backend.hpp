#pragma once

#include <javaless/backend/contracts.hpp>
#include <javaless/backend/hardware_buffer_types.hpp>
#include <javaless/backend/parcel.hpp>

#include <type_traits>

namespace jl::backend {

// A provider is a type-level composition, never a runtime dispatch object.
// Every component is named explicitly. void declares an unavailable component;
// a supplied component must satisfy its full contract, including associated
// types. Frontends additionally require the particular component they consume.
template<class Provider>
concept Backend = requires {
    typename Provider::Context;
    typename Provider::HardwareBuffer;
    typename Provider::Parcel;
} && (std::is_void_v<typename Provider::Context> || ContextProvider<Provider>) &&
     (std::is_void_v<typename Provider::HardwareBuffer> || HardwareBufferProvider<Provider>) &&
     (std::is_void_v<typename Provider::Parcel> || ParcelProvider<Provider>);

} // namespace jl::backend
