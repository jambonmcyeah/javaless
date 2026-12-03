#pragma once

#include <backend/contracts/value_types.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace backend::contracts::os::CodecModule {

// Serialized compiler output, not a native object layout. Only values and the
// complete ELF image cross exec; no bootstrap address survives in this record.
struct Artifact final {
    static constexpr std::size_t max_image_bytes = 2 * 1024 * 1024;
    static constexpr std::size_t max_encoded_bytes = 4 * 1024 * 1024;
    static constexpr std::size_t max_operations = 1024;

    class [[clang::trivial_abi]] Code final {
    public:
        [[nodiscard]] static constexpr Code invalid_artifact() noexcept { return Code(Value::invalid_artifact); }
        [[nodiscard]] static constexpr Code invalid_abi() noexcept { return Code(Value::invalid_abi); }
        [[clang::always_inline]] friend constexpr bool operator==(Code, Code) noexcept = default;
    private:
        enum class Value { invalid_artifact, invalid_abi };
        explicit constexpr Code(Value value) noexcept : value_(value) {}
        Value value_;
    };

    // Diagnostics produced by the encoder/decoder/validator refer to static
    // strings. Reporting malformed input never allocates another message.
    struct Error final {
        Code code;
        std::string_view operation;
        std::string_view message;
    };

    std::uint32_t abi_version = 1;
    std::uint16_t elf_machine = 0;
    std::string schema_id;
    std::string module_name;
    std::vector<std::string> operations;
    std::vector<std::uint8_t> image;
};

static_assert(ClosedCode<Artifact::Code>);

} // namespace backend::contracts::os::CodecModule
