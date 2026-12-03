#include "backend/android17/os/bootstrap/native/codec_compiler.hpp"

#include "backend/android17/os/bootstrap/native/native_elf_linker.hpp"
#include "backend/android17/os/parcel/codec_symbols.hpp"

#include <llvm/ADT/SmallVector.h>
#include <llvm/Config/llvm-config.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DataLayout.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/LegacyPassManager.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Verifier.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Target/TargetMachine.h>

#include <algorithm>
#include <array>
#include <elf.h>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

namespace backend::android17::os::detail {
namespace {

using Lowered = std::expected<void, CodecCompileError>;

// Android 17 Parcel.writeValue tags, from the pinned protocol/source/Parcel.java.
// A boxed primitive list uses these before each value; it is not an int[] wire.
constexpr std::int32_t value_tag_integer = 1;
constexpr std::int32_t value_tag_long = 6;
constexpr std::int32_t value_tag_float = 7;
constexpr std::int32_t value_tag_double = 8;
constexpr std::int32_t value_tag_boolean = 9;
constexpr std::int32_t value_tag_byte = 20;
constexpr std::int32_t value_tag_character = 29;

[[nodiscard]] std::unexpected<CodecCompileError> error(
    CodecCompileErrorCode code, std::string operation, std::uint32_t type,
    std::string message) noexcept {
    return std::unexpected(CodecCompileError{code, std::move(operation), type, std::move(message)});
}

[[nodiscard]] bool reading(CodecOperationRole role) noexcept {
    return role == CodecOperationRole::read_value || role == CodecOperationRole::read_request ||
        role == CodecOperationRole::read_reply;
}

[[nodiscard]] bool target_ready() noexcept {
    static std::once_flag once;
    static bool ready = false;
    std::call_once(once, []() noexcept {
        ready = !llvm::InitializeNativeTarget() && !llvm::InitializeNativeTargetAsmPrinter();
    });
    return ready;
}

class Lowering final {
public:
    Lowering(llvm::Module& module, const CodecLlvmBindings& binding,
             std::span<const CodecRecordPlan> records) noexcept
        : module_(module), context_(module.getContext()), builder_(context_), bindings_(binding),
          schema_(*binding.schema), records_(records), functions_(schema_.types.size()),
          i8_(llvm::Type::getInt8Ty(context_)), i16_(llvm::Type::getInt16Ty(context_)),
          i32_(llvm::Type::getInt32Ty(context_)), i64_(llvm::Type::getInt64Ty(context_)),
          pointer_(llvm::PointerType::getUnqual(context_)) {}

    [[nodiscard]] Lowered build(std::span<const std::size_t> operations) noexcept {
        auto plans = validate_plans();
        if (!plans) return plans;
        for (const auto index : operations) {
            const auto& operation = schema_.operations[index];
            if (operation.oneway && (operation.role == CodecOperationRole::read_reply ||
                                    operation.role == CodecOperationRole::write_reply))
                return invalid(operation.type, "A oneway method cannot have a reply codec");
            auto* function = llvm::Function::Create(bindings_.operations[index],
                llvm::GlobalValue::ExternalLinkage, text(operation.symbol), module_);
            start(function);
            if (operation.status_header) {
                check(bridge(reading(operation.role) ? "read_status" : "write_status", {call_}));
            }
            call_type(operation.type, reading(operation.role), data_);
            builder_.CreateRet(number(JAVALESS_CODEC_OK));
        }
        // A recursive optional record queues each helper once. Recursion at
        // runtime is bounded by the C bridge's per-call depth/step limits.
        for (std::size_t i = 0; i < pending_.size(); ++i) {
            const auto [type, read] = pending_[i];
            auto result = body(type, read);
            if (!result) return result;
        }
        identity();
        return {};
    }

private:
    [[nodiscard]] static llvm::StringRef text(std::string_view value) noexcept {
        return {value.data(), value.size()};
    }

    [[nodiscard]] std::unexpected<CodecCompileError> invalid(std::uint32_t type, std::string message) const noexcept {
        return error(CodecCompileErrorCode::invalid_schema(), "native codec", type, std::move(message));
    }
    [[nodiscard]] std::unexpected<CodecCompileError> unsupported(std::uint32_t type, std::string message) const noexcept {
        return error(CodecCompileErrorCode::unavailable_codec(),
            std::string{schema_.types[type].canonical_name}, type, std::move(message));
    }

    [[nodiscard]] llvm::ConstantInt* number(std::int32_t value) noexcept {
        return llvm::ConstantInt::getSigned(i32_, value);
    }
    [[nodiscard]] llvm::ConstantInt* wide(std::uint64_t value) noexcept {
        return llvm::ConstantInt::get(i64_, value);
    }

    void start(llvm::Function* function) noexcept {
        function_ = function;
        function_->setCallingConv(llvm::CallingConv::C);
        function_->addFnAttr(llvm::Attribute::NoUnwind);
        builder_.SetInsertPoint(llvm::BasicBlock::Create(context_, "entry", function_));
        call_ = function_->getArg(0);
        data_ = function_->getArg(1);
        check(bridge("status", {call_}));
        require(builder_.CreateICmpNE(data_, llvm::ConstantPointerNull::get(pointer_)), JAVALESS_CODEC_INVALID_ARGUMENT);
    }

    [[nodiscard]] llvm::AllocaInst* slot(llvm::Type* type) noexcept {
        llvm::IRBuilder<> entry(&function_->getEntryBlock(), function_->getEntryBlock().getFirstInsertionPt());
        return entry.CreateAlloca(type);
    }

    [[nodiscard]] llvm::Value* address(llvm::Value* base, std::size_t offset) noexcept {
        return builder_.CreateInBoundsGEP(i8_, base, wide(offset));
    }

    [[nodiscard]] llvm::Value* member(llvm::Value* base, const CodecFieldBinding& field) noexcept {
        return address(base, field.offset);
    }

