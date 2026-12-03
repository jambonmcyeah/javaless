#include "backend/android17/os/bootstrap/parcel/parcel_native_compiler.hpp"
#include "backend/android17/os/bootstrap/native/native_elf_linker.hpp"
#include "backend/android17/os/parcel/readers/native_parcel_reader.hpp"
#include "backend/android17/os/parcel/readers/parcel_memory_reader.hpp"

#include <android/binder_parcel.h>

#include <llvm/ADT/SmallVector.h>
#include <llvm/Config/llvm-config.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/LegacyPassManager.h>
#include <llvm/IR/Module.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Target/TargetMachine.h>

#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace pp = backend::android17::os::detail::parcel_program;
namespace {
int checks = 0;
int failures = 0;
void Check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
}
pp::Instruction Ins(pp::Op op, uint32_t dst = 0, uint32_t src = 0, uint32_t rhs = 0,
                    int64_t immediate = 0, uint32_t target = 0, uint32_t flags = 0) {
    pp::Instruction value;
    value.op = op; value.dst = dst; value.src = src; value.rhs = rhs;
    value.immediate = immediate; value.target = target; value.flags = flags;
    value.field = "Synthetic.field";
    return value;
}
void Word(std::vector<uint8_t>& bytes, int32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        bytes.push_back(static_cast<uint8_t>(static_cast<uint32_t>(value) >> (8 * i)));
}
void Wide(std::vector<uint8_t>& bytes, int64_t value) {
    for (unsigned i = 0; i < 8; ++i)
        bytes.push_back(static_cast<uint8_t>(static_cast<uint64_t>(value) >> (8 * i)));
}
void Text(std::vector<uint8_t>& bytes, const std::string& text, unsigned width = 1) {
    Word(bytes, text.size());
    for (uint8_t byte : text) { bytes.push_back(byte); if (width == 2) bytes.push_back(0); }
    for (unsigned i = 0; i < width; ++i) bytes.push_back(0);
    while (bytes.size() % 4) bytes.push_back(0);
}

void Compare(const pp::Program& source, const std::vector<std::vector<uint8_t>>& inputs,
             const pp::Limits& limits = {}) {
    backend::android17::os::detail::NativeParcelProgram code;
    std::string error;
    if (!backend::android17::os::detail::CompileNativeParcel(source, &code, &error)) {
        Check(false, source.name + " native compilation: " + error);
        return;
    }
    Check(!code.code.empty() && code.fields.size() == source.instructions.size(), "native code and diagnostics emitted");
    backend::android17::os::detail::MappedNativeParcelProgram loaded;
    if (!loaded.Load(code, &error)) {
        Check(false, "sealed executable mapping: " + error);
        return;
    }
    for (const auto& input : inputs) {
        backend::android17::os::detail::ParcelMemoryReader oracle(input);
        const std::unique_ptr<AParcel, decltype(&AParcel_delete)> actual(AParcel_create(), &AParcel_delete);
        if (!actual) { Check(false, "allocate host test Parcel"); return; }
        if (!input.empty()) Check(AParcel_unmarshal(actual.get(), input.data(), input.size()) == STATUS_OK,
                                  "populate host test Parcel");
        Check(AParcel_setDataPosition(actual.get(), 0) == STATUS_OK, "reset unmarshalled Parcel cursor");
        const auto expected = pp::RunProgram(source, oracle, limits);
        const auto observed = backend::android17::os::detail::RunNativeParcel(loaded, actual.get(), limits);
        const std::string scenario = source.name + " input_bytes=" + std::to_string(input.size());
        Check(expected.complete == observed.complete, scenario + " success/error agreement: " + observed.error);
        Check(expected.steps == observed.steps, scenario + " execution budget agreement");
        Check(oracle.position() == AParcel_getDataPosition(actual.get()) && expected.consumed_bytes == observed.consumed_bytes,
              scenario + " exact consumption including failed reads");
        Check(expected.registers.size() == observed.registers.size(), scenario + " register count");
        bool equal = expected.registers.size() == observed.registers.size();
        for (size_t i = 0; equal && i < expected.registers.size(); ++i) {
            const auto& a = expected.registers[i]; const auto& b = observed.registers[i];
            equal = a.number == b.number && a.length == b.length &&
                    a.is_object == b.is_object && a.initialized == b.initialized;
        }
        Check(equal, scenario + " all scalar/object state agrees");
        Check(oracle.has_bounds == observed.has_bounds && (!oracle.has_bounds ||
              (oracle.bounds.left == observed.bounds.left && oracle.bounds.top == observed.bounds.top &&
               oracle.bounds.right == observed.bounds.right && oracle.bounds.bottom == observed.bounds.bottom)),
              scenario + " typed bounds output agreement");
        if (!expected.complete) Check(!observed.error.empty(), scenario + " failure is diagnosed");
    }
}

