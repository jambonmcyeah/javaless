#pragma once

#include <backend/contracts/value_types.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace art {
class Instruction;
}

namespace backend::common::os::detail {

inline constexpr std::size_t kMaxDexInstructionBytes = 128 * 1024;

struct DexInstructionBoundary {
    std::size_t byte_offset = 0;
    std::size_t byte_size = 0;
    bool is_payload = false;
};

class [[clang::trivial_abi]] DecodeErrorCode final {
public:
    [[nodiscard]] static constexpr DecodeErrorCode incomplete_code_units() noexcept { return DecodeErrorCode{Kind::incomplete_code_units}; }
    [[nodiscard]] static constexpr DecodeErrorCode method_too_large() noexcept { return DecodeErrorCode{Kind::method_too_large}; }
    [[nodiscard]] static constexpr DecodeErrorCode unaligned_payload() noexcept { return DecodeErrorCode{Kind::unaligned_payload}; }
    [[nodiscard]] static constexpr DecodeErrorCode truncated_packed_switch() noexcept { return DecodeErrorCode{Kind::truncated_packed_switch}; }
    [[nodiscard]] static constexpr DecodeErrorCode truncated_sparse_switch() noexcept { return DecodeErrorCode{Kind::truncated_sparse_switch}; }
    [[nodiscard]] static constexpr DecodeErrorCode truncated_array_header() noexcept { return DecodeErrorCode{Kind::truncated_array_header}; }
    [[nodiscard]] static constexpr DecodeErrorCode truncated_array_payload() noexcept { return DecodeErrorCode{Kind::truncated_array_payload}; }
    [[nodiscard]] static constexpr DecodeErrorCode unknown_payload_signature() noexcept { return DecodeErrorCode{Kind::unknown_payload_signature}; }
    [[nodiscard]] static constexpr DecodeErrorCode invalid_opcode() noexcept { return DecodeErrorCode{Kind::invalid_opcode}; }
    [[nodiscard]] static constexpr DecodeErrorCode invalid_format() noexcept { return DecodeErrorCode{Kind::invalid_format}; }
    [[nodiscard]] static constexpr DecodeErrorCode truncated_instruction() noexcept { return DecodeErrorCode{Kind::truncated_instruction}; }
    [[nodiscard]] static constexpr DecodeErrorCode invalid_argument_count() noexcept { return DecodeErrorCode{Kind::invalid_argument_count}; }
    friend constexpr bool operator==(DecodeErrorCode, DecodeErrorCode) noexcept = default;

private:
    friend struct DecodeError;
    enum class Kind : std::uint8_t {
        incomplete_code_units, method_too_large, unaligned_payload, truncated_packed_switch, truncated_sparse_switch, truncated_array_header, truncated_array_payload, unknown_payload_signature, invalid_opcode, invalid_format, truncated_instruction, invalid_argument_count
    };
    explicit constexpr DecodeErrorCode(Kind value) noexcept : value_(value) {}
    Kind value_;
};
static_assert(backend::contracts::ClosedCode<DecodeErrorCode>);

// Error storage never allocates.
// A present dex_pc is an offset in 16-bit code units; messages have static lifetime.
struct DecodeError {
    DecodeErrorCode code = DecodeErrorCode::incomplete_code_units();
    std::optional<std::size_t> dex_pc;

    [[nodiscard]] std::string_view message() const noexcept;
};

// Owns aligned code units and checks every instruction/payload extent before
// exposing ART's unchecked typed operand accessors. Offsets here are bytes;
// offsets inside DEX branch instructions remain signed counts of 16-bit code units.
class DecodedDexInstructions {
public:
    // Malformed input is a reported error. Allocation failures and unexpected
    // dependency exceptions terminate at this noexcept boundary.
    [[nodiscard]] static std::expected<DecodedDexInstructions, DecodeError> decode(
        std::span<const std::uint8_t> bytes) noexcept;

    [[nodiscard]] std::span<const DexInstructionBoundary> boundaries() const noexcept {
        return boundaries_;
    }

    // Payload records and offsets inside an instruction are never executable.
    // The returned pointer remains valid while this owner is unchanged.
    [[nodiscard]] const art::Instruction* instruction_at(std::size_t byte_offset) const noexcept;

private:
    std::vector<std::uint16_t> code_units_;
    std::vector<DexInstructionBoundary> boundaries_;
};

}  // namespace backend::common::os::detail
