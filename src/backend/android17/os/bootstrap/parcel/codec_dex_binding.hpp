#pragma once

#include "backend/android17/os/bootstrap/dex/dex_catalog.hpp"
#include "backend/android17/os/bootstrap/native/codec_schema.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace backend::android17::os::detail {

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

// Recheck the complete semantic/wire binding before native lowering. This is a
// structural validation of owned compiler IR, not a substitute for obtaining
// source methods from the verified production DexCatalog. It uses no LLVM API.
[[nodiscard]] std::expected<void, CodecBindError> validate_codec_record_plan(
    const CodecSchemaBinding& schema, const CodecRecordPlan& plan) noexcept;

// Bind read and write capabilities independently. Every requested semantic field
// must have an unambiguous, descriptor-compatible dataflow to its actual Parcel
// operation. Unsupported control flow and unknown vendor writes are errors.
// The supplied method is exact: no source-order, naming or sample-value guessing.
[[nodiscard]] std::expected<CodecRecordPlan, CodecBindError> bind_codec_record(
    const CodecSchemaBinding& schema, std::uint32_t type,
    CodecOperationRole role, const SnapshotMethod& method,
    const CodecDexSource& source) noexcept;

[[nodiscard]] std::expected<CodecRecordPlan, CodecBindError> bind_codec_record(
    const CodecSchemaBinding& schema, std::uint32_t type,
    CodecOperationRole role, const SnapshotMethod& method,
    DexCatalog& catalog) noexcept;

} // namespace backend::android17::os::detail
