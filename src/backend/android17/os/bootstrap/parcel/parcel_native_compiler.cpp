#include "backend/android17/os/bootstrap/parcel/parcel_native_compiler.hpp"

#include "backend/android17/os/bootstrap/native/native_elf_linker.hpp"

#include <llvm/ADT/SmallVector.h>
#include <llvm/Config/llvm-config.h>
#include <llvm/IR/Attributes.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DataLayout.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/LegacyPassManager.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Verifier.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Object/ObjectFile.h>
#include <llvm/Support/CodeGen.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/MemoryBufferRef.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Target/TargetMachine.h>
#include <llvm/Target/TargetOptions.h>

#include <map>
#include <memory>
#include <mutex>
#include <utility>

namespace backend::android17::os::detail {
namespace {

using parcel_program::Op;
constexpr const char* kFunctionName = kNativeParcelEntryName;
constexpr const char* kTextSection = ".text.execapp_parcel_entry";

bool Fail(std::string* error, const std::string& message) {
    if (error) *error = message;
    return false;
}

bool NativeTargetReady() {
    static std::once_flag once;
    static bool ready = false;
    std::call_once(once, [] {
        ready = !llvm::InitializeNativeTarget() && !llvm::InitializeNativeTargetAsmPrinter();
    });
    return ready;
}

int ReadSlot(Op operation) {
    switch (operation) {
    case Op::ReadI32: return static_cast<int>(NativeParcelRead::I32);
    case Op::ReadI64: return static_cast<int>(NativeParcelRead::I64);
    case Op::ReadBoolean: return static_cast<int>(NativeParcelRead::Boolean);
    case Op::ReadString8: return static_cast<int>(NativeParcelRead::String8);
    case Op::ReadString16: return static_cast<int>(NativeParcelRead::String16);
    case Op::ReadString8Array: return static_cast<int>(NativeParcelRead::String8Array);
    case Op::ReadString16Array: return static_cast<int>(NativeParcelRead::String16Array);
    case Op::ReadIntArray: return static_cast<int>(NativeParcelRead::IntArray);
    case Op::ReadLongArray: return static_cast<int>(NativeParcelRead::LongArray);
    case Op::ReadByteArray: return static_cast<int>(NativeParcelRead::ByteArray);
    case Op::Bundle: return static_cast<int>(NativeParcelRead::Bundle);
    case Op::PlainCharSequence: return static_cast<int>(NativeParcelRead::PlainCharSequence);
    case Op::EmptyList: return static_cast<int>(NativeParcelRead::EmptyList);
    case Op::NullableBoolean: return static_cast<int>(NativeParcelRead::NullableBoolean);
    case Op::String16Set: return static_cast<int>(NativeParcelRead::String16Set);
    case Op::ReadRect: return static_cast<int>(NativeParcelRead::Rect);
    default: return -1;
    }
}

class NativeIrBuilder {
public:
    NativeIrBuilder(llvm::Module& module, const parcel_program::Program& source)
        : module_(module), context_(module.getContext()), builder_(context_), source_(source) {
        i32_ = builder_.getInt32Ty();
        i64_ = builder_.getInt64Ty();
        pointer_ = builder_.getPtrTy();
        value_type_ = llvm::StructType::create(context_, {i64_, i32_, i32_}, "ParcelValue");
        frame_type_ = llvm::StructType::create(context_,
            {pointer_, pointer_, i32_, i32_, i32_, i32_, i32_}, "ParcelFrame");
        api_type_ = llvm::StructType::create(context_,
            {i32_, i32_, llvm::ArrayType::get(pointer_, kNativeParcelReadCount)}, "ParcelApi");
    }