void ConditionalLayout() {
    pp::Program program{"Conditional.fields", 5, {
        Ins(pp::Op::Const, 0), Ins(pp::Op::ReadI32, 1), Ins(pp::Op::Eq, 0, 1, 0, 0, 5),
        Ins(pp::Op::ReadI64, 2), Ins(pp::Op::ReadI64, 3), Ins(pp::Op::ReadI32, 4), Ins(pp::Op::Halt)}};
    std::vector<std::vector<uint8_t>> inputs;
    for (bool present : {false, true}) {
        std::vector<uint8_t> bytes;
        Word(bytes, present);
        if (present) { Wide(bytes, std::numeric_limits<int64_t>::min()); Wide(bytes, 0x123456789abcdefLL); }
        Word(bytes, -73);
        for (size_t cut = 0; cut <= bytes.size(); ++cut)
            inputs.emplace_back(bytes.begin(), bytes.begin() + cut);
    }
    Compare(program, inputs);
}

void LoopAndBudget() {
    pp::Program program{"Counted.pairs", 4, {
        Ins(pp::Op::ReadI32, 0), Ins(pp::Op::Const, 1), Ins(pp::Op::Ge, 0, 1, 0, 0, 7),
        Ins(pp::Op::ReadString16, 2), Ins(pp::Op::ReadString16, 3),
        Ins(pp::Op::AddImm, 1, 1, 0, 1), Ins(pp::Op::Jump, 0, 0, 0, 0, 2), Ins(pp::Op::Halt)}};
    std::vector<std::vector<uint8_t>> inputs;
    for (int count : {0, 1, 5}) {
        std::vector<uint8_t> bytes;
        Word(bytes, count);
        for (int i = 0; i < count; ++i) { Text(bytes, "key", 2); Text(bytes, "value", 2); }
        inputs.push_back(bytes);
    }
    Compare(program, inputs);
    pp::Limits short_budget; short_budget.max_steps = 7;
    Compare(program, inputs, short_budget);
}

void ArithmeticAndChecks() {
    pp::Program arithmetic{"Arithmetic.wrap", 9, {
        Ins(pp::Op::Const, 0, 0, 0, 0x7fffffff), Ins(pp::Op::AddImm, 1, 0, 0, 1),
        Ins(pp::Op::AndImm, 2, 1, 0, 0xffffffffLL), Ins(pp::Op::OrImm, 3, 2, 0, 7),
        Ins(pp::Op::XorImm, 4, 3, 0, 7), Ins(pp::Op::Const, 5, 0, 0, 1),
        Ins(pp::Op::Add, 6, 0, 5), Ins(pp::Op::Sub, 7, 1, 5), Ins(pp::Op::Move, 8, 7), Ins(pp::Op::Halt)}};
    Compare(arithmetic, {{}});
    for (auto branch : {pp::Op::Eq, pp::Op::Ne, pp::Op::Lt, pp::Op::Ge, pp::Op::Gt, pp::Op::Le}) {
        pp::Program program{"Signed.branch", 3, {
            Ins(pp::Op::ReadI32, 0), Ins(pp::Op::Const, 1), Ins(pp::Op::Const, 2),
            Ins(branch, 0, 0, 1, 0, 6), Ins(pp::Op::Const, 2, 0, 0, 17),
            Ins(pp::Op::Jump, 0, 0, 0, 0, 7), Ins(pp::Op::Const, 2, 0, 0, 99), Ins(pp::Op::Halt)}};
        std::vector<std::vector<uint8_t>> inputs;
        for (int32_t n : {-2147483647, -1, 0, 1, 2147483647}) {
            std::vector<uint8_t> bytes; Word(bytes, n); inputs.push_back(bytes);
        }
        Compare(program, inputs);
    }
    Compare({"Uninitialized", 1, {Ins(pp::Op::Move), Ins(pp::Op::Halt)}}, {{}});
    std::vector<uint8_t> string; Text(string, "object");
    Compare({"Object.numeric", 1, {Ins(pp::Op::ReadString8), Ins(pp::Op::AddImm), Ins(pp::Op::Halt)}}, {string});
    Compare({"Object.length", 2, {Ins(pp::Op::ReadString8), Ins(pp::Op::ArrayLength, 1), Ins(pp::Op::Halt)}},
            {string, {255,255,255,255}});
    Compare({"Object.compare", 2, {Ins(pp::Op::ReadString8), Ins(pp::Op::Const, 1, 0, 0, 2),
        Ins(pp::Op::Eq, 0, 0, 1, 0, 3), Ins(pp::Op::Halt)}}, {string});
}

