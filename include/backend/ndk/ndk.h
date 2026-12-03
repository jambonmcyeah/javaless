#pragma once

#include <backend/ndk/hardware/hardware_buffer.hpp>
#include <backend/ndk/media/audio.hpp>
#include <backend/ndk/os/looper.hpp>
#include <backend/ndk/os/parcel.hpp>

namespace backend::ndk {

// Stable native components; selection does not create or own runtime objects.
struct NdkBackend final {
    using HardwareBuffer = hardware::HardwareBuffer;
    using Audio = media::Audio;
    using Looper = os::Looper;
    using Parcel = os::Parcel;
};

} // namespace backend::ndk
