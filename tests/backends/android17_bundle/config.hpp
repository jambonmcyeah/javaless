#pragma once

#include "parcel/bundle_codec.hpp"

namespace jl::testing {

struct BundleProvider {
    using Parcel = backend::ndk::Parcel;
    using Bundle = core::BundleData;
    template<backend::ParcelValue Value>
    using ParcelCodec = backend::android17::ParcelCodec<Value>;
};

} // namespace jl::testing

namespace jl {
using DefaultBackend = testing::BundleProvider;
} // namespace jl