void WireHelpers() {
    std::vector<uint8_t> bytes;
    Word(bytes, 1); Text(bytes, "plain");
    Word(bytes, -1);  // nullable Boolean
    Word(bytes, 1);  // Boolean
    Word(bytes, 4); Word(bytes, 0x4c444e42); Word(bytes, 0); Word(bytes, 0);  // Bundle
    Word(bytes, 0);  // empty list
    Word(bytes, 0);  // empty String8 array
    Word(bytes, 1); Text(bytes, "wide", 2);  // String16 array
    Word(bytes, 1); Text(bytes, "cert", 2);  // string set
    Word(bytes, 2); Word(bytes, -1); Word(bytes, 3);  // int array
    Word(bytes, 1); Wide(bytes, -8);  // long array
    Word(bytes, 3); bytes.insert(bytes.end(), {1,2,3,0});  // byte array
    for (int32_t value : {2, 3, 402, 803}) Word(bytes, value);
    pp::Program program{"Wire.helpers", 12, {
        Ins(pp::Op::PlainCharSequence, 0), Ins(pp::Op::NullableBoolean, 1), Ins(pp::Op::ReadBoolean, 2),
        Ins(pp::Op::Bundle, 3, 0, 0, 0, 0, pp::kBundleHasIntent), Ins(pp::Op::EmptyList, 4),
        Ins(pp::Op::ReadString8Array, 5), Ins(pp::Op::ReadString16Array, 6), Ins(pp::Op::String16Set, 7),
        Ins(pp::Op::ReadIntArray, 8), Ins(pp::Op::ReadLongArray, 9), Ins(pp::Op::ReadByteArray, 10),
        Ins(pp::Op::ReadRect, 11, 0, 0, 0, 0, pp::kCaptureRect), Ins(pp::Op::Halt)}};
    std::vector<std::vector<uint8_t>> inputs;
    for (size_t cut = 0; cut <= bytes.size(); ++cut)
        inputs.emplace_back(bytes.begin(), bytes.begin() + cut);
    Compare(program, inputs);
}

void BooleanMarkers() {
    // Direct AParcel_readInt32 must retain the reference reader's strict
    // Boolean marker semantics, including consuming an invalid marker once.
    std::vector<std::vector<uint8_t>> inputs;
    for (int32_t value : {0, 1, -1, 2, std::numeric_limits<int32_t>::min(),
                          std::numeric_limits<int32_t>::max()}) {
        std::vector<uint8_t> bytes;
        Word(bytes, value);
        inputs.push_back(std::move(bytes));
    }
    Compare({"Boolean.markers", 1, {Ins(pp::Op::ReadBoolean), Ins(pp::Op::Halt)}}, inputs);
}

