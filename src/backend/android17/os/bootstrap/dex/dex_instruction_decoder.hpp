#pragma once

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

namespace backend::android17::os::detail {

inline constexpr std::size_t kMaxDexInstructionBytes = 128 * 1024;

struct DexInstructionBoundary {
    std::size_t byte_offset = 0;
    std::size_t byte_size = 0;
    bool is_payload = false;
};

enum class DecodeErrorCode : std::uint8_t {
    incomplete_code_units,
    method_too_large,
    unaligned_payload,
    truncated_packed_switch,
    truncated_sparse_switch,
    truncated_array_header,
    truncated_array_payload,
    unknown_payload_signature,
    invalid_opcode,
    invalid_format,
    truncated_instruction,
    invalid_argument_count,
};

// Error storage never allocates.
// A present dex_pc is an offset in 16-bit code units; messages have static lifetime.
struct DecodeError {
    DecodeErrorCode code = DecodeErrorCode::incomplete_code_units;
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

}  // namespace backend::android17::os::detail
