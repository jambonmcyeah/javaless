#pragma once

#include "common/parcel/native_parcel.hpp"
#include "common/parcel/parcel_wire.hpp"

namespace execapp {

struct NativeParcelResult {
    bool complete = false;
    std::string error;
    uint32_t steps = 0;
    int32_t consumed_bytes = 0;
    bool has_bounds = false;
    parcel_wire::Rect bounds{};
    std::vector<parcel_wire::Value> registers;
};

// Calls an already compiled native entrypoint. The function table contains
// only this executable's bounded Parcel transport helpers, reconstructed in
// the new address space. No instruction stream is decoded or interpreted.
NativeParcelResult RunNativeParcel(const MappedNativeParcelProgram& program,
                                  const AParcel* parcel,
                                  const parcel_wire::Limits& limits = {});

}  // namespace execapp
