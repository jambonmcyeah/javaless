#pragma once

#include <backend/ndk/hardware/hardware_buffer.hpp>
#include <backend/ndk/media/audio.hpp>
#include <backend/ndk/os/parcel.hpp>
#include <backend/ndk/os/codec.hpp>
#include <backend/ndk/os/module_loader.hpp>

namespace backend::ndk {

// Stable native components; selection does not create or own runtime objects.
struct NdkBackend final {
    using HardwareBuffer = hardware::HardwareBuffer;
    using Audio = media::Audio;
    using Parcel = os::Parcel;
    using Codec = os::Codec;
    using ModuleLoader = os::ModuleLoader;
};

} // namespace backend::ndk
