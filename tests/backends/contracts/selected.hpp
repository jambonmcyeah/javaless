#pragma once

// A configuration may deliberately select no components. Each frontend must
// require its own component rather than assuming that every provider has it.
namespace contract_selection {
struct Provider {
    using Context = void;
    using HardwareBuffer = void;
    using Parcel = void;
};
} // namespace contract_selection

namespace jl {
using DefaultBackend = contract_selection::Provider;
} // namespace jl
