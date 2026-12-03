#include "backend/android17/os/bootstrap/native/codec_schema.hpp"

#include <llvm/IR/DataLayout.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/LLVMContext.h>

#include <algorithm>
#include <bit>
#include <limits>
#include <map>
#include <unordered_set>
#include <utility>

namespace backend::android17::os::detail {
namespace {

constexpr std::size_t max_schema_types = 8192;
constexpr std::size_t max_schema_operations = 4096;
constexpr std::size_t max_record_fields = 4096;
constexpr std::size_t max_schema_fields = 65536;
constexpr std::uint32_t max_value_depth = 128;
constexpr auto max_wire_count = static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max());
constexpr auto max_value_size = static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max());

[[nodiscard]] std::unexpected<CodecLayoutError> invalid(std::uint32_t type,
                                                       std::string_view reason) noexcept {
    return std::unexpected(CodecLayoutError{type, reason});
}

[[nodiscard]] bool integral(CodecTypeKind kind) noexcept {
    return kind == CodecTypeKind::boolean || kind == CodecTypeKind::byte ||
        kind == CodecTypeKind::character || kind == CodecTypeKind::integer ||
        kind == CodecTypeKind::long_integer || kind == CodecTypeKind::file_descriptor ||
        kind == CodecTypeKind::parcel_file_descriptor;
}

[[nodiscard]] bool reference(CodecTypeKind kind) noexcept {
    return kind == CodecTypeKind::string || kind == CodecTypeKind::binder ||
        kind == CodecTypeKind::opaque || kind == CodecTypeKind::optional ||
        kind == CodecTypeKind::dynamic_array || kind == CodecTypeKind::file_descriptor ||
        kind == CodecTypeKind::parcel_file_descriptor;
}

[[nodiscard]] bool typed_element(const CodecSchemaBinding& schema, std::uint32_t type) noexcept {
    // Optional aliases do not contribute to the C value layout, but a typed
    // list still needs a finite reference to a Parcelable semantic type.
    for (std::size_t depth = 0; depth < schema.types.size(); ++depth) {
        if (type >= schema.types.size()) return false;
        const auto& value = schema.types[type];
        if (value.kind != CodecTypeKind::optional)
            return value.kind == CodecTypeKind::record || value.kind == CodecTypeKind::union_type ||
                value.kind == CodecTypeKind::opaque;
        type = value.element_type;
    }
    return false;
}

[[nodiscard]] std::expected<void, CodecLayoutError> validate_default(
    const CodecSchemaBinding& schema, std::uint32_t owner, const CodecFieldBinding& field) noexcept {
    auto kind = schema.types[field.type].kind;
    if (kind == CodecTypeKind::enumeration) kind = schema.types[schema.types[field.type].element_type].kind;
    switch (field.default_kind) {
    case CodecDefaultKind::implicit:
    case CodecDefaultKind::unsupported:
        // Unsupported source defaults are valid metadata. Only selecting a
        // codec that needs one is a compiler capability error.
        return {};
    case CodecDefaultKind::integer:
        if (!integral(kind)) return invalid(owner, "Integer default has a nonintegral native type");
        if (kind == CodecTypeKind::boolean && field.default_bits > 1)
            return invalid(owner, "Boolean default is not zero or one");
        if (kind == CodecTypeKind::character && field.default_bits > std::numeric_limits<std::uint16_t>::max())
            return invalid(owner, "Character default exceeds its native width");
        return {};
    case CodecDefaultKind::floating:
        if (kind != CodecTypeKind::floating && kind != CodecTypeKind::double_precision)
            return invalid(owner, "Floating default has a nonfloating native type");
        if (kind == CodecTypeKind::floating && field.default_bits > std::numeric_limits<std::uint32_t>::max())
            return invalid(owner, "Binary32 default exceeds its native width");
        return {};
    case CodecDefaultKind::string:
        if (kind != CodecTypeKind::string) return invalid(owner, "String default has a nonstring native type");
        return {};
    case CodecDefaultKind::null_value:
        if (!reference(kind)) return invalid(owner, "Null default has no nullable native representation");
        return {};
    }
    return invalid(owner, "Unknown field default kind");
}

