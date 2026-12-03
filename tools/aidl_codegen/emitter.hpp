#pragma once

#include "tools/aidl_codegen/model.hpp"

#include <expected>
#include <concepts>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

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
    // Entry identities come from the pinned projection manifest. The selected
    // target decides which entry contracts its device binder implements.
    struct Entry {
        std::string name;
        std::string descriptor;
    };
    Entry reader{};
    Entry writer{};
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

struct TargetIdentity {
    // Both views must remain valid throughout emit(), including record planning
    // and serialization. Target implementations normally return string literals.
    std::string_view name;
    std::string_view cpp_namespace;
    std::uint32_t codec_abi_version;
};

// A target owns version-specific admission rules and output identity. It does
// not own record layout, the C ABI, or LLVM validation. No native headers are
// needed to define or consume this contract.
template<class T>
concept GenerationTarget = requires(const Model& model, const EmitOptions& options) {
    { T::identity() } noexcept -> std::same_as<TargetIdentity>;
    { T::validate(model, options) } noexcept -> std::same_as<std::expected<void, EmitError>>;
};

namespace detail {
[[nodiscard]] std::expected<GeneratedFiles, EmitError> emit(
    const Model& model, const EmitOptions& options, TargetIdentity target) noexcept;
} // namespace detail

// The single normalized model determines records, semantic binding metadata,
// typed operation signatures, and C++ entry wrappers together. No target C ABI
// size or Parcel wire offset is guessed while this host generator runs.
template<GenerationTarget T>
[[nodiscard]] std::expected<GeneratedFiles, EmitError> emit(
    const Model& model, const EmitOptions& options) noexcept {
    if (auto valid = T::validate(model, options); !valid) {
        return std::unexpected(std::move(valid.error()));
    }
    return detail::emit(model, options, T::identity());
}

} // namespace tools::aidl::codegen
