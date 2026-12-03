#pragma once

#include <backend/ndk/hardware/hardware_buffer.hpp>

namespace testing::hardware {

// Only the selected component is named; other test compositions can replace it.
struct Provider {
    using HardwareBuffer = backend::ndk::hardware::HardwareBuffer;
};

} // namespace testing::hardware

namespace backend {
using DefaultBackend = testing::hardware::Provider;
}
