#pragma once

#include "backend/common/os/bootstrap/dex/dex_catalog.hpp"
#include "backend/common/os/bootstrap/codec_schema.hpp"

#include <concepts>
#include <cstdint>
#include <span>
#include <string_view>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace backend::common::os::detail {

inline constexpr std::uint32_t no_codec_member = UINT32_MAX;

// These bootstrap-only categories preserve the actual Java Parcel operation.
// They are compiler IR, never an interpreted instruction stream after exec.
enum class CodecWireEncoding {
    int32, int64, float32, float64, boolean, byte, string16, string8,
    boolean_array, byte_array, char_array, int32_array, int64_array,
    float32_array, float64_array,
};

struct CodecWireStep {
    CodecWireEncoding encoding = CodecWireEncoding::int32;
    // A missing member explicitly discards a device-only read. On writes it
    // requires literal_bits proved by the actual writer's DEX instructions.
    std::uint32_t member_index = no_codec_member;
    std::uint32_t type = no_codec_type;
    std::uint32_t dex_pc = 0;
    std::uint32_t source_method = 0; // Index into source_methods/source_identities.
    SnapshotField field;
    // Java register representation: floating-point literals retain IEEE bits.
    // The encoding determines the width and interpretation, not a C++ cast.
    std::optional<std::uint64_t> literal_bits;
};

struct CodecRecordPlan {
    std::string schema_id;
    std::string target_id;
    std::uint32_t type = no_codec_type;
    CodecOperationRole role = CodecOperationRole::read_value;
    SnapshotMethod method;
    CodecRecordFraming framing = CodecRecordFraming::none;
    // Exact DEX methods and archive/entry/SHA-1 identities used by the plan.
    // These contain no live bootstrap pointers and survive source destruction.
    std::vector<SnapshotMethod> source_methods;
    std::vector<std::string> source_identities;
    // Actual Parcel call order, independent of generated C record member order.
    std::vector<CodecWireStep> steps;
};

class [[clang::trivial_abi]] CodecBindErrorCode final {
public:
    [[nodiscard]] static constexpr CodecBindErrorCode invalid_schema() noexcept { return CodecBindErrorCode{Kind::invalid_schema}; }
    [[nodiscard]] static constexpr CodecBindErrorCode unavailable_method() noexcept { return CodecBindErrorCode{Kind::unavailable_method}; }
    [[nodiscard]] static constexpr CodecBindErrorCode invalid_bytecode() noexcept { return CodecBindErrorCode{Kind::invalid_bytecode}; }
    [[nodiscard]] static constexpr CodecBindErrorCode unsupported_flow() noexcept { return CodecBindErrorCode{Kind::unsupported_flow}; }
    [[nodiscard]] static constexpr CodecBindErrorCode incompatible_field() noexcept { return CodecBindErrorCode{Kind::incompatible_field}; }
    [[nodiscard]] static constexpr CodecBindErrorCode missing_field() noexcept { return CodecBindErrorCode{Kind::missing_field}; }
    [[nodiscard]] static constexpr CodecBindErrorCode duplicate_field() noexcept { return CodecBindErrorCode{Kind::duplicate_field}; }
    [[nodiscard]] static constexpr CodecBindErrorCode unproved_write() noexcept { return CodecBindErrorCode{Kind::unproved_write}; }
    friend constexpr bool operator==(CodecBindErrorCode, CodecBindErrorCode) noexcept = default;

private:
    enum class Kind {
        invalid_schema, unavailable_method, invalid_bytecode, unsupported_flow,
        incompatible_field, missing_field, duplicate_field, unproved_write,
    };
    explicit constexpr CodecBindErrorCode(Kind value) noexcept : value_(value) {}
    Kind value_;
};

struct CodecBindError {
    CodecBindErrorCode code;
    SnapshotMethod method;
    std::optional<std::uint32_t> dex_pc;
    std::string field;
    std::string message;
};

