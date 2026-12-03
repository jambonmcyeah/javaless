#pragma once

#include <backend/android17/os/bundle_codec.hpp>
#include <backend/android17/view/input_channel.hpp>
#include <backend/ndk/ndk.h>
#include <core/bundle_data.hpp>

namespace backend::android17 {

// The versioned Bundle codec composes with the implemented stable components.
// The legacy activity/context adapter is not a typed provider component.
struct Android17Backend final {
    using HardwareBuffer = ndk::hardware::HardwareBuffer;
    using Audio = ndk::media::Audio;
    using Parcel = ndk::os::Parcel;
    using Bundle = core::BundleData;
    using InputChannel = view::InputChannel;
    using SurfaceControl = ndk::view::SurfaceControl;
    template<contracts::os::ParcelValue Value>
    using ParcelCodec = os::ParcelCodec<Value>;
};

} // namespace backend::android17