void ElfLinkBoundary() {
    // Independent object emission checks that arbitrary unresolved symbols are
    // rejected by the real linker. Direct NDK imports/PLT relocations are tested
    // by every compiled scalar reader above. A constant function is a control.
    Check(!llvm::InitializeNativeTarget() && !llvm::InitializeNativeTargetAsmPrinter(), "test LLVM target initialized");
    const bool arm = backend::android17::os::detail::CurrentNativeParcelArchitecture() == backend::android17::os::detail::NativeParcelArchitecture::AArch64;
    const std::string triple = arm ? "aarch64-unknown-linux-android" : "x86_64-unknown-linux-android";
    std::string error;
    const auto* target = llvm::TargetRegistry::lookupTarget(triple, error);
    Check(target != nullptr, "fixture target resolved");
    if (!target) return;
    std::unique_ptr<llvm::TargetMachine> machine(target->createTargetMachine(
        triple, "generic", arm ? "+reserve-x18" : "", {}, llvm::Reloc::PIC_));
    for (bool external_call : {false, true}) {
        llvm::LLVMContext context;
        llvm::Module module("relocation-regression", context);
        module.setTargetTriple(triple);
        module.setDataLayout(machine->createDataLayout());
        llvm::IRBuilder<> builder(context);
        auto* signature = llvm::FunctionType::get(builder.getInt32Ty(),
            {builder.getPtrTy(), builder.getPtrTy(), builder.getPtrTy()}, false);
        auto* function = llvm::Function::Create(signature, llvm::GlobalValue::ExternalLinkage,
                                                "execapp_parcel_entry", module);
        function->setSection(".text.execapp_parcel_entry");
        function->addFnAttr(llvm::Attribute::NoUnwind);
        builder.SetInsertPoint(llvm::BasicBlock::Create(context, "entry", function));
        if (external_call) {
            auto* external_signature = llvm::FunctionType::get(builder.getInt32Ty(), false);
            auto* external = llvm::Function::Create(external_signature, llvm::GlobalValue::ExternalLinkage,
                                                    "must_not_survive_exec", module);
            builder.CreateRet(builder.CreateCall(external));
        } else builder.CreateRet(builder.getInt32(0));
        llvm::SmallVector<char, 0> object;
        llvm::raw_svector_ostream stream(object);
        llvm::legacy::PassManager passes;
        const bool unsupported = machine->addPassesToEmitFile(passes, stream, nullptr,
#if LLVM_VERSION_MAJOR >= 18
            llvm::CodeGenFileType::ObjectFile
#else
            llvm::CGFT_ObjectFile
#endif
        );
        Check(!unsupported, "object fixture emission supported");
        if (unsupported) return;
        passes.run(module);
        backend::android17::os::detail::NativeParcelProgram program;
        program.name = "Object.control";
        program.register_count = 1;
        program.fields = {"entry"};
        const std::vector<uint8_t> bytes(object.begin(), object.end());
        const bool accepted = backend::android17::os::detail::LinkNativeParcelObject(bytes, &program, &error);
        if (external_call) {
            Check(!accepted && error.find("must_not_survive_exec") != std::string::npos,
                  "unknown external symbol rejected: " + error);
            Check(program.code.empty(), "failed native link publishes no partial ELF");
        } else {
            Check(accepted && !program.code.empty(), "ordinary ELF control object linked: " + error);
            if (accepted) {
                Check(backend::android17::os::detail::validate_native_parcel_elf(program.code, program.module_name,
                      program.architecture).has_value(), "linked ELF passes pre-load validation");
                Check(!backend::android17::os::detail::validate_native_parcel_elf(program.code, "incorrect.so",
                      program.architecture), "reject incorrect module identity");
                backend::android17::os::detail::MappedNativeParcelProgram loaded;
                Check(loaded.Load(program, &error),
                      "small ELF protection ranges load on the current kernel: " + error);
            }
        }
    }
    pp::Program recovery{"After.failed.link", 1, {Ins(pp::Op::Halt)}};
    backend::android17::os::detail::NativeParcelProgram recovered;
    Check(backend::android17::os::detail::CompileNativeParcel(recovery, &recovered, &error),
          "embedded linker remains usable after an ordinary unresolved-symbol error: " + error);
}
}  // namespace

int main() {
    ConditionalLayout(); LoopAndBudget(); ArithmeticAndChecks(); WireHelpers(); BooleanMarkers(); ElfLinkBoundary();
    backend::android17::os::detail::NativeParcelProgram unchanged;
    unchanged.name = "unchanged";
    std::string error;
    Check(!backend::android17::os::detail::CompileNativeParcel({"Invalid", 0, {}}, &unchanged, &error) && unchanged.name == "unchanged",
          "invalid input cannot publish a partial native image");
    std::cout << "LLVM native Parcel: " << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
