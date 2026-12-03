#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <vector>

namespace llvm {
class DataLayout;
class FunctionType;
class LLVMContext;
class Type;
}

namespace backend::common::os::detail {

inline constexpr std::uint32_t codec_abi_version = 1;
inline constexpr std::uint32_t no_codec_type = UINT32_MAX;

// Compiler metadata only. These values never become SDK categorical values or
// an opcode stream in the replacement process.
enum class CodecTypeKind {
    void_type, boolean, byte, character, integer, long_integer, floating,
    double_precision, string, binder, file_descriptor, parcel_file_descriptor, record, union_type,
    optional, dynamic_array, fixed_array, enumeration, opaque,
};

enum class CodecRecordFraming { none, sized_parcelable, union_tag };
enum class CodecOperationRole {
    read_value, write_value, read_request, write_request, read_reply, write_reply,
};
enum class CodecFieldRole { value, return_value, output_array_length };
enum class CodecDefaultKind { implicit, integer, floating, string, null_value, unsupported };
enum class CodecSequenceEncoding { none, array, string_list, typed_list, value_list };

struct CodecFieldBinding {
    std::string_view name;
    std::string_view java_descriptor;
    std::uint32_t type = no_codec_type;
    std::uint32_t member_index = 0;
    std::uint32_t ordinal = 0;
    std::size_t offset = 0;
    CodecFieldRole role = CodecFieldRole::value;
    std::uint32_t source_type = no_codec_type;
    CodecDefaultKind default_kind = CodecDefaultKind::implicit;
    std::uint64_t default_bits = 0;
    std::string_view default_text{};
};

struct CodecRecordEntryBinding {
    std::string_view name;
    std::string_view descriptor;
};

struct CodecTypeBinding {
    std::string_view canonical_name;
    std::string_view java_descriptor;
    CodecTypeKind kind = CodecTypeKind::void_type;
    std::uint32_t element_type = no_codec_type;
    std::uint32_t element_count = 0;
    bool nullable = false;
    CodecRecordFraming framing = CodecRecordFraming::none;
    std::span<const CodecFieldBinding> fields;
    std::size_t size = 0;
    std::size_t alignment = 1;
    CodecSequenceEncoding sequence_encoding = CodecSequenceEncoding::none;
    // Pinned entry identities for externally projected records. Versioned
    // binders check these against the actual DEX method before proving it.
    CodecRecordEntryBinding reader{};
    CodecRecordEntryBinding writer{};
};

struct CodecOperationBinding {
    std::string_view symbol;
    std::string_view declaration;
    std::string_view method;
    std::string_view java_descriptor;
    CodecOperationRole role = CodecOperationRole::read_value;
    std::uint32_t type = no_codec_type;
    // The source ID excludes FIRST_CALL_TRANSACTION; runtime transaction codes
    // must be discovered separately from the actual device implementation.
    std::uint32_t source_method_id = 0;
    bool oneway = false;
    bool status_header = false;
    bool return_value_flag = false;
    std::string_view binder_descriptor{};
};

struct CodecSchemaBinding {
    std::uint32_t abi_version = codec_abi_version;
    std::string_view schema_id;
    std::string_view platform;
    std::string_view source_revision;
    std::span<const CodecTypeBinding> types;
    std::span<const CodecOperationBinding> operations;
};

struct CodecLayoutError {
    std::uint32_t type = no_codec_type;
    std::string_view message;
};

struct CodecLlvmBindings {
    const CodecSchemaBinding* schema = nullptr;
    std::vector<llvm::Type*> types;
    std::vector<llvm::FunctionType*> operations;
};

// Constructs actual LLVM types and checks every generated C size, alignment,
// and field offset against the selected target. A host ABI is never silently
// accepted for a different target. The generated schema must outlive the result.
[[nodiscard]] std::expected<CodecLlvmBindings, CodecLayoutError>
build_codec_llvm_bindings(const CodecSchemaBinding& schema,
                         llvm::LLVMContext& context,
                         const llvm::DataLayout& layout) noexcept;

} // namespace backend::common::os::detail