    bool Build(std::string* error) {
        const auto& layout = module_.getDataLayout();
        if (layout.getPointerSize() != 8 ||
            layout.getStructLayout(value_type_)->getSizeInBytes() != sizeof(NativeParcelValue) ||
            layout.getStructLayout(value_type_)->getElementOffset(1) != offsetof(NativeParcelValue, length) ||
            layout.getStructLayout(value_type_)->getElementOffset(2) != offsetof(NativeParcelValue, flags) ||
            layout.getStructLayout(frame_type_)->getSizeInBytes() != sizeof(NativeParcelFrame) ||
            layout.getStructLayout(frame_type_)->getElementOffset(5) != offsetof(NativeParcelFrame, instruction) ||
            layout.getStructLayout(frame_type_)->getElementOffset(6) != offsetof(NativeParcelFrame, transport_status) ||
            layout.getStructLayout(api_type_)->getElementOffset(2) != offsetof(NativeParcelApi, reads))
            return Fail(error, "LLVM data layout does not match the native Parcel ABI");
        auto* signature = llvm::FunctionType::get(i32_, {pointer_, pointer_, pointer_}, false);
        function_ = llvm::Function::Create(signature, llvm::GlobalValue::ExternalLinkage,
                                          kFunctionName, module_);
        function_->setCallingConv(llvm::CallingConv::C);
        function_->setSection(kTextSection);
        function_->addFnAttr(llvm::Attribute::NoUnwind);
        function_->addFnAttr(llvm::Attribute::NoInline);
        function_->addFnAttr(llvm::Attribute::NoRedZone);
        function_->addFnAttr("no-jump-tables", "true");
        parcel_ = function_->getArg(0);
        frame_ = function_->getArg(1);
        api_ = function_->getArg(2);
        parcel_->setName("parcel"); frame_->setName("frame"); api_->setName("api");
        auto* entry = llvm::BasicBlock::Create(context_, "entry", function_);
        for (size_t pc = 0; pc < source_.instructions.size(); ++pc)
            blocks_.push_back(llvm::BasicBlock::Create(context_, "operation." + std::to_string(pc), function_));
        builder_.SetInsertPoint(entry);
        scalar_buffer_ = builder_.CreateAlloca(i64_, nullptr, "ndk_scalar");
        auto* version = Load(i32_, ApiField(0));
        auto* count = Load(i32_, ApiField(1));
        auto* registers = Load(i32_, FrameField(2));
        auto* valid = builder_.CreateAnd(builder_.CreateICmpEQ(version, U32(kNativeParcelAbiVersion)),
            builder_.CreateAnd(builder_.CreateICmpEQ(count, U32(kNativeParcelReadCount)),
                               builder_.CreateICmpEQ(registers, U32(source_.register_count))));
        Check(valid, NativeParcelStatus::InvalidAbi);
        Check(builder_.CreateIsNotNull(parcel_), NativeParcelStatus::InvalidAbi);
        values_ = Load(pointer_, FrameField(0));
        builder_.CreateBr(blocks_.front());

        for (size_t pc = 0; pc < source_.instructions.size(); ++pc) {
            const auto& instruction = source_.instructions[pc];
            builder_.SetInsertPoint(blocks_[pc]);
            builder_.CreateStore(U32(pc), FrameField(5));
            auto* steps = Load(i32_, FrameField(3));
            auto* maximum = Load(i32_, FrameField(4));
            Check(builder_.CreateICmpULT(steps, maximum), NativeParcelStatus::StepLimit);
            builder_.CreateStore(builder_.CreateAdd(steps, U32(1)), FrameField(3));
            auto* next = pc + 1 < blocks_.size() ? blocks_[pc + 1] : nullptr;
            const int read_slot = ReadSlot(instruction.op);
            if (instruction.op == Op::ReadI32 || instruction.op == Op::ReadI64 ||
                instruction.op == Op::ReadBoolean) {
                const bool wide = instruction.op == Op::ReadI64;
                const auto read = module_.getOrInsertFunction(
                    wide ? "AParcel_readInt64" : "AParcel_readInt32",
                    llvm::FunctionType::get(i32_, {pointer_, pointer_}, false));
                auto* status = builder_.CreateCall(read, {parcel_, scalar_buffer_});
                status->setCallingConv(llvm::CallingConv::C);
                status->setDoesNotThrow();
                builder_.CreateStore(status, FrameField(6));
                Check(builder_.CreateICmpEQ(status, U32(0)), NativeParcelStatus::ReadFailure);
                llvm::Value* value = Load(wide ? i64_ : i32_, scalar_buffer_);
                if (instruction.op == Op::ReadBoolean) {
                    Check(builder_.CreateICmpULE(value, U32(1)), NativeParcelStatus::InvalidBoolean);
                }
                if (!wide) value = builder_.CreateSExt(value, i64_);
                StoreNumber(instruction.dst, value);
                builder_.CreateBr(next);
                continue;
            }
            if (read_slot >= 0) {
                auto* address = builder_.CreateInBoundsGEP(api_type_, api_,
                    {U32(0), U32(2), U32(static_cast<uint32_t>(read_slot))});
                auto* helper = Load(pointer_, address);
                auto* read_type = llvm::FunctionType::get(i32_, {pointer_, i32_, i32_}, false);
                auto* status = builder_.CreateCall(read_type, helper,
                    {frame_, U32(instruction.dst), U32(instruction.flags)});
                status->setCallingConv(llvm::CallingConv::C);
                status->setDoesNotThrow();
                auto* failed = llvm::BasicBlock::Create(context_, "read.failed", function_);
                builder_.CreateCondBr(builder_.CreateICmpEQ(status, U32(0)), next, failed);
                builder_.SetInsertPoint(failed);
                builder_.CreateRet(status);
                continue;
            }
            switch (instruction.op) {
            case Op::Const: StoreNumber(instruction.dst, I64(instruction.immediate)); break;
            case Op::Move: {
                RequireInitialized(instruction.src);
                auto* number = ValueField(instruction.src, 0);
                auto* length = ValueField(instruction.src, 1);
                auto* flags = ValueField(instruction.src, 2);
                // All loads precede stores: Move is also valid with dst == src.
                auto* n = Load(i64_, number); auto* l = Load(i32_, length); auto* f = Load(i32_, flags);
                builder_.CreateStore(n, ValueField(instruction.dst, 0));
                builder_.CreateStore(l, ValueField(instruction.dst, 1));
                builder_.CreateStore(f, ValueField(instruction.dst, 2));
                break;
            }
            case Op::AddImm: case Op::AndImm: case Op::OrImm: case Op::XorImm:
            case Op::Add: case Op::Sub: {
                auto* left = builder_.CreateTrunc(Number(instruction.src), i32_);
                llvm::Value* right = instruction.op == Op::Add || instruction.op == Op::Sub
                    ? builder_.CreateTrunc(Number(instruction.rhs), i32_)
                    : U32(static_cast<uint32_t>(instruction.immediate));
                llvm::Value* value = nullptr;
                switch (instruction.op) {
                case Op::Add: case Op::AddImm: value = builder_.CreateAdd(left, right); break;
                case Op::Sub: value = builder_.CreateSub(left, right); break;
                case Op::AndImm: value = builder_.CreateAnd(left, right); break;
                case Op::OrImm: value = builder_.CreateOr(left, right); break;
                default: value = builder_.CreateXor(left, right); break;
                }
                StoreNumber(instruction.dst, builder_.CreateSExt(value, i64_));
                break;
            }
            case Op::ArrayLength: {
                auto* flags = RequireInitialized(instruction.src);
                auto* number = Load(i64_, ValueField(instruction.src, 0));
                auto* length = Load(i32_, ValueField(instruction.src, 1));
                auto* valid_length = builder_.CreateAnd(IsObject(flags),
                    builder_.CreateAnd(builder_.CreateICmpNE(number, I64(0)),
                                       builder_.CreateICmpSGE(length, U32(0))));
                Check(valid_length, NativeParcelStatus::InvalidLength);
                StoreNumber(instruction.dst, builder_.CreateSExt(length, i64_));
                break;
            }
            case Op::Jump: builder_.CreateBr(blocks_[instruction.target]); continue;
            case Op::Eq: case Op::Ne: case Op::Lt: case Op::Ge: case Op::Gt: case Op::Le: {
                auto* left_flags = RequireInitialized(instruction.src);
                auto* right_flags = RequireInitialized(instruction.rhs);
                auto* left = Load(i64_, ValueField(instruction.src, 0));
                auto* right = Load(i64_, ValueField(instruction.rhs, 0));
                auto* objects = builder_.CreateOr(IsObject(left_flags), IsObject(right_flags));
                llvm::Value* object_valid = builder_.getFalse();
                if (instruction.op == Op::Eq || instruction.op == Op::Ne)
                    object_valid = builder_.CreateOr(builder_.CreateICmpEQ(left, I64(0)),
                                                     builder_.CreateICmpEQ(right, I64(0)));
                Check(builder_.CreateOr(builder_.CreateNot(objects), object_valid), NativeParcelStatus::ObjectComparison);
                llvm::CmpInst::Predicate predicate = llvm::CmpInst::ICMP_EQ;
                switch (instruction.op) {
                case Op::Ne: predicate = llvm::CmpInst::ICMP_NE; break;
                case Op::Lt: predicate = llvm::CmpInst::ICMP_SLT; break;
                case Op::Ge: predicate = llvm::CmpInst::ICMP_SGE; break;
                case Op::Gt: predicate = llvm::CmpInst::ICMP_SGT; break;
                case Op::Le: predicate = llvm::CmpInst::ICMP_SLE; break;
                default: break;
                }
                builder_.CreateCondBr(builder_.CreateICmp(predicate, left, right), blocks_[instruction.target], next);
                continue;
            }
            case Op::Halt: builder_.CreateRet(U32(0)); continue;
            default: return Fail(error, "unsupported LLVM lowering operation");
            }
            if (!next) return Fail(error, "native reader would fall off its instruction stream");
            builder_.CreateBr(next);
        }
        return true;
    }

private:
    llvm::ConstantInt* U32(uint64_t value) { return builder_.getInt32(static_cast<uint32_t>(value)); }
    llvm::ConstantInt* I64(int64_t value) { return builder_.getInt64(static_cast<uint64_t>(value)); }
    llvm::Value* Load(llvm::Type* type, llvm::Value* pointer) { return builder_.CreateLoad(type, pointer); }
    llvm::Value* FrameField(unsigned index) { return builder_.CreateStructGEP(frame_type_, frame_, index); }
    llvm::Value* ApiField(unsigned index) { return builder_.CreateStructGEP(api_type_, api_, index); }
    llvm::Value* ValueField(uint32_t reg, unsigned member) {
        auto* value = builder_.CreateInBoundsGEP(value_type_, values_, U32(reg));
        return builder_.CreateStructGEP(value_type_, value, member);
    }
    llvm::BasicBlock* Failure(NativeParcelStatus status) {
        const auto found = failures_.find(status);
        if (found != failures_.end()) return found->second;
        auto* block = llvm::BasicBlock::Create(context_, "failure." + std::to_string(static_cast<int32_t>(status)), function_);
        llvm::IRBuilder<> at(block);
        at.CreateRet(at.getInt32(static_cast<uint32_t>(status)));
        failures_[status] = block;
        return block;
    }
    void Check(llvm::Value* condition, NativeParcelStatus status) {
        auto* success = llvm::BasicBlock::Create(context_, "checked", function_);
        builder_.CreateCondBr(condition, success, Failure(status));
        builder_.SetInsertPoint(success);
    }
    llvm::Value* RequireInitialized(uint32_t reg) {
        auto* flags = Load(i32_, ValueField(reg, 2));
        Check(builder_.CreateICmpNE(builder_.CreateAnd(flags, U32(kNativeValueInitialized)), U32(0)),
              NativeParcelStatus::UninitializedValue);
        return flags;
    }
    llvm::Value* IsObject(llvm::Value* flags) {
        return builder_.CreateICmpNE(builder_.CreateAnd(flags, U32(kNativeValueObject)), U32(0));
    }
    llvm::Value* Number(uint32_t reg) {
        auto* flags = RequireInitialized(reg);
        Check(builder_.CreateNot(IsObject(flags)), NativeParcelStatus::NumericObject);
        return Load(i64_, ValueField(reg, 0));
    }
    void StoreNumber(uint32_t reg, llvm::Value* number) {
        builder_.CreateStore(number, ValueField(reg, 0));
        builder_.CreateStore(U32(UINT32_MAX), ValueField(reg, 1));
        builder_.CreateStore(U32(kNativeValueInitialized), ValueField(reg, 2));
    }

