#include "backend/common/os/bootstrap/dex/dex_instruction_decoder.hpp"

#include <dex/dex_instruction-inl.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using backend::common::os::detail::DecodedDexInstructions;
using ArtInstruction = art::Instruction;
int checks = 0;
int failures = 0;

void check(bool condition, const char* description) {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", description);
    }
}

std::vector<std::uint8_t> bytes(std::span<const std::uint16_t> words) {
    std::vector<std::uint8_t> result;
    result.reserve(words.size_bytes());
    for (const auto word : words) {
        result.push_back(static_cast<std::uint8_t>(word));
        result.push_back(static_cast<std::uint8_t>(word >> 8));
    }
    return result;
}

std::vector<std::uint8_t> bytes(std::initializer_list<std::uint16_t> words) {
    return bytes(std::span(words.begin(), words.size()));
}

backend::common::os::detail::DecodedDexInstructions decode(std::initializer_list<std::uint16_t> words) {
    auto result = backend::common::os::detail::DecodedDexInstructions::decode(bytes(words));
    if (!result) {
        const auto message = result.error().message();
        std::fprintf(stderr, "decoder fixture failed: %.*s\n", static_cast<int>(message.size()), message.data());
        std::exit(1);
    }
    return std::move(*result);
}

void test_noexcept_error_boundary() {
    static_assert(noexcept(backend::common::os::detail::DecodedDexInstructions::decode(std::span<const std::uint8_t>{})));
    static_assert(std::is_nothrow_copy_constructible_v<backend::common::os::detail::DecodeError>);
    static_assert(std::is_trivially_copyable_v<backend::common::os::detail::DecodeError>);
    const auto malformed = backend::common::os::detail::DecodedDexInstructions::decode(bytes({0x000e, 0x003e}));
    check(!malformed && malformed.error().code == backend::common::os::detail::DecodeErrorCode::invalid_opcode() &&
              malformed.error().dex_pc == 1,
          "typed instruction errors retain their exact code-unit position");
    const auto incomplete = backend::common::os::detail::DecodedDexInstructions::decode({});
    check(!incomplete && incomplete.error().code == backend::common::os::detail::DecodeErrorCode::incomplete_code_units() &&
              !incomplete.error().dex_pc,
          "errors before a method can be scanned carry no invented code-unit position");
}

void test_typed_operands() {
    const auto small = decode({0xf312});  // const/4 v3, -1.
    const auto* instruction = small.instruction_at(0);
    check(instruction && instruction->Opcode() == ArtInstruction::CONST_4 &&
          instruction->VRegA_11n() == 3 && instruction->VRegB_11n() == -1,
          "ART separates a signed const/4 literal from its destination register");
    const auto move16 = decode({0xfe02, 0xfedc});
    instruction = move16.instruction_at(0);
    check(instruction->VRegA_22x() == 254 && instruction->VRegB_22x() == 0xfedc,
          "ART decodes full-width move/from16 source registers");
    const auto move32 = decode({0x0003, 0xfedc, 0xabcd});
    instruction = move32.instruction_at(0);
    check(instruction->VRegA_32x() == 0xfedc && instruction->VRegB_32x() == 0xabcd,
          "ART decodes both 16-bit register operands without nibble extraction");
    const auto signed16 = decode({0x7f13, 0x8000});
    check(signed16.instruction_at(0)->VRegB_21s() == -32768,
          "ART sign-extends the minimum const/16 literal");
    const auto signed32 = decode({0x7f14, 0x0000, 0x8000});
    check(signed32.instruction_at(0)->VRegB_31i() == std::numeric_limits<std::int32_t>::min(),
          "ART sign-extends the minimum 32-bit literal");
    const auto wide = decode({0x0718, 0x3210, 0x7654, 0xba98, 0xfedc});
    check(wide.instruction_at(0)->VRegB_51l() == UINT64_C(0xfedcba9876543210),
          "ART preserves every bit of a 64-bit constant");
    const auto jumbo = decode({0x051b, 0x7654, 0xfedc});
    check(jumbo.instruction_at(0)->VRegB_31c() == UINT32_C(0xfedc7654),
          "ART decodes the complete jumbo reference index");
    const auto field = decode({0xab5b, 0xfedc});
    instruction = field.instruction_at(0);
    check(instruction->VRegA_22c() == 11 && instruction->VRegB_22c() == 10 &&
          instruction->VRegC_22c() == 0xfedc,
          "ART separates an object field index from both register operands");
    const auto lit8 = decode({0x03d8, 0x8005});
    instruction = lit8.instruction_at(0);
    check(instruction->VRegA_22b() == 3 && instruction->VRegB_22b() == 5 &&
          instruction->VRegC_22b() == -128,
          "ART decodes signed eight-bit arithmetic literals");
    const auto lit16 = decode({0x53d0, 0x8000});
    instruction = lit16.instruction_at(0);
    check(instruction->VRegA_22s() == 3 && instruction->VRegB_22s() == 5 &&
          instruction->VRegC_22s() == -32768,
          "ART decodes signed sixteen-bit arithmetic literals");
}

