#pragma once

#include "backend/android17/os/bootstrap/native/codec_schema.hpp"
#include "backend/android17/os/bootstrap/parcel/codec_dex_binding.hpp"
#include "backend/android17/os/parcel/codec_module.hpp"

#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace backend::android17::os::detail {

class [[clang::trivial_abi]] CodecCompileErrorCode final {
public:
    [[nodiscard]] static constexpr CodecCompileErrorCode invalid_schema() noexcept { return CodecCompileErrorCode{Kind::invalid_schema}; }
    [[nodiscard]] static constexpr CodecCompileErrorCode unavailable_codec() noexcept { return CodecCompileErrorCode{Kind::unavailable_codec}; }
    [[nodiscard]] static constexpr CodecCompileErrorCode llvm_failure() noexcept { return CodecCompileErrorCode{Kind::llvm_failure}; }
    [[nodiscard]] static constexpr CodecCompileErrorCode link_failure() noexcept { return CodecCompileErrorCode{Kind::link_failure}; }
    friend constexpr bool operator==(CodecCompileErrorCode, CodecCompileErrorCode) noexcept = default;
private:
    enum class Kind { invalid_schema, unavailable_codec, llvm_failure, link_failure };
    explicit constexpr CodecCompileErrorCode(Kind value) noexcept : value_(value) {}
    Kind value_;
};

struct CodecCompileError {
    CodecCompileErrorCode code;
    std::string operation;
    std::uint32_t type = no_codec_type;
    std::string message;
};

// Compiles only the explicitly requested operations (all when the selection is
// empty). Declaration-only semantic projections require independent verified
// DEX read/write plans. Structured AIDL framing comes from generated metadata.
// The result contains native code and diagnostics, never an opcode interpreter.
[[nodiscard]] std::expected<CodecArtifact, CodecCompileError> compile_native_codecs(
    const CodecSchemaBinding& schema, std::span<const CodecRecordPlan> records,
    std::span<const std::string_view> selected_operations = {}) noexcept;

} // namespace backend::android17::os::detail