    llvm::Module& module_;
    llvm::LLVMContext& context_;
    llvm::IRBuilder<> builder_;
    const parcel_program::Program& source_;
    llvm::IntegerType* i32_ = nullptr;
    llvm::IntegerType* i64_ = nullptr;
    llvm::PointerType* pointer_ = nullptr;
    llvm::StructType* value_type_ = nullptr;
    llvm::StructType* frame_type_ = nullptr;
    llvm::StructType* api_type_ = nullptr;
    llvm::Function* function_ = nullptr;
    llvm::Value* parcel_ = nullptr;
    llvm::Value* frame_ = nullptr;
    llvm::Value* api_ = nullptr;
    llvm::Value* values_ = nullptr;
    llvm::Value* scalar_buffer_ = nullptr;
    std::vector<llvm::BasicBlock*> blocks_;
    std::map<NativeParcelStatus, llvm::BasicBlock*> failures_;
};

}  // namespace

bool LinkNativeParcelObject(const std::vector<uint8_t>& object,
                            NativeParcelProgram* program, std::string* error) {
    if (!program || object.empty()) return Fail(error, "missing native object or output metadata");
    auto linked = link_native_parcel_elf(object, program->architecture);
    if (!linked) return Fail(error, linked.error());
    NativeParcelProgram parsed = *program;
    parsed.code = std::move(linked->bytes);
    parsed.file.reset();
    parsed.module_name = std::move(linked->module_name);
    parsed.entry_offset = 0;
    if (!ValidateNativeParcelProgram(parsed, error)) return false;
    *program = std::move(parsed);
    return true;
}

bool CompileNativeParcel(const parcel_program::Program& source,
                         NativeParcelProgram* result, std::string* error) {
    if (!result) return Fail(error, "null native Parcel output");
    std::string reason;
    if (!parcel_program::ValidateProgram(source, &reason)) return Fail(error, "native input: " + reason);
    if (!NativeTargetReady()) return Fail(error, "LLVM native target initialization failed");
    const bool arm = CurrentNativeParcelArchitecture() == NativeParcelArchitecture::AArch64;
    const std::string triple = arm ? "aarch64-unknown-linux-android" : "x86_64-unknown-linux-android";
    const auto* target = llvm::TargetRegistry::lookupTarget(triple, reason);
    if (!target) return Fail(error, "LLVM target: " + reason);
    llvm::TargetOptions options;
    // No host CPU discovery: generated code must match the APK's baseline ABI.
    // x18 is Android's reserved platform register on AArch64.
    std::unique_ptr<llvm::TargetMachine> machine(target->createTargetMachine(
        triple, "generic", arm ? "+reserve-x18" : "", options, llvm::Reloc::PIC_,
        llvm::CodeModel::Small,
#if LLVM_VERSION_MAJOR >= 18
        llvm::CodeGenOptLevel::Default
#else
        llvm::CodeGenOpt::Default
#endif
    ));
    if (!machine) return Fail(error, "LLVM target machine creation failed");
    llvm::LLVMContext context;
    llvm::Module module("execapp.parcel", context);
    module.setTargetTriple(triple);
    module.setDataLayout(machine->createDataLayout());
    NativeIrBuilder builder(module, source);
    if (!builder.Build(&reason)) return Fail(error, reason);
    llvm::raw_string_ostream verification(reason);
    if (llvm::verifyModule(module, &verification)) {
        verification.flush();
        return Fail(error, "invalid generated LLVM IR: " + reason);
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
                                   )) return Fail(error, "LLVM native target cannot emit object code");
    passes.run(module);
    NativeParcelProgram compiled;
    compiled.name = source.name;
    compiled.register_count = source.register_count;
    for (const auto& instruction : source.instructions) {
        compiled.fields.push_back(instruction.field);
        if (instruction.op == Op::ReadRect && (instruction.flags & parcel_program::kCaptureRect))
            ++compiled.capture_count;
    }
    const std::vector<uint8_t> object_bytes(object.begin(), object.end());
    if (!LinkNativeParcelObject(object_bytes, &compiled, &reason)) return Fail(error, reason);
    *result = std::move(compiled);
    if (error) error->clear();
    return true;
}

bool CompileNativeParcelLayouts(const FrameworkLayouts& source,
                                NativeParcelLayouts* result, std::string* error) {
    if (!result) return Fail(error, "null native layouts output");
    if (!ValidateFrameworkLayouts(source, error)) return false;
    NativeParcelLayouts compiled;
    if (!CompileNativeParcel(source.application_info, &compiled.application_info, error) ||
        !CompileNativeParcel(source.configuration, &compiled.configuration, error) ||
        !ValidateNativeParcelLayouts(compiled, error)) return false;
    *result = std::move(compiled);
    return true;
}

}  // namespace backend::android17::os::detail