// A nonowning bootstrap source adapter. Its context and callbacks must outlive
// binding. Production delegates exclusively to the verified DexCatalog; tests
// supply instruction bytes and references but use the same bounded AOSP decoder.
struct CodecDexSource {
    void* context = nullptr;
    std::expected<ReaderMethod, std::string> (*find_method)(void*, const SnapshotMethod&) noexcept = nullptr;
    std::expected<SnapshotMethod, std::string> (*method_reference)(void*, std::uint32_t, std::uint32_t) noexcept = nullptr;
    std::expected<SnapshotField, std::string> (*field_reference)(void*, std::uint32_t, std::uint32_t) noexcept = nullptr;
};

// Versioned binding specification. The common analyzer supports instance
// entries with a receiver, one Parcel input and at most one int flags input.
// Slots count DEX words from the first incoming register; receiver is slot zero.
struct CodecDexEntryBinding {
    std::string_view name;
    std::string_view descriptor;
    std::uint32_t input_words = 0;
    std::uint32_t parcel_input_word = 0;
    std::optional<std::uint32_t> flags_input_word;
};

// One native primitive equivalence asserted by the selected version. Reads are
// virtual zero-argument value calls; writes are virtual one-value void calls.
// These signatures and semantic encodings are part of the target's contract,
// not guessed from a method name in the common analyzer.
struct CodecDexOperationBinding {
    CodecOperationRole role = CodecOperationRole::read_value;
    std::string_view name;
    std::string_view descriptor;
    std::string_view value_descriptor;
    CodecWireEncoding encoding = CodecWireEncoding::int32;
};

struct CodecDexTargetBinding {
    std::string_view identity;
    std::string_view platform;
    std::string_view parcel_descriptor;
    std::optional<CodecDexEntryBinding> reader;
    std::optional<CodecDexEntryBinding> writer;
    std::span<const CodecDexOperationBinding> operations;
};

// The returned borrowed metadata must outlive binding/validation. Its contents
// are checked before use; this concept checks only the declared operation shape.
template<class T>
concept CodecDexTarget = requires {
    { T::binding() } noexcept -> std::same_as<CodecDexTargetBinding>;
};

// Compiled analysis leaves. The constrained public entry points below select
// immutable target metadata without introducing a runtime backend vtable.
[[nodiscard]] std::expected<void, CodecBindError> validate_codec_record_plan_with_target(
    const CodecSchemaBinding& schema, const CodecRecordPlan& plan,
    const CodecDexTargetBinding& target) noexcept;

[[nodiscard]] std::expected<CodecRecordPlan, CodecBindError> bind_codec_record_with_target(
    const CodecSchemaBinding& schema, std::uint32_t type,
    CodecOperationRole role, const SnapshotMethod& method,
    const CodecDexSource& source, const CodecDexTargetBinding& target) noexcept;

[[nodiscard]] std::expected<CodecRecordPlan, CodecBindError> bind_codec_record_with_target(
    const CodecSchemaBinding& schema, std::uint32_t type,
    CodecOperationRole role, const SnapshotMethod& method,
    DexCatalog& catalog, const CodecDexTargetBinding& target) noexcept;

// Recheck owned compiler IR before native lowering. This structural validation
// does not replace verified DexCatalog input or a version's primitive semantics.
template<CodecDexTarget Target>
[[nodiscard]] std::expected<void, CodecBindError> validate_codec_record_plan(
    const CodecSchemaBinding& schema, const CodecRecordPlan& plan) noexcept {
    return validate_codec_record_plan_with_target(schema, plan, Target::binding());
}

// Read/write capabilities are independent. Root entry identity comes from the
// exact generated record metadata and must be admitted by the selected target.
template<CodecDexTarget Target>
[[nodiscard]] std::expected<CodecRecordPlan, CodecBindError> bind_codec_record(
    const CodecSchemaBinding& schema, std::uint32_t type,
    CodecOperationRole role, const SnapshotMethod& method,
    const CodecDexSource& source) noexcept {
    return bind_codec_record_with_target(schema, type, role, method, source, Target::binding());
}

template<CodecDexTarget Target>
[[nodiscard]] std::expected<CodecRecordPlan, CodecBindError> bind_codec_record(
    const CodecSchemaBinding& schema, std::uint32_t type,
    CodecOperationRole role, const SnapshotMethod& method,
    DexCatalog& catalog) noexcept {
    return bind_codec_record_with_target(schema, type, role, method, catalog, Target::binding());
}

} // namespace backend::common::os::detail
