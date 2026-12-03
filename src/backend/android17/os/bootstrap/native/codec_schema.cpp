#include "backend/android17/os/bootstrap/native/codec_schema.hpp"

#include <llvm/IR/DataLayout.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/LLVMContext.h>

#include <algorithm>
#include <utility>

namespace backend::android17::os::detail {
namespace {

class Builder final {
public:
    Builder(const CodecSchemaBinding& schema, llvm::LLVMContext& context,
            const llvm::DataLayout& layout) noexcept
        : schema_(schema), context_(context), layout_(layout), states_(schema.types.size()) {
        result_.schema = &schema;
        result_.types.resize(schema.types.size());
    }

    [[nodiscard]] std::expected<CodecLlvmBindings, CodecLayoutError> build() noexcept {
        if (schema_.abi_version != codec_abi_version || schema_.schema_id.size() != 64) {
            return std::unexpected(CodecLayoutError{no_codec_type, "Unsupported schema ABI or identity"});
        }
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
    return Builder{schema, context, layout}.build();
}

} // namespace backend::android17::os::detail
