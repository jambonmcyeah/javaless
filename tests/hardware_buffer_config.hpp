#pragma once

namespace jl::testing::hardware {

// Individual test compositions add only the hardware component they exercise.
struct EmptyProvider {
    using Context = void;
    using HardwareBuffer = void;
    using Parcel = void;
};

} // namespace jl::testing::hardware

namespace jl {
using DefaultBackend = testing::hardware::EmptyProvider;
}
