#pragma once

#include <backend/ndk/hardware/hardware_buffer.hpp>

namespace hardware_buffer_example {

// This executable uses the hardware-buffer component only. No Context or Parcel
// implementation is claimed or selected by this composition.
struct Provider {
    using HardwareBuffer = backend::ndk::hardware::HardwareBuffer;
};

} // namespace hardware_buffer_example

namespace backend {
using DefaultBackend = hardware_buffer_example::Provider;
}
