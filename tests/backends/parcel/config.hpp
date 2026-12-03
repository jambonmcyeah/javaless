#pragma once

#include <javaless/backend/parcel/parcel.hpp>

namespace jl::testing::parcel {
struct Provider {
    using Parcel = backend::ndk::Parcel;
};
} // namespace jl::testing::parcel

namespace jl { using DefaultBackend = testing::parcel::Provider; }
