#pragma once

#include <javaless/backend/ndk/parcel.hpp>

namespace jl::testing::parcel {
struct Provider {
    using Context = void;
    using HardwareBuffer = void;
    using Parcel = backend::ndk::Parcel;
};
} // namespace jl::testing::parcel

namespace jl { using DefaultBackend = testing::parcel::Provider; }
