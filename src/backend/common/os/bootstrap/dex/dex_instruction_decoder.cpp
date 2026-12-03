/*
 * Portions Copyright (C) 2011 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "backend/common/os/bootstrap/dex/dex_instruction_decoder.hpp"

#include <dex/dex_instruction-inl.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <utility>

namespace backend::common::os::detail {
namespace {

using ArtInstruction = art::Instruction;

// Adapted from MethodVerifierImpl::ComputeWidthsAndCountOps in Android 17:
// https://android.googlesource.com/platform/art/+/b753cf97923c3695338d21466fa14c57b480a59a/runtime/verifier/method_verifier.cc
// ART's ordinary iterator and SizeInCodeUnits() assume these bounds were already
// checked. Keep the small upstream width guard here, without importing ART's
// runtime verifier. Fixed formats and every operand remain decoded by ART.
// Project additions reject unknown NOP signatures and unaligned payloads, and
// impose the compiler's existing method-size limit before allocating storage.
std::expected<DexInstructionBoundary, DecodeError> bounded_width(
    const ArtInstruction& instruction, std::size_t remaining_code_units,
    std::size_t byte_offset) noexcept {
    const auto failure = [byte_offset](DecodeErrorCode code) noexcept {
        return std::unexpected(DecodeError{code, byte_offset / sizeof(std::uint16_t)});
    };
    const auto data = instruction.Fetch16(0);
    const auto opcode = instruction.Opcode();
    std::size_t width = 0;
    const bool payload = opcode == ArtInstruction::NOP && data != 0;
    if (payload && byte_offset % 4 != 0) {
        return failure(DecodeErrorCode::unaligned_payload());
    }
    if (opcode == ArtInstruction::NOP) {
        const auto switch_width = [&](std::size_t base, std::size_t entry) noexcept {
            if (base > remaining_code_units) return false;
            // ART's count is 16-bit, so this multiplication cannot overflow.
            width = base + instruction.Fetch16(1) * entry;
            return width <= remaining_code_units;
        };
        switch (data) {
            case ArtInstruction::kPackedSwitchSignature:
                if (!switch_width(4, 2)) return failure(DecodeErrorCode::truncated_packed_switch());
                break;
            case ArtInstruction::kSparseSwitchSignature:
                if (!switch_width(2, 4)) return failure(DecodeErrorCode::truncated_sparse_switch());
                break;
            case ArtInstruction::kArrayDataSignature: {
                if (remaining_code_units < 4) return failure(DecodeErrorCode::truncated_array_header());
                const std::uint16_t element_size = instruction.Fetch16(1);
                const std::uint32_t length = instruction.Fetch16(2) |
                    (std::uint32_t{instruction.Fetch16(3)} << 16);
                const std::uint64_t bytes = std::uint64_t{element_size} * length;
                const std::uint64_t units = 4 + (bytes + 1) / 2;
                if (units > remaining_code_units) return failure(DecodeErrorCode::truncated_array_payload());
                width = static_cast<std::size_t>(units);
                break;
            }
            case 0:
                width = 1;
                break;
            default:
                return failure(DecodeErrorCode::unknown_payload_signature());
        }
    } else {
        if ((ArtInstruction::VerifyFlagsOf(opcode) & ArtInstruction::kVerifyError) != 0) {
            return failure(DecodeErrorCode::invalid_opcode());
        }
        width = ArtInstruction::SizeInCodeUnits(ArtInstruction::FormatOf(opcode));
        if (width == 0) return failure(DecodeErrorCode::invalid_format());
        if (width > remaining_code_units) return failure(DecodeErrorCode::truncated_instruction());
        if (instruction.HasVarArgs() &&
            static_cast<std::uint32_t>(instruction.VRegA()) > ArtInstruction::kMaxVarArgRegs) {
            return failure(DecodeErrorCode::invalid_argument_count());
        }
    }
    return DexInstructionBoundary{byte_offset, width * sizeof(std::uint16_t), payload};
}

}  // namespace

std::string_view DecodeError::message() const noexcept {
    switch (code.value_) {
        case DecodeErrorCode::Kind::incomplete_code_units:
            return "DEX instruction bytes must contain complete code units";
        case DecodeErrorCode::Kind::method_too_large:
            return "DEX instruction bytes exceed the reader method limit";
        case DecodeErrorCode::Kind::unaligned_payload: return "unaligned DEX payload";
        case DecodeErrorCode::Kind::truncated_packed_switch: return "truncated packed-switch payload";
        case DecodeErrorCode::Kind::truncated_sparse_switch: return "truncated sparse-switch payload";
        case DecodeErrorCode::Kind::truncated_array_header: return "truncated array-data header";
        case DecodeErrorCode::Kind::truncated_array_payload: return "truncated array-data payload";
        case DecodeErrorCode::Kind::unknown_payload_signature: return "unknown DEX payload signature";
        case DecodeErrorCode::Kind::invalid_opcode: return "invalid DEX opcode";
        case DecodeErrorCode::Kind::invalid_format: return "invalid DEX instruction format";
        case DecodeErrorCode::Kind::truncated_instruction: return "truncated DEX instruction";
        case DecodeErrorCode::Kind::invalid_argument_count: return "invalid DEX variable argument count";
    }
    return "unknown DEX instruction decoding failure";
}

std::expected<DecodedDexInstructions, DecodeError> DecodedDexInstructions::decode(
    std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.empty() || bytes.size() % sizeof(std::uint16_t) != 0) {
        return std::unexpected(DecodeError{DecodeErrorCode::incomplete_code_units(), std::nullopt});
    }
    if (bytes.size() > kMaxDexInstructionBytes) {
        return std::unexpected(DecodeError{DecodeErrorCode::method_too_large(), std::nullopt});
    }
    DecodedDexInstructions result;
    result.code_units_.resize(bytes.size() / sizeof(std::uint16_t));
    std::memcpy(result.code_units_.data(), bytes.data(), bytes.size());
    if constexpr (std::endian::native == std::endian::big) {
        for (auto& unit : result.code_units_) unit = std::byteswap(unit);
    }
    for (std::size_t pc = 0; pc < result.code_units_.size();) {
        const auto& instruction = *ArtInstruction::At(result.code_units_.data() + pc);
        auto boundary = bounded_width(instruction, result.code_units_.size() - pc,
                                      pc * sizeof(std::uint16_t));
        if (!boundary) {
            return std::unexpected(boundary.error());
        }
        result.boundaries_.push_back(*boundary);
        pc += boundary->byte_size / sizeof(std::uint16_t);
    }
    return result;
}

const art::Instruction* DecodedDexInstructions::instruction_at(std::size_t byte_offset) const noexcept {
    const auto found = std::ranges::lower_bound(boundaries_, byte_offset, {},
                                               &DexInstructionBoundary::byte_offset);
    if (found == boundaries_.end() || found->byte_offset != byte_offset || found->is_payload ||
        byte_offset / sizeof(std::uint16_t) >= code_units_.size()) {
        return nullptr;
    }
    return ArtInstruction::At(code_units_.data() + byte_offset / sizeof(std::uint16_t));
}

}  // namespace backend::common::os::detail
