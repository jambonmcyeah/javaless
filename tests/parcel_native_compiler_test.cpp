#include "backend/android17/os/bootstrap/parcel/parcel_native_compiler.hpp"
#include "backend/android17/os/bootstrap/native/native_elf_linker.hpp"
#include "backend/android17/os/parcel/readers/native_parcel_reader.hpp"
#include "backend/android17/os/parcel/readers/parcel_memory_reader.hpp"

#include <android/binder_parcel.h>

#include <llvm/ADT/SmallVector.h>
#include <llvm/Config/llvm-config.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/GlobalVariable.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/LegacyPassManager.h>
#include <llvm/IR/Module.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Target/TargetMachine.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <dirent.h>
#include <expected>
#include <fcntl.h>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <sys/resource.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace pp = backend::android17::os::detail::parcel_program;
namespace native = backend::android17::os::detail;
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

constexpr std::size_t elf_payload_bytes = 256 * 1024;
constexpr std::size_t elf_input_padding_bytes = 256 * 1024;
constexpr std::uint8_t elf_payload_value = 0xa5;
constexpr std::uint8_t malformed_object_value = 0;
constexpr std::size_t link_reuse_iterations = 4;
constexpr std::size_t child_descriptor_limit = 64;
constexpr std::size_t pipe_descriptor_count = 2;
constexpr rlim_t child_output_byte_limit = 16 * 1024;
constexpr unsigned child_timeout_seconds = 15;
constexpr std::size_t single_process_thread = 1;
constexpr auto resource_settle_timeout = std::chrono::milliseconds(250);
constexpr auto resource_poll_interval = std::chrono::milliseconds(1);

struct DirectoryCloser {
    void operator()(DIR* directory) const noexcept { ::closedir(directory); }
};

[[nodiscard]] std::expected<std::size_t, int> proc_entry_count(const char* path) noexcept {
    const std::unique_ptr<DIR, DirectoryCloser> directory(::opendir(path));
    if (!directory) return std::unexpected(errno);
    std::size_t count = 0;
    errno = 0;
    while (const auto* entry = ::readdir(directory.get())) {
        const std::string_view name(entry->d_name);
        if (name != "." && name != "..") ++count;
        errno = 0;
    }
    if (errno != 0) return std::unexpected(errno);
    return count;
}

struct ProcessResources {
    std::size_t descriptors;
    std::size_t threads;
    bool operator==(const ProcessResources&) const noexcept = default;
};

[[nodiscard]] std::expected<ProcessResources, int> process_resources() noexcept {
    const auto descriptors = proc_entry_count("/proc/self/fd");
    if (!descriptors) return std::unexpected(descriptors.error());
    const auto threads = proc_entry_count("/proc/self/task");
    if (!threads) return std::unexpected(threads.error());
    return ProcessResources{*descriptors, *threads};
}

[[nodiscard]] std::expected<ProcessResources, int> settled_resources(
    const ProcessResources& expected) noexcept {
    // A joined Linux thread can remain briefly visible in /proc during its
    // final kernel teardown. Bound that grace period instead of accepting a leak.
    const auto deadline = std::chrono::steady_clock::now() + resource_settle_timeout;
    for (;;) {
        auto observed = process_resources();
        if (!observed || *observed == expected || std::chrono::steady_clock::now() >= deadline)
            return observed;
        std::this_thread::sleep_for(resource_poll_interval);
    }
}

[[nodiscard]] native::NativeParcelProgram control_program() noexcept {
    native::NativeParcelProgram program;
    program.name = "Object.control";
    program.register_count = 1;
    program.fields = {"entry"};
    return program;
}

enum class LinkFailureChildStatus : int {
    complete,
    setup_failure,
    missing_resource_error,
    cleanup_failure,
    reuse_failure,
};

