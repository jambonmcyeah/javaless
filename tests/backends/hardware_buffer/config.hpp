#pragma once

#include <javaless/backend/ndk/hardware_buffer/hardware_buffer.hpp>

namespace jl::testing::hardware {

// Only the selected component is named; other test compositions can replace it.
struct Provider {
    using HardwareBuffer = jl::backend::ndk::HardwareBuffer;
};

} // namespace jl::testing::hardware

namespace jl {
using DefaultBackend = testing::hardware::Provider;
}