[[nodiscard]] std::expected<void, CodecLayoutError> validate_metadata(const CodecSchemaBinding& schema) noexcept {
    if (schema.abi_version != codec_abi_version || schema.schema_id.size() != 64 ||
        !std::ranges::all_of(schema.schema_id, [](char value) noexcept {
            return (value >= '0' && value <= '9') || (value >= 'a' && value <= 'f');
        })) return invalid(no_codec_type, "Unsupported schema ABI or lowercase SHA-256 identity");
    if (schema.types.empty() || schema.types.size() > max_schema_types ||
        schema.operations.size() > max_schema_operations)
        return invalid(no_codec_type, "Generated schema exceeds its type or operation limit");
    std::size_t field_count = 0;
    for (std::uint32_t index = 0; index < schema.types.size(); ++index) {
        const auto& type = schema.types[index];
        if (type.kind < CodecTypeKind::void_type || type.kind > CodecTypeKind::opaque ||
            type.framing < CodecRecordFraming::none || type.framing > CodecRecordFraming::union_tag ||
            type.sequence_encoding < CodecSequenceEncoding::none || type.sequence_encoding > CodecSequenceEncoding::value_list)
            return invalid(index, "Unknown type, framing, or sequence kind");
        if (type.fields.size() > max_record_fields || type.fields.size() > max_schema_fields - field_count)
            return invalid(index, "Generated schema exceeds its field limit");
        field_count += type.fields.size();
        if (type.kind == CodecTypeKind::void_type) {
            if (type.size != 0 || type.alignment != 1 || type.nullable)
                return invalid(index, "Void type has a native value layout");
        } else if (type.size == 0 || type.size > max_value_size || !std::has_single_bit(type.alignment) ||
                   type.alignment > type.size || type.alignment > max_wire_count) {
            return invalid(index, "Native size or alignment is not representable");
        }
        const bool fields = type.kind == CodecTypeKind::record || type.kind == CodecTypeKind::union_type;
        if (!fields && !type.fields.empty()) return invalid(index, "Nonrecord type has C members");
        if (type.kind == CodecTypeKind::union_type) {
            if (type.framing != CodecRecordFraming::union_tag || type.fields.empty())
                return invalid(index, "Union requires tag framing and at least one alternative");
        } else if (type.kind == CodecTypeKind::record) {
            if (type.framing == CodecRecordFraming::union_tag)
                return invalid(index, "Record cannot use union tag framing");
        } else if (type.framing != CodecRecordFraming::none) {
            return invalid(index, "Nonrecord type has record framing");
        }
        if (type.nullable && !reference(type.kind))
            return invalid(index, "Nullable value requires a native reference representation");
        if (type.kind == CodecTypeKind::optional && !type.nullable)
            return invalid(index, "Optional pointer must preserve nullable semantics");
        const bool element = type.kind == CodecTypeKind::optional || type.kind == CodecTypeKind::dynamic_array ||
            type.kind == CodecTypeKind::fixed_array || type.kind == CodecTypeKind::enumeration;
        if (element) {
            if (type.element_type >= schema.types.size() || schema.types[type.element_type].kind == CodecTypeKind::void_type)
                return invalid(index, "Element reference is absent, out of range, or void");
        } else if (type.element_type != no_codec_type) {
            return invalid(index, "Scalar or record unexpectedly references an element type");
        }
        if (type.kind == CodecTypeKind::enumeration) {
            const auto backing = schema.types[type.element_type].kind;
            if (backing != CodecTypeKind::byte && backing != CodecTypeKind::integer && backing != CodecTypeKind::long_integer)
                return invalid(index, "Enum backing is not an AIDL signed integer type");
        }
        if (type.kind == CodecTypeKind::fixed_array) {
            const auto size = schema.types[type.element_type].size;
            if (type.element_count == 0 || type.element_count > max_wire_count ||
                size == 0 || size > max_wire_count || size > max_value_size / type.element_count ||
                type.size != size * type.element_count)
                return invalid(index, "Fixed array extent or byte size is not representable");
            if (type.sequence_encoding != CodecSequenceEncoding::none && type.sequence_encoding != CodecSequenceEncoding::array)
                return invalid(index, "Fixed array cannot use a List wire encoding");
        } else if (type.element_count != 0) {
            return invalid(index, "Nonfixed type has a fixed element extent");
        }
        if (type.kind == CodecTypeKind::dynamic_array) {
            if (schema.types[type.element_type].size > max_wire_count)
                return invalid(index, "Sequence element size exceeds the signed native count ABI");
            if (type.sequence_encoding == CodecSequenceEncoding::none)
                return invalid(index, "Dynamic sequence requires an explicit wire encoding");
            if (type.sequence_encoding == CodecSequenceEncoding::string_list &&
                schema.types[type.element_type].kind != CodecTypeKind::string)
                return invalid(index, "String List has a nonstring element");
            if (type.sequence_encoding == CodecSequenceEncoding::typed_list && !typed_element(schema, type.element_type))
                return invalid(index, "Typed List has a nonparcelable element");
        } else if (type.kind != CodecTypeKind::fixed_array && type.sequence_encoding != CodecSequenceEncoding::none) {
            return invalid(index, "Nonsequence type has a sequence wire encoding");
        }
    }
    for (std::uint32_t index = 0; index < schema.types.size(); ++index) {
        const auto& type = schema.types[index];
        std::unordered_set<std::uint32_t> tags;
        std::size_t member_end = 0;
        for (std::size_t member = 0; member < type.fields.size(); ++member) {
            const auto& field = type.fields[member];
            if (field.type >= schema.types.size() || schema.types[field.type].kind == CodecTypeKind::void_type ||
                field.name.empty() || field.role < CodecFieldRole::value || field.role > CodecFieldRole::output_array_length)
                return invalid(index, "Invalid generated field identity, type, or role");
            const auto& value = schema.types[field.type];
            if (field.offset > type.size || value.size > type.size - field.offset)
                return invalid(index, "Member extends outside its containing C layout");
            if (type.kind == CodecTypeKind::record) {
                if (field.offset < member_end || field.offset % value.alignment != 0)
                    return invalid(index, "Record members overlap or violate their native alignment");
                member_end = field.offset + value.size;
            }
            if (field.member_index != (type.kind == CodecTypeKind::union_type ? 1 : member))
                return invalid(index, "Generated member index does not match the C record");
            if (type.kind == CodecTypeKind::union_type &&
                (field.ordinal > max_wire_count || !tags.insert(field.ordinal).second || field.role != CodecFieldRole::value))
                return invalid(index, "Union tags must be unique nonnegative int32 values");
            if (field.source_type != no_codec_type &&
                (field.source_type >= schema.types.size() || schema.types[field.source_type].kind == CodecTypeKind::void_type))
                return invalid(index, "Field source type is out of range or void");
            if (field.role == CodecFieldRole::output_array_length) {
                if (value.kind != CodecTypeKind::integer || field.source_type == no_codec_type ||
                    (schema.types[field.source_type].kind != CodecTypeKind::dynamic_array &&
                     schema.types[field.source_type].kind != CodecTypeKind::fixed_array))
                    return invalid(index, "Output array length is not tied to an array source");
            } else if (field.role == CodecFieldRole::return_value && field.source_type != field.type) {
                return invalid(index, "Return value source differs from its native type");
            }
            auto default_value = validate_default(schema, index, field);
            if (!default_value) return default_value;
        }
    }
    struct Method {
        const CodecOperationBinding* first;
        std::uint32_t request = no_codec_type;
        std::uint32_t reply = no_codec_type;
    };
    std::map<std::pair<std::string_view, std::string_view>, Method> methods;
    for (const auto& operation : schema.operations) {
        if (operation.role < CodecOperationRole::read_value || operation.role > CodecOperationRole::write_reply ||
            operation.type >= schema.types.size() || schema.types[operation.type].kind == CodecTypeKind::void_type ||
            operation.symbol.empty() || operation.declaration.empty())
            return invalid(operation.type, "Invalid operation role, native type, or identity");
        const bool value = operation.role == CodecOperationRole::read_value || operation.role == CodecOperationRole::write_value;
        const bool reply = operation.role == CodecOperationRole::read_reply || operation.role == CodecOperationRole::write_reply;
        if (operation.status_header != reply || operation.return_value_flag != reply || (operation.oneway && (reply || value)))
            return invalid(operation.type, "Operation reply, status, return-value, or oneway flags disagree");
        if (value) {
            if (!operation.method.empty() || !operation.binder_descriptor.empty())
                return invalid(operation.type, "Standalone value operation carries Binder method metadata");
        } else {
            if (operation.method.empty() || operation.binder_descriptor.empty() ||
                schema.types[operation.type].kind != CodecTypeKind::record ||
                schema.types[operation.type].framing != CodecRecordFraming::none)
                return invalid(operation.type, "Binder method requires an unframed payload record and identity");
            for (const auto& field : schema.types[operation.type].fields) {
                if ((reply && field.role == CodecFieldRole::output_array_length) ||
                    (!reply && field.role == CodecFieldRole::return_value) ||
                    (operation.oneway && field.role == CodecFieldRole::output_array_length))
                    return invalid(operation.type, "Field role is incompatible with its request or reply operation");
            }
            const auto [found, inserted] = methods.try_emplace(
                std::pair{operation.declaration, operation.method}, Method{&operation});
            const auto& first = *found->second.first;
            if (!inserted && (first.oneway != operation.oneway || first.source_method_id != operation.source_method_id ||
                first.binder_descriptor != operation.binder_descriptor || first.java_descriptor != operation.java_descriptor))
                return invalid(operation.type, "Operations for one Binder method disagree about its source semantics");
            auto& record = reply ? found->second.reply : found->second.request;
            if (record != no_codec_type && record != operation.type)
                return invalid(operation.type, "Read and write operations disagree about their payload record");
            record = operation.type;
        }
    }
    return {};
}