void test_branches_and_invokes() {
    for (const auto& words : std::vector<std::vector<std::uint16_t>>{
             {0xff28}, {0x0029, 0xffff}, {0x002a, 0xffff, 0xffff},
             {0x1032, 0xffff}, {0x0038, 0xffff}}) {
        const auto decoded = backend::common::os::detail::DecodedDexInstructions::decode(bytes(words));
        check(decoded && decoded->instruction_at(0)->GetTargetOffset() == -1,
              "ART returns a signed backward branch displacement for every supported branch format");
    }
    const auto compact = decode({0x5a71, 0xfedc, 0x4321});
    const auto* instruction = compact.instruction_at(0);
    std::array<std::uint32_t, ArtInstruction::kMaxVarArgRegs> arguments{};
    check(instruction->GetVarArgs(arguments.data()) == 5 &&
          arguments == std::array<std::uint32_t, 5>{1, 2, 3, 4, 10} &&
          instruction->VRegB_35c() == 0xfedc,
          "ART decodes all five compact invoke registers, including the fifth header register");
    const auto ranged = decode({0xff77, 0xabcd, 0xff00});
    instruction = ranged.instruction_at(0);
    check(instruction->VRegA_3rc() == 255 && instruction->VRegB_3rc() == 0xabcd &&
          instruction->VRegC_3rc() == 0xff00,
          "ART exposes range-invoke count, reference, and first register independently");
    const auto invalid = backend::common::os::detail::DecodedDexInstructions::decode(bytes({0x6071, 0, 0}));
    check(!invalid && invalid.error().message().find("argument count") != std::string::npos,
          "a short invoke count larger than the ART argument array is rejected before access");
}

void test_bounded_formats() {
    // One independently assembled representative of every fixed-width format
    // used by standard DEX, including the two four-code-unit invoke formats.
    const std::vector<std::vector<std::uint16_t>> instructions{
        {0x000e}, {0x1001}, {0xf112}, {0x010a}, {0xff28},
        {0x0029, 0xffff}, {0x0102, 0x0200}, {0x0138, 0xffff},
        {0x0113, 0xffff}, {0x0115, 0xffff}, {0x011a, 0x0001},
        {0x0190, 0x0302}, {0x01d8, 0xff02}, {0x1032, 0xffff},
        {0x10d0, 0xffff}, {0x1052, 0x0001}, {0x0003, 0x0100, 0x0200},
        {0x002a, 0xffff, 0xffff}, {0x012b, 0x0004, 0x0000},
        {0x0114, 0xffff, 0xffff}, {0x011b, 0x0001, 0x0001},
        {0x106e, 0x0001, 0x0002}, {0x0174, 0x0001, 0x0002},
        {0x10fa, 0x0001, 0x0002, 0x0003}, {0x01fb, 0x0001, 0x0002, 0x0003},
        {0x0118, 0, 0, 0, 0},
    };
    for (const auto& words : instructions) {
        const auto complete = bytes(words);
        const auto decoded = backend::common::os::detail::DecodedDexInstructions::decode(complete);
        check(decoded && decoded->boundaries().size() == 1 &&
              decoded->boundaries().front().byte_size == complete.size(),
              "complete fixed-width instruction has its exact bounded ART extent");
        for (std::size_t length = 0; length < complete.size(); ++length) {
            const auto partial = backend::common::os::detail::DecodedDexInstructions::decode(std::span(complete).first(length));
            check(!partial, "every truncated prefix is rejected before typed operand access");
        }
    }
    const auto invalid = backend::common::os::detail::DecodedDexInstructions::decode(bytes({0x003e}));
    check(!invalid && invalid.error().message().find("opcode") != std::string::npos,
          "ART's reserved-opcode verification flag rejects an invalid opcode");
}