    [[nodiscard]] llvm::CallInst* bridge(std::string_view suffix, llvm::ArrayRef<llvm::Value*> arguments,
                                        llvm::Type* result = nullptr) noexcept {
        std::vector<llvm::Type*> types;
        for (auto* argument : arguments) types.push_back(argument->getType());
        const std::string name = "javaless_codec_v1_" + std::string{suffix};
        auto callee = module_.getOrInsertFunction(name,
            llvm::FunctionType::get(result ? result : i32_, types, false));
        auto* call = builder_.CreateCall(callee, arguments);
        call->setCallingConv(llvm::CallingConv::C);
        call->setDoesNotThrow();
        return call;
    }

    void check(llvm::Value* status) noexcept {
        auto* failure = llvm::BasicBlock::Create(context_, "failed", function_);
        auto* next = llvm::BasicBlock::Create(context_, "ok", function_);
        builder_.CreateCondBr(builder_.CreateICmpEQ(status, number(JAVALESS_CODEC_OK)), next, failure);
        builder_.SetInsertPoint(failure);
        builder_.CreateRet(status);
        builder_.SetInsertPoint(next);
    }

    void require(llvm::Value* condition, std::int32_t code = JAVALESS_CODEC_INVALID_VALUE) noexcept {
        auto* failure = llvm::BasicBlock::Create(context_, "invalid", function_);
        auto* next = llvm::BasicBlock::Create(context_, "valid", function_);
        builder_.CreateCondBr(condition, next, failure);
        builder_.SetInsertPoint(failure);
        builder_.CreateRet(bridge("fail", {call_, number(code), number(0)}));
        builder_.SetInsertPoint(next);
    }

    void location(std::uint32_t value) noexcept {
        (void)bridge("location", {call_, number(static_cast<std::int32_t>(value))}, llvm::Type::getVoidTy(context_));
        check(bridge("step", {call_}));
    }

    [[nodiscard]] llvm::Value* position() noexcept {
        auto* out = slot(i32_);
        check(bridge("position", {call_, out}));
        return builder_.CreateLoad(i32_, out);
    }

    [[nodiscard]] llvm::Function* type_function(std::uint32_t type, bool read) noexcept {
        auto*& function = functions_[type][read ? 0 : 1];
        if (!function) {
            function = llvm::Function::Create(llvm::FunctionType::get(i32_, {pointer_, pointer_}, false),
                llvm::GlobalValue::InternalLinkage,
                std::string{read ? "read_type_" : "write_type_"} + std::to_string(type), module_);
            pending_.emplace_back(type, read);
        }
        return function;
    }

    void call_type(std::uint32_t type, bool read, llvm::Value* data) noexcept {
        check(builder_.CreateCall(type_function(type, read), {call_, data}));
    }

    [[nodiscard]] std::uint32_t underlying(std::uint32_t type) const noexcept {
        std::size_t remaining = schema_.types.size();
        while (schema_.types[type].kind == CodecTypeKind::enumeration && remaining--)
            type = schema_.types[type].element_type;
        return type;
    }

    [[nodiscard]] std::string_view scalar_name(std::uint32_t type) const noexcept {
        switch (schema_.types[underlying(type)].kind) {
        case CodecTypeKind::boolean: return "bool";
        case CodecTypeKind::byte: return "i8";
        case CodecTypeKind::character: return "u16";
        case CodecTypeKind::integer: return "i32";
        case CodecTypeKind::long_integer: return "i64";
        case CodecTypeKind::floating: return "f32";
        case CodecTypeKind::double_precision: return "f64";
        case CodecTypeKind::binder: return "binder";
        case CodecTypeKind::parcel_file_descriptor: return "parcel_fd";
        default: return {};
        }
    }

    void scalar(std::string_view suffix, llvm::Type* type, bool read, llvm::Value* data) noexcept {
        if (read) check(bridge("read_" + std::string{suffix}, {call_, data}));
        else {
            auto* value = builder_.CreateLoad(type, data);
            auto* call = bridge("write_" + std::string{suffix}, {call_, value});
            if (type == i8_) call->addParamAttr(1, suffix == "i8" ? llvm::Attribute::SExt : llvm::Attribute::ZExt);
            if (type == i16_) call->addParamAttr(1, llvm::Attribute::ZExt);
            check(call);
        }
    }

    [[nodiscard]] Lowered value(std::uint32_t type, bool read, llvm::Value* data) noexcept {
        const auto& spec = schema_.types[type];
        if (spec.kind == CodecTypeKind::record || spec.kind == CodecTypeKind::union_type) {
            if (read) {
                auto* presence = slot(i32_);
                scalar("i32", i32_, true, presence);
                require(builder_.CreateICmpNE(builder_.CreateLoad(i32_, presence), number(0)));
            } else check(bridge("write_i32", {call_, number(1)}));
        }
        call_type(type, read, data);
        return {};
    }

    [[nodiscard]] Lowered initialize(std::uint32_t type, llvm::Value* data,
                                     const CodecFieldBinding* field = nullptr) noexcept;
    [[nodiscard]] Lowered array(std::uint32_t type, bool read) noexcept;
    [[nodiscard]] Lowered list_value(std::uint32_t type, bool read, llvm::Value* data) noexcept;
    [[nodiscard]] Lowered record(std::uint32_t type, bool read) noexcept;
    [[nodiscard]] Lowered optional(std::uint32_t type, bool read) noexcept;
    [[nodiscard]] Lowered union_value(std::uint32_t type, bool read) noexcept;
    [[nodiscard]] Lowered bound_record(const CodecRecordPlan&, bool read) noexcept;
    [[nodiscard]] Lowered body(std::uint32_t type, bool read) noexcept;
    [[nodiscard]] Lowered validate_plans() const noexcept;
    void identity() noexcept;