[[nodiscard]] LinkFailureChildStatus descriptor_exhaustion_child(
    const std::vector<std::uint8_t>& object) noexcept {
    rlimit original{};
    if (::getrlimit(RLIMIT_NOFILE, &original) != 0) return LinkFailureChildStatus::setup_failure;
    rlimit limited = original;
    limited.rlim_cur = std::min(original.rlim_cur, static_cast<rlim_t>(child_descriptor_limit));
    if (::setrlimit(RLIMIT_NOFILE, &limited) != 0) return LinkFailureChildStatus::setup_failure;
    std::array<int, child_descriptor_limit> fillers{};
    std::size_t occupied = 0;
    bool exhausted = false;
    while (occupied < fillers.size()) {
        const int descriptor = ::fcntl(STDERR_FILENO, F_DUPFD_CLOEXEC, 0);
        if (descriptor >= 0) fillers[occupied++] = descriptor;
        else if (errno != EINTR) {
            exhausted = errno == EMFILE;
            break;
        }
    }
    if (!exhausted || occupied < pipe_descriptor_count) return LinkFailureChildStatus::setup_failure;
    for (std::size_t index = 0; index < pipe_descriptor_count; ++index)
        if (::close(fillers[--occupied]) != 0) return LinkFailureChildStatus::setup_failure;

    const auto before = process_resources();
    if (!before) return LinkFailureChildStatus::setup_failure;
    // Exactly one pipe can open. Its large input cannot drain before the next
    // input is opened, so early resource failure must cancel and join a producer
    // that may be waiting for space, without requiring a consumer to appear.
    const auto failed = native::link_native_parcel_elf(object, native::CurrentNativeParcelArchitecture());
    const auto after = settled_resources(*before);
    bool closed = true;
    while (occupied != 0) closed &= ::close(fillers[--occupied]) == 0;
    if (::setrlimit(RLIMIT_NOFILE, &original) != 0) return LinkFailureChildStatus::setup_failure;
    if (failed || failed.error().empty()) return LinkFailureChildStatus::missing_resource_error;
    if (!closed || !after || *before != *after) return LinkFailureChildStatus::cleanup_failure;

    const auto recovered = native::link_native_parcel_elf(object, native::CurrentNativeParcelArchitecture());
    if (!recovered || recovered->bytes.size() <= elf_payload_bytes)
        return LinkFailureChildStatus::reuse_failure;
    return LinkFailureChildStatus::complete;
}

[[nodiscard]] LinkFailureChildStatus output_write_failure_child(
    const std::vector<std::uint8_t>& object) noexcept {
    // A small file-size limit makes splice fail with EFBIG after partial
    // progress. Ignore SIGXFSZ only in this child so the error must be handled
    // by the drain worker while LLD still has more than a pipeful to write.
    struct sigaction action {};
    action.sa_handler = SIG_IGN;
    if (::sigemptyset(&action.sa_mask) != 0 || ::sigaction(SIGXFSZ, &action, nullptr) != 0)
        return LinkFailureChildStatus::setup_failure;
    rlimit original{};
    if (::getrlimit(RLIMIT_FSIZE, &original) != 0) return LinkFailureChildStatus::setup_failure;
    rlimit limited = original;
    limited.rlim_cur = std::min(original.rlim_cur, child_output_byte_limit);
    if (::setrlimit(RLIMIT_FSIZE, &limited) != 0) return LinkFailureChildStatus::setup_failure;
    const auto before = process_resources();
    if (!before) return LinkFailureChildStatus::setup_failure;
    const auto failed = native::link_native_parcel_elf(object, native::CurrentNativeParcelArchitecture());
    const auto after = settled_resources(*before);
    if (::setrlimit(RLIMIT_FSIZE, &original) != 0) return LinkFailureChildStatus::setup_failure;
    if (failed || failed.error().find("splicing linked ELF to memfd:") == std::string::npos ||
        failed.error().find("errno=" + std::to_string(EFBIG)) == std::string::npos)
        return LinkFailureChildStatus::missing_resource_error;
    if (!after || *before != *after) return LinkFailureChildStatus::cleanup_failure;
    const auto recovered = native::link_native_parcel_elf(object, native::CurrentNativeParcelArchitecture());
    if (!recovered || recovered->bytes.size() <= elf_payload_bytes)
        return LinkFailureChildStatus::reuse_failure;
    return LinkFailureChildStatus::complete;
}

