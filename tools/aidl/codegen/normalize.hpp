#pragma once

#include "tools/aidl/codegen/model.hpp"

#include <expected>

namespace jl::tools::aidl {
class Schema;

namespace codegen {

// Converts a resolved/validated AOSP AST once. The result owns all metadata and
// retains no AST pointers, Java field offsets or Parcel wire offsets. An opaque
// declaration remains an external codec requirement, never an empty codec.
// Do not normalize the same Schema concurrently: upstream constant rendering
// uses mutable evaluation caches and temporarily views array element types.
[[nodiscard]] std::expected<Model, NormalizeError> normalize(
    const Schema& schema, SourceSet sources = {}) noexcept;

} // namespace codegen
} // namespace jl::tools::aidl