    llvm::Module& module_;
    llvm::LLVMContext& context_;
    llvm::IRBuilder<> builder_;
    const CodecLlvmBindings& bindings_;
    const CodecSchemaBinding& schema_;
    std::span<const CodecRecordPlan> records_;
    std::vector<std::array<llvm::Function*, 2>> functions_;
    std::vector<std::pair<std::uint32_t, bool>> pending_;
    llvm::IntegerType* i8_;
    llvm::IntegerType* i16_;
    llvm::IntegerType* i32_;
    llvm::IntegerType* i64_;
    llvm::PointerType* pointer_;
    llvm::Function* function_ = nullptr;
    llvm::Value* call_ = nullptr;
    llvm::Value* data_ = nullptr;
};

Lowered Lowering::initialize(std::uint32_t type, llvm::Value* data,
                            const CodecFieldBinding* field) noexcept {
    const auto& spec = schema_.types[type];
    auto* native = bindings_.types[type];
    if (field && field->default_kind == CodecDefaultKind::unsupported)
        return unsupported(type, "The declared field default has no native initialization rule");
    if (field && (field->default_kind == CodecDefaultKind::integer ||
                  field->default_kind == CodecDefaultKind::floating)) {
        llvm::Constant* constant = nullptr;
        if (native->isIntegerTy()) constant = llvm::ConstantInt::get(native, field->default_bits);
        else if (native->isFloatTy() || native->isDoubleTy()) {
            auto* bits = llvm::ConstantInt::get(native->isFloatTy() ? i32_ : i64_, field->default_bits);
            constant = llvm::ConstantExpr::getBitCast(bits, native);
        } else return invalid(type, "Scalar default does not match the generated C member");
        builder_.CreateStore(constant, data);
        return {};
    }
    if (field && field->default_kind == CodecDefaultKind::string) {
        if (spec.kind != CodecTypeKind::string || field->default_text.size() > 65536)
            return unsupported(type, "String default is incompatible or exceeds the compiler limit");
        const auto length = field->default_text.size();
        auto* memory = slot(pointer_);
        check(bridge("allocate", {call_, wide(length + 1), wide(1), number(1), memory}));
        auto* destination = builder_.CreateLoad(pointer_, memory);
        auto* bytes = llvm::ConstantDataArray::getString(context_, text(field->default_text), true);
        auto* source = new llvm::GlobalVariable(module_, bytes->getType(), true,
            llvm::GlobalValue::PrivateLinkage, bytes, "default_string");
        auto* previous = builder_.GetInsertBlock();
        auto* loop = llvm::BasicBlock::Create(context_, "default.copy", function_);
        auto* done = llvm::BasicBlock::Create(context_, "default.done", function_);
        builder_.CreateBr(loop);
        builder_.SetInsertPoint(loop);
        auto* index = builder_.CreatePHI(i64_, 2);
        index->addIncoming(wide(0), previous);
        auto* byte = builder_.CreateLoad(i8_, builder_.CreateInBoundsGEP(i8_, source, index));
        builder_.CreateStore(byte, builder_.CreateInBoundsGEP(i8_, destination, index));
        auto* next = builder_.CreateAdd(index, wide(1));
        index->addIncoming(next, loop);
        builder_.CreateCondBr(builder_.CreateICmpULT(next, wide(length + 1)), loop, done);
        builder_.SetInsertPoint(done);
        builder_.CreateStore(destination, data);
        builder_.CreateStore(number(static_cast<std::int32_t>(length)), address(data, sizeof(void*)));
        return {};
    }
    if (field && field->default_kind == CodecDefaultKind::null_value &&
        spec.kind != CodecTypeKind::optional && spec.kind != CodecTypeKind::string &&
        spec.kind != CodecTypeKind::dynamic_array && spec.kind != CodecTypeKind::binder &&
        spec.kind != CodecTypeKind::parcel_file_descriptor)
        return unsupported(type, "Null default cannot be represented by this nonnullable C value");
    switch (spec.kind) {
    case CodecTypeKind::record:
        for (const auto& child : spec.fields) {
            auto result = initialize(child.type, member(data, child), &child);
            if (!result) return result;
        }
        if (spec.fields.empty()) builder_.CreateStore(llvm::ConstantInt::get(i8_, 0), data);
        break;
    case CodecTypeKind::union_type:
        if (spec.fields.empty()) return invalid(type, "Union has no default alternative");
        builder_.CreateStore(number(static_cast<std::int32_t>(spec.fields.front().ordinal)), data);
        return initialize(spec.fields.front().type, member(data, spec.fields.front()), &spec.fields.front());
    case CodecTypeKind::string:
    case CodecTypeKind::dynamic_array:
        builder_.CreateStore(llvm::ConstantPointerNull::get(pointer_), data);
        builder_.CreateStore(number(-1), address(data, sizeof(void*)));
        break;
    case CodecTypeKind::fixed_array: {
        auto* previous = builder_.GetInsertBlock();
        auto* loop = llvm::BasicBlock::Create(context_, "default.array", function_);
        auto* done = llvm::BasicBlock::Create(context_, "default.array.done", function_);
        builder_.CreateBr(loop);
        builder_.SetInsertPoint(loop);
        auto* index = builder_.CreatePHI(i32_, 2);
        index->addIncoming(number(0), previous);
        auto result = initialize(spec.element_type,
            builder_.CreateInBoundsGEP(bindings_.types[spec.element_type], data, index));
        if (!result) return result;
        auto* next = builder_.CreateAdd(index, number(1));
        index->addIncoming(next, builder_.GetInsertBlock());
        builder_.CreateCondBr(builder_.CreateICmpULT(next, number(static_cast<std::int32_t>(spec.element_count))), loop, done);
        builder_.SetInsertPoint(done);
        break;
    }
    case CodecTypeKind::parcel_file_descriptor:
    case CodecTypeKind::file_descriptor:
        builder_.CreateStore(number(-1), data);
        break;
    case CodecTypeKind::void_type: return invalid(type, "A void value cannot be initialized");
    default:
        builder_.CreateStore(llvm::Constant::getNullValue(native), data);
        break;
    }
    return {};
}

Lowered Lowering::optional(std::uint32_t type, bool read) noexcept {
    const auto& spec = schema_.types[type];
    if (spec.element_type >= schema_.types.size()) return invalid(type, "Optional type has no element");
    const auto& element = schema_.types[spec.element_type];
    auto* present = llvm::BasicBlock::Create(context_, "present", function_);
    auto* absent = llvm::BasicBlock::Create(context_, "absent", function_);
    auto* done = llvm::BasicBlock::Create(context_, "optional.done", function_);
    llvm::Value* value_pointer = nullptr;
    if (read) {
        auto* marker = slot(i32_);
        scalar("i32", i32_, true, marker);
        builder_.CreateCondBr(builder_.CreateICmpNE(builder_.CreateLoad(i32_, marker), number(0)), present, absent);
    } else {
        value_pointer = builder_.CreateLoad(pointer_, data_);
        auto* condition = builder_.CreateICmpNE(value_pointer, llvm::ConstantPointerNull::get(pointer_));
        check(bridge("write_i32", {call_, builder_.CreateZExt(condition, i32_)}));
        builder_.CreateCondBr(condition, present, absent);
    }
    builder_.SetInsertPoint(absent);
    if (read) builder_.CreateStore(llvm::ConstantPointerNull::get(pointer_), data_);
    builder_.CreateBr(done);
    builder_.SetInsertPoint(present);
    if (read) {
        auto* memory = slot(pointer_);
        check(bridge("allocate", {call_, wide(1), wide(element.size), number(static_cast<std::int32_t>(element.alignment)), memory}));
        value_pointer = builder_.CreateLoad(pointer_, memory);
        builder_.CreateStore(value_pointer, data_);
    }
    // This marker already belongs to the typed object. The nested helper emits
    // the object's body; it must not write/read a second presence marker.
    call_type(spec.element_type, read, value_pointer);
    builder_.CreateBr(done);
    builder_.SetInsertPoint(done);
    return {};
}

Lowered Lowering::list_value(std::uint32_t type, bool read, llvm::Value* data) noexcept {
    std::int32_t tag;
    switch (schema_.types[underlying(type)].kind) {
    case CodecTypeKind::integer: tag = value_tag_integer; break;
    case CodecTypeKind::long_integer: tag = value_tag_long; break;
    case CodecTypeKind::floating: tag = value_tag_float; break;
    case CodecTypeKind::double_precision: tag = value_tag_double; break;
    case CodecTypeKind::boolean: tag = value_tag_boolean; break;
    case CodecTypeKind::byte: tag = value_tag_byte; break;
    case CodecTypeKind::character: tag = value_tag_character; break;
    default: return unsupported(type, "This Java writeList element has no supported tagged value codec");
    }
    if (read) {
        auto* encoded = slot(i32_);
        scalar("i32", i32_, true, encoded);
        // A null boxed value cannot inhabit a by-value C primitive. Preserve
        // that distinction by rejecting it instead of inventing zero.
        require(builder_.CreateICmpEQ(builder_.CreateLoad(i32_, encoded), number(tag)));
    } else check(bridge("write_i32", {call_, number(tag)}));
    call_type(type, read, data);
    return {};
}

Lowered Lowering::array(std::uint32_t type, bool read) noexcept {
    const auto& spec = schema_.types[type];
    if (spec.element_type >= schema_.types.size()) return invalid(type, "Array has no element type");
    const auto& element = schema_.types[spec.element_type];
    const bool fixed = spec.kind == CodecTypeKind::fixed_array;
    auto* element_type = bindings_.types[spec.element_type];
    const auto scalar = scalar_name(spec.element_type);
    const bool packed = scalar == "i8" || scalar == "i32" || scalar == "i64" || scalar == "f32" || scalar == "f64";
    if (packed && spec.sequence_encoding != CodecSequenceEncoding::typed_list &&
        spec.sequence_encoding != CodecSequenceEncoding::string_list &&
        spec.sequence_encoding != CodecSequenceEncoding::value_list) {
        const std::string suffix = std::string{read ? "read_" : "write_"} + std::string{scalar} + "_array";
        if (!fixed) {
            check(bridge(suffix, {call_, data_}));
            if (!spec.nullable) require(builder_.CreateICmpSGE(builder_.CreateLoad(i32_, address(data_, sizeof(void*))), number(0)));
            return {};
        }
        auto* view_type = llvm::StructType::get(context_, {pointer_, i32_});
        auto* view = slot(view_type);
        if (!read) {
            builder_.CreateStore(data_, view);
            builder_.CreateStore(number(static_cast<std::int32_t>(spec.element_count)), address(view, sizeof(void*)));
            check(bridge(suffix, {call_, view}));
            return {};
        }
        check(bridge(suffix, {call_, view}));
        require(builder_.CreateICmpEQ(builder_.CreateLoad(i32_, address(view, sizeof(void*))),
                                      number(static_cast<std::int32_t>(spec.element_count))));
        auto* values = builder_.CreateLoad(pointer_, view);
        auto* previous = builder_.GetInsertBlock();
        auto* loop = llvm::BasicBlock::Create(context_, "fixed.copy", function_);
        auto* done = llvm::BasicBlock::Create(context_, "fixed.done", function_);
        builder_.CreateBr(loop);
        builder_.SetInsertPoint(loop);
        auto* index = builder_.CreatePHI(i32_, 2);
        index->addIncoming(number(0), previous);
        auto* loaded = builder_.CreateLoad(element_type, builder_.CreateInBoundsGEP(element_type, values, index));
        builder_.CreateStore(loaded, builder_.CreateInBoundsGEP(element_type, data_, index));
        auto* next = builder_.CreateAdd(index, number(1));
        index->addIncoming(next, loop);
        builder_.CreateCondBr(builder_.CreateICmpULT(next, number(static_cast<std::int32_t>(spec.element_count))), loop, done);
        builder_.SetInsertPoint(done);
        return {};
    }
    auto* length_slot = slot(i32_);
    llvm::Value* length = nullptr;
    llvm::Value* values = nullptr;
    if (read) {
        this->scalar("i32", i32_, true, length_slot);
        length = builder_.CreateLoad(i32_, length_slot);
        if (fixed) require(builder_.CreateICmpEQ(length, number(static_cast<std::int32_t>(spec.element_count))));
    } else {
        length = fixed ? static_cast<llvm::Value*>(number(static_cast<std::int32_t>(spec.element_count)))
            : builder_.CreateLoad(i32_, address(data_, sizeof(void*)));
        values = fixed ? data_ : builder_.CreateLoad(pointer_, data_);
    }
    check(bridge("check_count", {call_, length, number(static_cast<std::int32_t>(element.size))}));
    if (fixed || !spec.nullable) require(builder_.CreateICmpSGE(length, number(0)));
    if (!read) {
        require(builder_.CreateOr(builder_.CreateICmpSLE(length, number(0)),
            builder_.CreateICmpNE(values, llvm::ConstantPointerNull::get(pointer_))), JAVALESS_CODEC_INVALID_ARGUMENT);
        check(bridge("write_i32", {call_, length}));
    }
    auto* contents = llvm::BasicBlock::Create(context_, "array.contents", function_);
    auto* empty = llvm::BasicBlock::Create(context_, "array.empty", function_);
    auto* done = llvm::BasicBlock::Create(context_, "array.done", function_);
    builder_.CreateCondBr(builder_.CreateICmpSGT(length, number(0)), contents, empty);
    builder_.SetInsertPoint(empty);
    if (read && !fixed) {
        builder_.CreateStore(llvm::ConstantPointerNull::get(pointer_), data_);
        builder_.CreateStore(length, address(data_, sizeof(void*)));
    }
    builder_.CreateBr(done);
    builder_.SetInsertPoint(contents);
    if (read) {
        if (fixed) values = data_;
        else {
            auto* memory = slot(pointer_);
            check(bridge("allocate", {call_, builder_.CreateZExt(length, i64_), wide(element.size),
                number(static_cast<std::int32_t>(element.alignment)), memory}));
            values = builder_.CreateLoad(pointer_, memory);
            builder_.CreateStore(values, data_);
            builder_.CreateStore(length, address(data_, sizeof(void*)));
        }
    }
    auto* previous = builder_.GetInsertBlock();
    auto* loop = llvm::BasicBlock::Create(context_, "array.element", function_);
    builder_.CreateBr(loop);
    builder_.SetInsertPoint(loop);
    auto* index = builder_.CreatePHI(i32_, 2);
    index->addIncoming(number(0), previous);
    auto* item = builder_.CreateInBoundsGEP(element_type, values, index);
    auto child = spec.sequence_encoding == CodecSequenceEncoding::value_list
        ? list_value(spec.element_type, read, item)
        : value(spec.element_type, read, item);
    if (!child) return child;
    auto* next = builder_.CreateAdd(index, number(1));
    index->addIncoming(next, builder_.GetInsertBlock());
    builder_.CreateCondBr(builder_.CreateICmpULT(next, length), loop, done);
    builder_.SetInsertPoint(done);
    return {};
}

Lowered Lowering::validate_plans() const noexcept {
    for (std::size_t index = 0; index < records_.size(); ++index) {
        const auto& plan = records_[index];
        if (plan.schema_id != schema_.schema_id || plan.type >= schema_.types.size() ||
            (plan.role != CodecOperationRole::read_value && plan.role != CodecOperationRole::write_value))
            return invalid(plan.type, "DEX plan belongs to a different schema, type, or operation");
        const auto& type = schema_.types[plan.type];
        if (type.kind != CodecTypeKind::record || type.framing != plan.framing || plan.steps.size() > 8192)
            return invalid(plan.type, "DEX plan has incompatible record framing or size");
        if (std::ranges::any_of(records_.first(index), [&](const auto& other) noexcept {
                return other.type == plan.type && other.role == plan.role;
            })) return invalid(plan.type, "Duplicate DEX plan for one read/write capability");
        std::vector<bool> covered(type.fields.size(), false);
        for (const auto& step : plan.steps) {
            if (step.source_method >= plan.source_methods.size())
                return invalid(plan.type, "DEX plan step has no source method provenance");
            if (step.member_index == no_codec_member) {
                if (!reading(plan.role) && !step.literal_bits)
                    return invalid(plan.type, "Vendor write has no verified literal default");
                continue;
            }
            const auto field = std::ranges::find(type.fields, step.member_index, &CodecFieldBinding::member_index);
            if (field == type.fields.end() || step.type != field->type || field->name != step.field.name ||
                field->java_descriptor != step.field.descriptor)
                return invalid(plan.type, "DEX field does not match the generated semantic member");
            const auto ordinal = static_cast<std::size_t>(field - type.fields.begin());
            if (covered[ordinal]) return invalid(plan.type, "DEX plan assigns the same semantic field twice");
            covered[ordinal] = true;
        }
        if (!std::ranges::all_of(covered, [](bool present) noexcept { return present; }))
            return invalid(plan.type, "DEX plan omits a required semantic field");
    }
    return {};
}

Lowered Lowering::bound_record(const CodecRecordPlan& plan, bool read) noexcept {
    const auto& record_type = schema_.types[plan.type];
    if (read) {
        auto initialized = initialize(plan.type, data_);
        if (!initialized) return initialized;
    }
    for (const auto& step : plan.steps) {
        location(step.dex_pc);
        const CodecFieldBinding* field = nullptr;
        if (step.member_index != no_codec_member) {
            field = &*std::ranges::find(record_type.fields, step.member_index, &CodecFieldBinding::member_index);
        }
        std::string_view suffix;
        llvm::Type* wire_type = nullptr;
        bool view = false;
        switch (step.encoding) {
        case CodecWireEncoding::int32: suffix = "i32"; wire_type = i32_; break;
        case CodecWireEncoding::int64: suffix = "i64"; wire_type = i64_; break;
        case CodecWireEncoding::float32: suffix = "f32"; wire_type = llvm::Type::getFloatTy(context_); break;
        case CodecWireEncoding::float64: suffix = "f64"; wire_type = llvm::Type::getDoubleTy(context_); break;
        case CodecWireEncoding::boolean: suffix = "bool"; wire_type = i8_; break;
        case CodecWireEncoding::byte: suffix = "i8"; wire_type = i8_; break;
        case CodecWireEncoding::string16: suffix = "string"; view = true; break;
        case CodecWireEncoding::string8: suffix = "string8"; view = true; break;
        case CodecWireEncoding::byte_array: suffix = "i8_array"; view = true; break;
        case CodecWireEncoding::int32_array: suffix = "i32_array"; view = true; break;
        case CodecWireEncoding::int64_array: suffix = "i64_array"; view = true; break;
        case CodecWireEncoding::float32_array: suffix = "f32_array"; view = true; break;
        case CodecWireEncoding::float64_array: suffix = "f64_array"; view = true; break;
        case CodecWireEncoding::boolean_array:
        case CodecWireEncoding::char_array:
            if (field) {
                call_type(field->type, read, member(data_, *field));
                continue;
            }
            if (!read) {
                if (step.literal_bits != 0) return unsupported(plan.type, "Only a proven null vendor array can be written");
                check(bridge("write_i32", {call_, number(-1)}));
                continue;
            } else {
                auto* count_slot = slot(i32_);
                scalar("i32", i32_, true, count_slot);
                auto* count = builder_.CreateLoad(i32_, count_slot);
                check(bridge("check_count", {call_, count, number(sizeof(std::int32_t))}));
                auto* previous = builder_.GetInsertBlock();
                auto* loop = llvm::BasicBlock::Create(context_, "discard.element", function_);
                auto* done = llvm::BasicBlock::Create(context_, "discard.done", function_);
                builder_.CreateCondBr(builder_.CreateICmpSGT(count, number(0)), loop, done);
                builder_.SetInsertPoint(loop);
                auto* index = builder_.CreatePHI(i32_, 2);
                index->addIncoming(number(0), previous);
                scalar("i32", i32_, true, slot(i32_));
                auto* next = builder_.CreateAdd(index, number(1));
                index->addIncoming(next, builder_.GetInsertBlock());
                builder_.CreateCondBr(builder_.CreateICmpULT(next, count), loop, done);
                builder_.SetInsertPoint(done);
                continue;
            }
        }
        if (view) wire_type = llvm::StructType::get(context_, {pointer_, i32_});
        auto* temporary = slot(wire_type);
        if (read) {
            check(bridge("read_" + std::string{suffix}, {call_, temporary}));
            if (!field) continue;
            auto* destination = member(data_, *field);
            auto* expected = bindings_.types[field->type];
            if (view) {
                const auto kind = schema_.types[field->type].kind;
                if (kind != CodecTypeKind::string && kind != CodecTypeKind::dynamic_array)
                    return invalid(plan.type, "DEX view is incompatible with the generated member");
                auto* length = builder_.CreateLoad(i32_, address(temporary, sizeof(void*)));
                if (!schema_.types[field->type].nullable) require(builder_.CreateICmpSGE(length, number(0)));
                builder_.CreateStore(builder_.CreateLoad(pointer_, temporary), destination);
                builder_.CreateStore(length, address(destination, sizeof(void*)));
            } else {
                llvm::Value* loaded = builder_.CreateLoad(wire_type, temporary);
                if (loaded->getType() != expected) {
                    if (!loaded->getType()->isIntegerTy() || !expected->isIntegerTy())
                        return invalid(plan.type, "DEX scalar cannot be represented by the generated member");
                    loaded = builder_.CreateIntCast(loaded, expected, true);
                }
                builder_.CreateStore(loaded, destination);
            }
        } else {
            if (view) {
                if (field) {
                    const auto kind = schema_.types[field->type].kind;
                    if (kind != CodecTypeKind::string && kind != CodecTypeKind::dynamic_array)
                        return invalid(plan.type, "DEX view writer is incompatible with the generated member");
                    if (!schema_.types[field->type].nullable)
                        require(builder_.CreateICmpSGE(builder_.CreateLoad(i32_,
                            address(member(data_, *field), sizeof(void*))), number(0)));
                    check(bridge("write_" + std::string{suffix}, {call_, member(data_, *field)}));
                } else {
                    if (step.literal_bits != 0) return unsupported(plan.type, "Only a proven null vendor view can be written");
                    builder_.CreateStore(llvm::ConstantPointerNull::get(pointer_), temporary);
                    builder_.CreateStore(number(-1), address(temporary, sizeof(void*)));
                    check(bridge("write_" + std::string{suffix}, {call_, temporary}));
                }
            } else {
                llvm::Value* value = nullptr;
                if (field) {
                    auto* native = bindings_.types[field->type];
                    value = builder_.CreateLoad(native, member(data_, *field));
                    if (native != wire_type) {
                        if (!native->isIntegerTy() || !wire_type->isIntegerTy())
                            return invalid(plan.type, "DEX scalar writer has an incompatible source");
                        const auto kind = schema_.types[underlying(field->type)].kind;
                        value = builder_.CreateIntCast(value, wire_type,
                            kind != CodecTypeKind::character && kind != CodecTypeKind::boolean);
                    }
                } else {
                    auto* bits = llvm::ConstantInt::get(wire_type->isDoubleTy() || wire_type == i64_ ? i64_ : i32_, *step.literal_bits);
                    value = wire_type->isFloatingPointTy() ? llvm::ConstantExpr::getBitCast(bits, wire_type)
                        : static_cast<llvm::Value*>(llvm::ConstantInt::get(wire_type, *step.literal_bits));
                }
                builder_.CreateStore(value, temporary);
                scalar(suffix, wire_type, false, temporary);
            }
        }
    }
    return {};
}

Lowered Lowering::record(std::uint32_t type, bool read) noexcept {
    const auto& spec = schema_.types[type];
    const auto plan = std::ranges::find_if(records_, [&](const auto& candidate) noexcept {
        return candidate.type == type && reading(candidate.role) == read;
    });
    if (plan != records_.end()) return bound_record(*plan, read);
    const bool method_record = std::ranges::any_of(schema_.operations, [&](const auto& operation) noexcept {
        return operation.type == type && operation.role != CodecOperationRole::read_value &&
            operation.role != CodecOperationRole::write_value;
    });
    const bool framed = spec.framing == CodecRecordFraming::sized_parcelable;
    if (!framed && !method_record)
        return unsupported(type, std::string{read ? "Read" : "Write"} + " needs a verified device DEX record plan");
    if (read) {
        auto initialized = initialize(type, data_);
        if (!initialized) return initialized;
    }
    llvm::Value* start_position = nullptr;
    llvm::Value* end_position = nullptr;
    llvm::BasicBlock* finished = nullptr;
    if (framed) {
        start_position = position();
        if (read) {
            auto* size = slot(i32_);
            scalar("i32", i32_, true, size);
            auto* length = builder_.CreateLoad(i32_, size);
            require(builder_.CreateICmpSGE(length, number(sizeof(std::int32_t))));
            auto* end_wide = builder_.CreateAdd(builder_.CreateZExt(start_position, i64_), builder_.CreateZExt(length, i64_));
            require(builder_.CreateICmpULE(end_wide, wide(INT32_MAX)));
            auto* remaining = slot(i32_);
            check(bridge("remaining", {call_, remaining}));
            auto* available = builder_.CreateAdd(builder_.CreateZExt(position(), i64_),
                builder_.CreateZExt(builder_.CreateLoad(i32_, remaining), i64_));
            require(builder_.CreateICmpULE(end_wide, available));
            end_position = builder_.CreateTrunc(end_wide, i32_);
            finished = llvm::BasicBlock::Create(context_, "record.end", function_);
        } else check(bridge("write_i32", {call_, number(0)}));
    }
    for (const auto& field : spec.fields) {
        if (read && framed) {
            auto* next = llvm::BasicBlock::Create(context_, "record.field", function_);
            builder_.CreateCondBr(builder_.CreateICmpEQ(position(), end_position), finished, next);
            builder_.SetInsertPoint(next);
        }
        location(field.ordinal);
        auto child = value(field.type, read, member(data_, field));
        if (!child) return child;
        if (field.role == CodecFieldRole::output_array_length) {
            auto* count = builder_.CreateLoad(i32_, member(data_, field));
            if (field.source_type >= schema_.types.size())
                return invalid(type, "Output array length has no source array metadata");
            const auto& source = schema_.types[field.source_type];
            if (source.kind != CodecTypeKind::dynamic_array || source.element_type >= schema_.types.size())
                return invalid(type, "Output array length refers to an incompatible type");
            // The Java proxy reads the caller's output array length directly.
            // A nullable stub input may decode the canonical null count, but
            // the generated writer still requires a real caller array length.
            if (!read || !source.nullable) require(builder_.CreateICmpSGE(count, number(0)));
            const auto element_size = schema_.types[source.element_type].size;
            check(bridge("check_count", {call_, count, number(static_cast<std::int32_t>(element_size))}));
        }
        if (read && framed) require(builder_.CreateICmpSLE(position(), end_position));
    }
    if (framed) {
        if (read) {
            builder_.CreateBr(finished);
            builder_.SetInsertPoint(finished);
            check(bridge("seek", {call_, end_position}));
        } else {
            end_position = position();
            require(builder_.CreateICmpSGE(end_position, start_position));
            check(bridge("seek", {call_, start_position}));
            check(bridge("write_i32", {call_, builder_.CreateSub(end_position, start_position)}));
            check(bridge("seek", {call_, end_position}));
        }
    }
    return {};
}

Lowered Lowering::union_value(std::uint32_t type, bool read) noexcept {
    const auto& spec = schema_.types[type];
    if (spec.fields.empty()) return invalid(type, "Union has no alternatives");
    if (read) scalar("i32", i32_, true, data_);
    else scalar("i32", i32_, false, data_);
    auto* tag = builder_.CreateLoad(i32_, data_);
    auto* invalid_tag = llvm::BasicBlock::Create(context_, "union.invalid", function_);
    auto* done = llvm::BasicBlock::Create(context_, "union.done", function_);
    auto* branch = builder_.CreateSwitch(tag, invalid_tag, static_cast<unsigned>(spec.fields.size()));
    builder_.SetInsertPoint(invalid_tag);
    builder_.CreateRet(bridge("fail", {call_, number(JAVALESS_CODEC_INVALID_VALUE), number(0)}));
    for (const auto& field : spec.fields) {
        auto* alternative = llvm::BasicBlock::Create(context_, "union.alternative", function_);
        branch->addCase(number(static_cast<std::int32_t>(field.ordinal)), alternative);
        builder_.SetInsertPoint(alternative);
        location(field.ordinal);
        auto result = value(field.type, read, member(data_, field));
        if (!result) return result;
        builder_.CreateBr(done);
    }
    builder_.SetInsertPoint(done);
    return {};
}

Lowered Lowering::body(std::uint32_t type, bool read) noexcept {
    start(functions_[type][read ? 0 : 1]);
    const auto& spec = schema_.types[type];
    check(bridge("enter", {call_}));
    const auto scalar = scalar_name(type);
    Lowered result;
    if (!scalar.empty()) {
        this->scalar(scalar, bindings_.types[type], read, data_);
        if (!spec.nullable && spec.kind == CodecTypeKind::binder)
            require(builder_.CreateICmpNE(builder_.CreateLoad(pointer_, data_), llvm::ConstantPointerNull::get(pointer_)));
        if (!spec.nullable && spec.kind == CodecTypeKind::parcel_file_descriptor)
            require(builder_.CreateICmpSGE(builder_.CreateLoad(i32_, data_), number(0)));
    } else switch (spec.kind) {
    case CodecTypeKind::string:
        check(bridge(read ? "read_string" : "write_string", {call_, data_}));
        if (!spec.nullable) require(builder_.CreateICmpSGE(builder_.CreateLoad(i32_, address(data_, sizeof(void*))), number(0)));
        break;
    case CodecTypeKind::record: result = record(type, read); break;
    case CodecTypeKind::union_type: result = union_value(type, read); break;
    case CodecTypeKind::optional: result = optional(type, read); break;
    case CodecTypeKind::dynamic_array:
    case CodecTypeKind::fixed_array: result = array(type, read); break;
    case CodecTypeKind::file_descriptor:
        return unsupported(type, "Raw Java FileDescriptor has no public NDK Parcel transport; use ParcelFileDescriptor");
    case CodecTypeKind::opaque:
        return unsupported(type, "A declaration-only Parcelable requires a resolved semantic schema and DEX codec");
    default: return unsupported(type, "This generated value has no supported native Parcel codec");
    }
    if (!result) return result;
    (void)bridge("leave", {call_}, llvm::Type::getVoidTy(context_));
    builder_.CreateRet(number(JAVALESS_CODEC_OK));
    return {};
}

void Lowering::identity() noexcept {
    auto* digest = llvm::ConstantDataArray::getString(context_, text(schema_.schema_id), false);
    auto* type = llvm::StructType::get(context_, {i32_, i32_, digest->getType()});
    auto* value = llvm::ConstantStruct::get(type, {number(JAVALESS_CODEC_ABI_VERSION),
        number(static_cast<std::int32_t>(sizeof(javaless_codec_identity))), digest});
    auto* global = new llvm::GlobalVariable(module_, type, true, llvm::GlobalValue::ExternalLinkage,
        value, text(codec_identity_symbol));
    global->setAlignment(llvm::Align(alignof(javaless_codec_identity)));
}

} // namespace

std::expected<CodecArtifact, CodecCompileError> compile_native_codecs(
    const CodecSchemaBinding& schema, std::span<const CodecRecordPlan> records,
    std::span<const std::string_view> selected_operations) noexcept {
    if (schema.operations.empty() || schema.operations.size() > max_codec_operations ||
        schema.types.empty() || schema.types.size() > 8192)
        return error(CodecCompileErrorCode::invalid_schema(), "schema", no_codec_type, "Invalid schema size");
    std::vector<std::size_t> selected;
    if (selected_operations.empty()) {
        for (std::size_t i = 0; i < schema.operations.size(); ++i) selected.push_back(i);
    } else {
        for (const auto name : selected_operations) {
            const auto operation = std::ranges::find(schema.operations, name, &CodecOperationBinding::symbol);
            if (operation == schema.operations.end())
                return error(CodecCompileErrorCode::invalid_schema(), std::string{name}, no_codec_type, "Unknown selected operation");
            const auto index = static_cast<std::size_t>(operation - schema.operations.begin());
            if (std::ranges::find(selected, index) != selected.end())
                return error(CodecCompileErrorCode::invalid_schema(), std::string{name}, operation->type, "Duplicate selected operation");
            selected.push_back(index);
        }
    }
    if (!target_ready()) return error(CodecCompileErrorCode::llvm_failure(), "target", no_codec_type, "LLVM native target initialization failed");
#if defined(__aarch64__)
    constexpr bool arm = true;
#elif defined(__x86_64__)
    constexpr bool arm = false;
#else
    return error(CodecCompileErrorCode::llvm_failure(), "target", no_codec_type, "Unsupported native architecture");
#endif
    const std::string triple = arm ? "aarch64-unknown-linux-android" : "x86_64-unknown-linux-android";
    std::string diagnostic;
    const auto* target = llvm::TargetRegistry::lookupTarget(triple, diagnostic);
    if (!target) return error(CodecCompileErrorCode::llvm_failure(), "target", no_codec_type, diagnostic);
    llvm::TargetOptions options;
    std::unique_ptr<llvm::TargetMachine> machine(target->createTargetMachine(
        triple, "generic", arm ? "+reserve-x18" : "", options, llvm::Reloc::PIC_, llvm::CodeModel::Small,
#if LLVM_VERSION_MAJOR >= 18
        llvm::CodeGenOptLevel::Default
#else
        llvm::CodeGenOpt::Default
#endif
    ));
    if (!machine) return error(CodecCompileErrorCode::llvm_failure(), "target", no_codec_type, "LLVM target machine creation failed");
    llvm::LLVMContext context;
    llvm::Module module("javaless.typed.codecs", context);
    module.setTargetTriple(triple);
    module.setDataLayout(machine->createDataLayout());
    auto binding = build_codec_llvm_bindings(schema, context, module.getDataLayout());
    if (!binding) return error(CodecCompileErrorCode::invalid_schema(), "C ABI layout", binding.error().type, std::string{binding.error().message});
    auto lowered = Lowering{module, *binding, records}.build(selected);
    if (!lowered) return std::unexpected(lowered.error());
    llvm::raw_string_ostream verification(diagnostic);
    if (llvm::verifyModule(module, &verification)) {
        verification.flush();
        return error(CodecCompileErrorCode::llvm_failure(), "IR verification", no_codec_type, diagnostic);
    }
    llvm::SmallVector<char, 0> object;
    llvm::raw_svector_ostream output(object);
    llvm::legacy::PassManager passes;
    if (machine->addPassesToEmitFile(passes, output, nullptr,
#if LLVM_VERSION_MAJOR >= 18
        llvm::CodeGenFileType::ObjectFile
#else
        llvm::CGFT_ObjectFile
#endif
    )) return error(CodecCompileErrorCode::llvm_failure(), "object emission", no_codec_type, "LLVM cannot emit native object code");
    passes.run(module);
    std::vector<std::string_view> names;
    for (const auto index : selected) names.push_back(schema.operations[index].symbol);
    auto linked = link_native_codec_elf({reinterpret_cast<const std::uint8_t*>(object.data()), object.size()},
        arm ? NativeParcelArchitecture::AArch64 : NativeParcelArchitecture::X86_64, names);
    if (!linked) return error(CodecCompileErrorCode::link_failure(), "embedded LLD", no_codec_type, linked.error());
    CodecArtifact artifact;
    artifact.elf_machine = arm ? EM_AARCH64 : EM_X86_64;
    artifact.schema_id = schema.schema_id;
    artifact.module_name = std::move(linked->module_name);
    artifact.image = std::move(linked->bytes);
    for (const auto name : names) artifact.operations.emplace_back(name);
    auto valid = validate_codec_artifact(artifact);
    if (!valid) return error(CodecCompileErrorCode::link_failure(), "artifact", no_codec_type, valid.error().message);
    return artifact;
}

} // namespace backend::android17::os::detail
