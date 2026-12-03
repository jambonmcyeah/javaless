#pragma once

#include <javaless/backend/ndk/hardware_buffer/hardware_buffer.hpp>

namespace hardware_buffer_example {

// This executable uses the hardware-buffer component only. No Context or Parcel
// implementation is claimed or selected by this composition.
struct Provider {
    using HardwareBuffer = jl::backend::ndk::HardwareBuffer;
};

} // namespace hardware_buffer_example

namespace jl {
using DefaultBackend = hardware_buffer_example::Provider;
}