void isolated_link_failure(const std::vector<std::uint8_t>& object, const std::string& name,
    LinkFailureChildStatus (*run_child)(const std::vector<std::uint8_t>&) noexcept) noexcept {
    const auto resources = process_resources();
    Check(resources.has_value(), "can inspect resources before isolated " + name);
    if (!resources) return;
    if (resources->threads != single_process_thread) {
        std::cerr << "SKIP isolated " << name << ": the process has " << resources->threads
                  << " threads; forking a live LLVM worker pool is unsafe\n";
        return;
    }
    const pid_t child = ::fork();
    Check(child >= 0, "can isolate linker " + name);
    if (child < 0) return;
    if (child == 0) {
        // Default signals expose a premature read-end close or a stuck join,
        // without killing or hanging the rest of the suite.
        struct sigaction action {};
        action.sa_handler = SIG_DFL;
        sigset_t unblocked;
        if (::sigemptyset(&action.sa_mask) != 0 || ::sigemptyset(&unblocked) != 0 ||
            ::sigaddset(&unblocked, SIGPIPE) != 0 || ::sigaddset(&unblocked, SIGALRM) != 0 ||
            ::sigaction(SIGPIPE, &action, nullptr) != 0 ||
            ::sigaction(SIGALRM, &action, nullptr) != 0 ||
            ::sigprocmask(SIG_UNBLOCK, &unblocked, nullptr) != 0)
            ::_exit(static_cast<int>(LinkFailureChildStatus::setup_failure));
        ::alarm(child_timeout_seconds);
        ::_exit(static_cast<int>(run_child(object)));
    }
    int status = 0;
    pid_t waited;
    do { waited = ::waitpid(child, &status, 0); } while (waited < 0 && errno == EINTR);
    Check(waited == child, "isolated " + name + " child was reaped");
    if (waited != child) return;
    Check(WIFEXITED(status) && WEXITSTATUS(status) == static_cast<int>(LinkFailureChildStatus::complete),
          name + " returns without a hang/SIGPIPE, leaks no resources, and permits reuse; child status=" +
              std::to_string(status));
}

enum class ElfFixture { large, unresolved, oversized };

