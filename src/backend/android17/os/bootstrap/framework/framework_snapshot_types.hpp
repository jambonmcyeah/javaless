#pragma once

#include "backend/common/os/bootstrap/dex/dex_types.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace backend::android17::os::detail {

struct BootClasspath {
    std::vector<std::string> entries;
    std::string source;
};

enum class DexVisitResult { Continue, Stop, Error };
using DexVisitor = std::function<DexVisitResult(const backend::common::os::detail::DexImage&, std::string*)>;

using SnapshotObjectId = uint32_t;
inline constexpr SnapshotObjectId kNullSnapshotObject = 0;

struct SnapshotValue {
    enum class Kind { Int32, Int64, Float32, Float64, Object };
    Kind kind = Kind::Int32;
    // Integer values use their Java bit representation; narrow signed values
    // are sign-extended. Floating-point values contain their raw IEEE bits.
    uint64_t bits = 0;
    SnapshotObjectId object = kNullSnapshotObject;
    std::string runtime_descriptor;
};

// Public Class metadata is evaluated before exec, without interpreting ART's
// private Class fields. The dependency contains stable semantic values, never
// an object handle, so independent validation probes can compare it exactly.
struct SnapshotMetadata {
    SnapshotValue value;
    std::string dependency;
};

struct SerializedSample {
    std::string runtime_descriptor;
    std::vector<uint8_t> bytes;
    int32_t writer_end = 0;
};

}  // namespace backend::android17::os::detail