class ValueGraph final {
public:
    explicit ValueGraph(const CodecSchemaBinding& schema) noexcept
        : schema_(schema), states_(schema.types.size()), heights_(schema.types.size()) {}

    [[nodiscard]] std::expected<void, CodecLayoutError> validate() noexcept {
        for (std::uint32_t type = 0; type < schema_.types.size(); ++type) {
            const auto result = visit(type, 0);
            if (!result) return std::unexpected(result.error());
        }
        return {};
    }

private:
    [[nodiscard]] std::expected<std::uint32_t, CodecLayoutError> visit(std::uint32_t type,
                                                                    std::uint32_t depth) noexcept {
        if (states_[type] == 2) return heights_[type];
        if (states_[type] == 1) return invalid(type, "Recursive C value has no finite layout");
        if (depth >= max_value_depth) return invalid(type, "Generated C value graph exceeds its recursion limit");
        states_[type] = 1;
        const auto& value = schema_.types[type];
        std::uint32_t height = 1;
        const auto child = [&](std::uint32_t element) noexcept -> std::expected<void, CodecLayoutError> {
            const auto result = visit(element, depth + 1);
            if (!result) return std::unexpected(result.error());
            height = std::max(height, *result + 1);
            if (height > max_value_depth) return invalid(type, "Generated C value graph exceeds its recursion limit");
            return {};
        };
        if (value.kind == CodecTypeKind::enumeration || value.kind == CodecTypeKind::fixed_array) {
            const auto result = child(value.element_type);
            if (!result) return std::unexpected(result.error());
        }
        for (const auto& field : value.fields) {
            const auto result = child(field.type);
            if (!result) return std::unexpected(result.error());
        }
        // Optional values and dynamic sequences contain pointers in their C
        // representation. Their semantic element may legally point back to a
        // record under construction; it is not a recursive by-value edge.
        states_[type] = 2;
        heights_[type] = height;
        return height;
    }

