#pragma once

#include "backend/android17/os/bundle_codec.hpp"

namespace testing {

struct BundleProvider {
    using Parcel = backend::ndk::os::Parcel;
    using Bundle = core::BundleData;
    template<backend::contracts::os::ParcelValue Value>
    using ParcelCodec = backend::android17::os::ParcelCodec<Value>;
};

} // namespace testing

namespace backend {
using DefaultBackend = testing::BundleProvider;
} // namespace backend