void elf_link_boundary() noexcept {
    // Independent object emission checks that arbitrary unresolved symbols are
    // rejected by the real linker. Direct NDK imports/PLT relocations are tested
    // by every compiled scalar reader above. A hidden initialized global keeps
    // both the input object and the linked output larger than an ordinary pipe.
    const bool initialized = !llvm::InitializeNativeTarget() && !llvm::InitializeNativeTargetAsmPrinter();
    Check(initialized, "test LLVM target initialized");
    if (!initialized) return;
    const bool arm = native::CurrentNativeParcelArchitecture() == native::NativeParcelArchitecture::AArch64;
    const std::string triple = arm ? "aarch64-unknown-linux-android" : "x86_64-unknown-linux-android";
    std::string error;
    const auto* target = llvm::TargetRegistry::lookupTarget(triple, error);
    Check(target != nullptr, "fixture target resolved");
    if (!target) return;
    std::unique_ptr<llvm::TargetMachine> machine(target->createTargetMachine(
        triple, "generic", arm ? "+reserve-x18" : "", {}, llvm::Reloc::PIC_));
    Check(machine != nullptr, "fixture target machine created");
    if (!machine) return;
    std::vector<std::uint8_t> control_object;
    const auto initial_resources = process_resources();
    Check(initial_resources.has_value(), "can inspect resources before linker boundary failures");
    for (const auto fixture : {ElfFixture::large, ElfFixture::unresolved, ElfFixture::oversized}) {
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
        if (fixture == ElfFixture::unresolved) {
            auto* external_signature = llvm::FunctionType::get(builder.getInt32Ty(), false);
            auto* external = llvm::Function::Create(external_signature, llvm::GlobalValue::ExternalLinkage,
                                                    "must_not_survive_exec", module);
            builder.CreateRet(builder.CreateCall(external));
        } else {
            const auto payload_bytes = fixture == ElfFixture::oversized
                ? native::kMaxNativeCodeBytes + elf_payload_bytes : elf_payload_bytes;
            const std::vector<std::uint8_t> payload(payload_bytes, elf_payload_value);
            auto* initializer = llvm::ConstantDataArray::get(context, payload);
            // LLVM's module owns this global. Hidden visibility keeps the test
            // data out of the dynamic export set, and initialized bytes avoid BSS.
            auto* data = new llvm::GlobalVariable(module, initializer->getType(), true,
                llvm::GlobalValue::ExternalLinkage, initializer, "link_boundary_payload");
            data->setVisibility(llvm::GlobalValue::HiddenVisibility);
            data->setSection(".rodata.link_boundary_payload");
            const auto load_byte = [&](std::size_t index) noexcept {
                auto* address = builder.CreateConstInBoundsGEP2_64(data->getValueType(), data, 0, index);
                auto* value = builder.CreateLoad(builder.getInt8Ty(), address);
                value->setVolatile(true);
                return builder.CreateZExt(value, builder.getInt32Ty());
            };
            auto* first = load_byte(0);
            auto* last = load_byte(payload_bytes - 1);
            auto* sum = builder.CreateAdd(first, last);
            builder.CreateRet(builder.CreateSub(sum, builder.getInt32(elf_payload_value + elf_payload_value)));
        }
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
        auto program = control_program();
        const std::vector<uint8_t> bytes(object.begin(), object.end());
        const bool accepted = native::LinkNativeParcelObject(bytes, &program, &error);
        if (fixture == ElfFixture::unresolved) {
            Check(!accepted && error.find("must_not_survive_exec") != std::string::npos,
                  "unknown external symbol rejected: " + error);
            Check(program.code.empty(), "failed native link publishes no partial ELF");
        } else if (fixture == ElfFixture::oversized) {
            Check(bytes.size() > native::kMaxNativeCodeBytes,
                  "oversized fixture requires more output than the ELF image limit");
            Check(!accepted && error.find("linked ELF stream exceeded its image limit") != std::string::npos,
                  "oversized output is fully drained and reports the image limit: " + error);
            Check(program.code.empty(), "oversized output publishes no partial ELF");
        } else {
            control_object = bytes;
            Check(control_object.size() > elf_payload_bytes, "real LLVM object retains the large initialized payload");
            Check(accepted && !program.code.empty(), "ordinary ELF control object linked: " + error);
            if (accepted) {
                Check(program.code.size() > elf_payload_bytes, "linked ELF output exceeds the initialized payload size");
                Check(native::validate_native_parcel_elf(program.code, program.module_name,
                      program.architecture).has_value(), "linked ELF passes pre-load validation");
                Check(!native::validate_native_parcel_elf(program.code, "incorrect.so",
                      program.architecture), "reject incorrect module identity");
                native::MappedNativeParcelProgram loaded;
                const bool loaded_ok = loaded.Load(program, &error);
                Check(loaded_ok, "large ELF protection ranges load on the current kernel: " + error);
                if (loaded_ok)
                    Check(loaded.entry() && loaded.entry()(nullptr, nullptr, nullptr) ==
                              static_cast<std::int32_t>(native::NativeParcelStatus::Complete),
                          "loaded ELF executes and reads both ends of its initialized payload");
            }
        }
    }
    const auto final_resources = initial_resources ? settled_resources(*initial_resources) : process_resources();
    Check(initial_resources && final_resources && *initial_resources == *final_resources,
          "unresolved and oversized output failures leave no descriptors or worker threads");
    pp::Program recovery{"After.failed.link", 1, {Ins(pp::Op::Halt)}};
    native::NativeParcelProgram recovered;
    Check(native::CompileNativeParcel(recovery, &recovered, &error),
          "embedded linker remains usable after an ordinary unresolved-symbol error: " + error);

    if (control_object.empty()) return;
    auto padded_object = control_object;
    padded_object.resize(padded_object.size() + elf_input_padding_bytes);
    const std::vector<std::uint8_t> malformed_object(padded_object.size(), malformed_object_value);
    const auto before = process_resources();
    Check(before.has_value(), "can count descriptors and threads before repeated native links");
    for (std::size_t iteration = 0; iteration < link_reuse_iterations; ++iteration) {
        {
            auto failed = control_program();
            error.clear();
            const bool accepted = native::LinkNativeParcelObject(malformed_object, &failed, &error);
            Check(!accepted && !error.empty(), "large malformed input produces an ordinary linker diagnostic");
            Check(failed.code.empty(), "large malformed input cannot publish a partial ELF");
        }
        {
            auto program = control_program();
            error.clear();
            const bool accepted = native::LinkNativeParcelObject(padded_object, &program, &error);
            Check(accepted, "linker accepts a padded real object after large malformed input: " + error);
            Check(accepted && program.code.size() > elf_payload_bytes,
                  "reused linker preserves the full large ELF output");
        }
        const auto after = before ? settled_resources(*before) : process_resources();
        Check(after.has_value(), "can count descriptors and threads after repeated native links");
        if (before && after) {
            Check(after->descriptors == before->descriptors, "successful and failed native links leak no descriptors");
            Check(after->threads == before->threads, "successful and failed native links leave no worker threads");
        }
    }
    isolated_link_failure(padded_object, "descriptor exhaustion", descriptor_exhaustion_child);
    isolated_link_failure(padded_object, "output splice failure", output_write_failure_child);
}
}  // namespace

int main() {
    ConditionalLayout(); LoopAndBudget(); ArithmeticAndChecks(); WireHelpers(); BooleanMarkers(); elf_link_boundary();
    backend::android17::os::detail::NativeParcelProgram unchanged;
    unchanged.name = "unchanged";
    std::string error;
    Check(!backend::android17::os::detail::CompileNativeParcel({"Invalid", 0, {}}, &unchanged, &error) && unchanged.name == "unchanged",
          "invalid input cannot publish a partial native image");
    std::cout << "LLVM native Parcel: " << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
