#pragma once

#include <javaless/backend/parcel.hpp>

#include <type_traits>

namespace jl::backend {

// A composition declares its component types. void explicitly leaves a
// component unavailable; consuming frontend templates require that component.
// The other component contracts extend this check when those APIs are added.
template<class T>
concept Backend = requires {
    typename T::State;
    typename T::HardwareBuffer;
    typename T::Parcel;
} && (std::is_void_v<typename T::Parcel> || ParcelProvider<T>);

} // namespace jl::backend