    const CodecSchemaBinding& schema_;
    std::vector<std::uint8_t> states_;
    std::vector<std::uint32_t> heights_;
};

class Builder final {
public:
    Builder(const CodecSchemaBinding& schema, llvm::LLVMContext& context,
            const llvm::DataLayout& layout) noexcept
        : schema_(schema), context_(context), layout_(layout), states_(schema.types.size()) {
        result_.schema = &schema;
        result_.types.resize(schema.types.size());
    }

    [[nodiscard]] std::expected<CodecLlvmBindings, CodecLayoutError> build() noexcept {
        for (std::uint32_t index = 0; index < schema_.types.size(); ++index) {
            const auto type = build_type(index);
            if (!type) return std::unexpected(type.error());
        }
        for (const auto& operation : schema_.operations) {
            if (operation.type >= result_.types.size() ||
                result_.types[operation.type]->isVoidTy() || operation.symbol.empty()) {
                return std::unexpected(CodecLayoutError{operation.type, "Invalid operation type or symbol"});
            }
            auto* pointer = llvm::PointerType::getUnqual(context_);
            result_.operations.push_back(llvm::FunctionType::get(
                llvm::Type::getInt32Ty(context_), {pointer, pointer}, false));
        }
        return std::move(result_);
    }

private:
    [[nodiscard]] std::expected<llvm::Type*, CodecLayoutError> build_type(std::uint32_t index) noexcept {
        if (index >= schema_.types.size()) {
            return std::unexpected(CodecLayoutError{index, "Type index is outside the generated schema"});
        }
        if (states_[index] == 2) return result_.types[index];
        if (states_[index] == 1) {
            return std::unexpected(CodecLayoutError{index, "Recursive C value has no finite layout"});
        }
        states_[index] = 1;
        const auto& spec = schema_.types[index];
        llvm::Type* type = nullptr;
        switch (spec.kind) {
        case CodecTypeKind::void_type: type = llvm::Type::getVoidTy(context_); break;
        case CodecTypeKind::boolean:
        case CodecTypeKind::byte: type = llvm::Type::getInt8Ty(context_); break;
        case CodecTypeKind::character: type = llvm::Type::getInt16Ty(context_); break;
        case CodecTypeKind::integer:
        case CodecTypeKind::file_descriptor:
        case CodecTypeKind::parcel_file_descriptor: type = llvm::Type::getInt32Ty(context_); break;
        case CodecTypeKind::long_integer: type = llvm::Type::getInt64Ty(context_); break;
        case CodecTypeKind::floating: type = llvm::Type::getFloatTy(context_); break;
        case CodecTypeKind::double_precision: type = llvm::Type::getDoubleTy(context_); break;
        case CodecTypeKind::binder:
        case CodecTypeKind::opaque:
        case CodecTypeKind::optional:
            type = llvm::PointerType::getUnqual(context_);
            break;
        case CodecTypeKind::string:
        case CodecTypeKind::dynamic_array:
            type = llvm::StructType::get(context_, {
                llvm::PointerType::getUnqual(context_), llvm::Type::getInt32Ty(context_)});
            break;
        case CodecTypeKind::enumeration: {
            const auto element = build_type(spec.element_type);
            if (!element) return std::unexpected(element.error());
            if (!(*element)->isIntegerTy()) {
                return std::unexpected(CodecLayoutError{index, "Enum backing type is not integral"});
            }
            type = *element;
            break;
        }
        case CodecTypeKind::fixed_array: {
            const auto element = build_type(spec.element_type);
            if (!element) return std::unexpected(element.error());
            if ((*element)->isVoidTy() || spec.element_count == 0) {
                return std::unexpected(CodecLayoutError{index, "Fixed array has no valid element extent"});
            }
            type = llvm::StructType::get(context_, llvm::ArrayRef<llvm::Type*>{
                llvm::ArrayType::get(*element, spec.element_count)});
            break;
        }
        case CodecTypeKind::record: {
            std::vector<llvm::Type*> fields;
            for (const auto& field : spec.fields) {
                const auto member = build_type(field.type);
                if (!member) return std::unexpected(member.error());
                if ((*member)->isVoidTy() || field.member_index != fields.size()) {
                    return std::unexpected(CodecLayoutError{index, "Invalid generated record member"});
                }
                fields.push_back(*member);
            }
            // C has no standard empty struct. A reserved byte represents an
            // empty semantic record without adding any Parcel field.
            if (fields.empty()) fields.push_back(llvm::Type::getInt8Ty(context_));
            type = llvm::StructType::get(context_, fields);
            break;
        }
        case CodecTypeKind::union_type: {
            llvm::Type* aligned = nullptr;
            std::uint64_t storage_size = 0;
            for (const auto& field : spec.fields) {
                const auto member = build_type(field.type);
                if (!member) return std::unexpected(member.error());
                if ((*member)->isVoidTy() || field.member_index != 1) {
                    return std::unexpected(CodecLayoutError{index, "Invalid generated union member"});
                }
                storage_size = std::max(storage_size, layout_.getTypeAllocSize(*member).getFixedValue());
                if (!aligned || layout_.getABITypeAlign(*member) > layout_.getABITypeAlign(aligned)) {
                    aligned = *member;
                }
            }
            if (!aligned) return std::unexpected(CodecLayoutError{index, "Empty union has no layout"});
            const auto aligned_size = layout_.getTypeAllocSize(aligned).getFixedValue();
            llvm::Type* storage = aligned;
            if (storage_size > aligned_size) {
                storage = llvm::StructType::get(context_, {aligned,
                    llvm::ArrayType::get(llvm::Type::getInt8Ty(context_), storage_size - aligned_size)});
            }
            type = llvm::StructType::get(context_, {llvm::Type::getInt32Ty(context_), storage});
            break;
        }
        }
        if (!type) return std::unexpected(CodecLayoutError{index, "Unknown generated type kind"});
        if (!type->isVoidTy()) {
            if (!type->isSized() || layout_.getTypeAllocSize(type).getFixedValue() != spec.size ||
                layout_.getABITypeAlign(type).value() != spec.alignment) {
                return std::unexpected(CodecLayoutError{index, "Target LLVM layout differs from the compiled C ABI"});
            }
            if (spec.kind == CodecTypeKind::record || spec.kind == CodecTypeKind::union_type) {
                const auto* offsets = layout_.getStructLayout(llvm::cast<llvm::StructType>(type));
                for (const auto& field : spec.fields) {
                    if (offsets->getElementOffset(field.member_index) != field.offset) {
                        return std::unexpected(CodecLayoutError{index, "Target LLVM member offset differs from C offsetof"});
                    }
                }
            }
        }
        result_.types[index] = type;
        states_[index] = 2;
        return type;
    }

    const CodecSchemaBinding& schema_;
    llvm::LLVMContext& context_;
    const llvm::DataLayout& layout_;
    CodecLlvmBindings result_;
    std::vector<std::uint8_t> states_;
};

} // namespace

std::expected<CodecLlvmBindings, CodecLayoutError> build_codec_llvm_bindings(
    const CodecSchemaBinding& schema, llvm::LLVMContext& context,
    const llvm::DataLayout& layout) noexcept {
    const auto metadata = validate_metadata(schema);
    if (!metadata) return std::unexpected(metadata.error());
    const auto graph = ValueGraph{schema}.validate();
    if (!graph) return std::unexpected(graph.error());
    return Builder{schema, context, layout}.build();
}

} // namespace backend::android17::os::detail
