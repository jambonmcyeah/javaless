#pragma once

#include "tools/aidl_codegen/model.hpp"

#include <expected>
#include <string>

namespace tools::aidl::codegen {

class [[clang::trivial_abi]] EmitErrorCode final {
public:
    [[nodiscard]] static constexpr EmitErrorCode invalid_model() noexcept { return EmitErrorCode{Kind::invalid_model}; }
    [[nodiscard]] static constexpr EmitErrorCode unsupported_type() noexcept { return EmitErrorCode{Kind::unsupported_type}; }
    [[nodiscard]] static constexpr EmitErrorCode external_schema_required() noexcept { return EmitErrorCode{Kind::external_schema_required}; }
    [[nodiscard]] static constexpr EmitErrorCode recursive_value() noexcept { return EmitErrorCode{Kind::recursive_value}; }
    friend constexpr bool operator==(EmitErrorCode, EmitErrorCode) noexcept = default;

private:
    enum class Kind { invalid_model, unsupported_type, external_schema_required, recursive_value };
    explicit constexpr EmitErrorCode(Kind kind) noexcept : kind_(kind) {}
    Kind kind_;
};

struct EmitError {
    EmitErrorCode code;
    std::string declaration;
    std::string member;
    std::string message;
};

struct SemanticRecordProjection {
    std::string canonical_name;
    std::string java_class_descriptor;
    std::vector<Field> fields;
    // Identifies the separately pinned semantic schema/reference DEX. This is
    // never presented as fields that came from declaration-only source AIDL.
    SourceSet sources;
    bool sized_parcelable = false;
};

struct EmitOptions {
    // One build action owns all three outputs; use an identifier unique within
    // the final process. It is encoded injectively before becoming a C symbol.
    std::string unit;
    std::string c_header;
    // Opaque pointers describe a required external semantic schema. They never
    // acquire an empty codec or a successful native implementation implicitly.
    bool allow_external_codecs = false;
    std::vector<SemanticRecordProjection> semantic_records{};
};

struct GeneratedFiles {
    std::string schema_id;
    std::string c_header;
    std::string cpp_header;
    std::string llvm_header;
};

// The single normalized model determines records, semantic binding metadata,
// typed operation signatures, and C++ entry wrappers together. No target C ABI
// size or Parcel wire offset is guessed while this host generator runs.
[[nodiscard]] std::expected<GeneratedFiles, EmitError> emit(
    const Model& model, const EmitOptions& options) noexcept;

} // namespace tools::aidl::codegen