void test_payload_bounds_and_ownership() {
    const std::vector<std::vector<std::uint16_t>> payloads{
        {0x0100, 1, 0, 0, 2, 0},
        {0x0200, 1, 7, 0, 2, 0},
        {0x0300, 1, 3, 0, 0x2211, 0x0033},
    };
    for (const auto& words : payloads) {
        const auto complete = bytes(words);
        const auto decoded = backend::common::os::detail::DecodedDexInstructions::decode(complete);
        check(decoded && decoded->boundaries().size() == 1 &&
              decoded->boundaries().front().is_payload &&
              decoded->boundaries().front().byte_size == complete.size() &&
              decoded->instruction_at(0) == nullptr,
              "bounded ART payload is recorded as data and cannot become an executable instruction");
        for (std::size_t length = 0; length < complete.size(); ++length) {
            check(!backend::common::os::detail::DecodedDexInstructions::decode(std::span(complete).first(length)),
                  "truncated payload header and content fail without unbounded ART size access");
        }
    }
    const auto huge = backend::common::os::detail::DecodedDexInstructions::decode(bytes({0x0300, 0xffff, 0xffff, 0xffff}));
    check(!huge && huge.error().message().find("truncated array-data") != std::string::npos,
          "64-bit payload arithmetic rejects length multiplication overflow attempts");
    const auto unknown = backend::common::os::detail::DecodedDexInstructions::decode(bytes({0x0400}));
    check(!unknown && unknown.error().message().find("signature") != std::string::npos,
          "unknown NOP-encoded payload signatures do not become silent no-ops");
    const auto unaligned = backend::common::os::detail::DecodedDexInstructions::decode(bytes({0, 0x0200, 0}));
    check(!unaligned && unaligned.error().message().find("unaligned") != std::string::npos,
          "payloads require their DEX four-byte alignment");
    auto source = bytes({0x0113, 0xffff, 0x000e});
    auto decoded = backend::common::os::detail::DecodedDexInstructions::decode(source);
    check(decoded && decoded->instruction_at(1) == nullptr && decoded->instruction_at(2) == nullptr &&
          decoded->instruction_at(source.size()) == nullptr,
          "unaligned, operand, and one-past-end offsets never expose ART instruction pointers");
    source.assign(source.size(), 0);
    auto moved = std::move(*decoded);
    check(moved.instruction_at(0)->VRegB_21s() == -1 &&
          moved.instruction_at(4)->Opcode() == ArtInstruction::RETURN_VOID,
          "owned aligned instructions survive source mutation and moving the owner");
    const std::vector<std::uint8_t> too_large(backend::common::os::detail::kMaxDexInstructionBytes + 2);
    check(!backend::common::os::detail::DecodedDexInstructions::decode(too_large),
          "method byte budget is enforced before allocating decoded instruction storage");
}

}  // namespace

int main() {
    try {
        test_noexcept_error_boundary();
        test_typed_operands();
        test_branches_and_invokes();
        test_bounded_formats();
        test_payload_bounds_and_ownership();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "decoder test setup failed: %s\n", error.what());
        return 1;
    }
    std::printf("dex_instruction_decoder_test: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
