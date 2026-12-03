#include "backend/android17/os/parcel/readers/native_parcel_reader.hpp"
#include "backend/android17/os/parcel/readers/ndk_parcel_reader.hpp"
#include "native_parcel_fixture.h"

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <linux/memfd.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <fstream>
#include <string>
#include <utility>

namespace {
int checks = 0;
int failures = 0;
void Check(bool condition, const char* message) {
    ++checks;
    if (!condition) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message); }
}

void Word(std::vector<uint8_t>& bytes, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes.push_back(value >> (i * 8));
}

void TestCodec() {
    using namespace backend::android17::os::detail;
    auto layouts = TestNativeParcelLayouts();
    std::string error;
    std::vector<uint8_t> encoded, roundtrip;
    Check(EncodeNativeParcelLayouts(layouts, &encoded, &error), "encode native text and labels");
    NativeParcelLayouts decoded;
    Check(DecodeNativeParcelLayouts(encoded, &decoded, &error), "decode native text and labels");
    Check(EncodeNativeParcelLayouts(decoded, &roundtrip, &error) && encoded == roundtrip,
          "native artifact roundtrip preserves all bytes and metadata");
    for (size_t index : {size_t{0}, size_t{7}, size_t{8}, size_t{12}, size_t{20}, size_t{31},
                         size_t{32}, size_t{63}, encoded.size() / 2, encoded.size() - 1}) {
        auto corrupt = encoded;
        corrupt[index] ^= 0x80;
        decoded.application_info.name = "unchanged";
        Check(!DecodeNativeParcelLayouts(corrupt, &decoded, &error), "reject header, metadata and ELF payload corruption");
        Check(decoded.application_info.name == "unchanged", "corrupt artifact publishes no partial program");
    }
    for (size_t size : {size_t{0}, size_t{1}, size_t{31}, encoded.size() - 1})
        Check(!DecodeNativeParcelLayouts(encoded.data(), size, &decoded, &error), "reject truncated native artifact");
    auto trailing = encoded;
    trailing.push_back(0);
    Check(!DecodeNativeParcelLayouts(trailing, &decoded, &error), "reject trailing native artifact bytes");
    Check(!DecodeNativeParcelLayouts(nullptr, encoded.size(), &decoded, &error), "reject null native artifact bytes");
    Check(!DecodeNativeParcelLayouts(encoded.data(), encoded.size(), nullptr, &error), "reject null native artifact output");

    auto program = TestNativeReturn();
    auto invalid = program;
    invalid.abi_version++;
    Check(!ValidateNativeParcelProgram(invalid, &error), "reject native ABI mismatch");
    invalid = program; invalid.register_count = 0;
    Check(!ValidateNativeParcelProgram(invalid, &error), "reject no native registers");
    invalid.register_count = kMaxNativeRegisters + 1;
    Check(!ValidateNativeParcelProgram(invalid, &error), "reject too many native registers");
    invalid = program; invalid.entry_offset = static_cast<uint32_t>(invalid.code.size());
    Check(!ValidateNativeParcelProgram(invalid, &error), "reject entrypoint beyond code");
    invalid = program; invalid.code.clear();
    Check(!ValidateNativeParcelProgram(invalid, &error), "reject empty native code");
    invalid.code.resize(kMaxNativeCodeBytes + 1);
    Check(!ValidateNativeParcelProgram(invalid, &error), "reject oversized native code");
    invalid = program; invalid.architecture = static_cast<NativeParcelArchitecture>(999);
    Check(!ValidateNativeParcelProgram(invalid, &error), "reject unknown native architecture");
    invalid = program; invalid.architecture = NativeParcelArchitecture::AArch64;
    invalid.entry_offset = 1;
    Check(!ValidateNativeParcelProgram(invalid, &error), "reject reserved entry offset on AArch64 too");
    invalid = program; invalid.fields.clear();
    Check(!ValidateNativeParcelProgram(invalid, &error), "reject missing instruction labels");
    invalid.fields.resize(kMaxNativeInstructions + 1);
    Check(!ValidateNativeParcelProgram(invalid, &error), "reject too many instruction labels");
    invalid = program; invalid.fields[0] = std::string("bad\0label", 9);
    Check(!ValidateNativeParcelProgram(invalid, &error), "reject embedded-NUL diagnostic label");
    invalid = program; invalid.fields[0].assign(257, 'x');
    Check(!ValidateNativeParcelProgram(invalid, &error), "reject unbounded diagnostic label");
    layouts.application_info.capture_count = 1;
    Check(!ValidateNativeParcelLayouts(layouts, &error), "ApplicationInfo cannot publish window bounds");
    layouts = TestNativeParcelLayouts(); layouts.configuration.capture_count = 0;
    Check(!ValidateNativeParcelLayouts(layouts, &error), "Configuration must declare one bounds capture");
    layouts = TestNativeParcelLayouts(); layouts.configuration.name = "wrong";
    Check(!ValidateNativeParcelLayouts(layouts, &error), "reject ambiguous native program identities");
    layouts = TestNativeParcelLayouts();
    for (auto* entry : {&layouts.application_info, &layouts.configuration}) {
        entry->code.resize(kMaxNativeCodeBytes, 0);
        entry->fields.assign(kMaxNativeInstructions, std::string(256, 'x'));
    }
    Check(!ValidateNativeParcelLayouts(layouts, &error), "enforce aggregate native bundle size bound");
}

int32_t CountRead(backend::android17::os::detail::NativeParcelFrame* frame, uint32_t destination, uint32_t flags) {
    ++*static_cast<int*>(frame->reader);
    frame->values[destination] = {123 + flags, -1, backend::android17::os::detail::kNativeValueInitialized};
    return 0;
}

int32_t RejectRead(backend::android17::os::detail::NativeParcelFrame* frame, uint32_t, uint32_t) {
    ++*static_cast<int*>(frame->reader);
    return static_cast<int32_t>(backend::android17::os::detail::NativeParcelStatus::StepLimit);
}

bool ReadExecuteOnly(backend::android17::os::detail::NativeParcelEntry entry) {
    const auto address = reinterpret_cast<uintptr_t>(entry);
    std::ifstream maps("/proc/self/maps");
    std::string line;
    while (std::getline(maps, line)) {
        unsigned long long begin = 0, end = 0;
        char flags[5]{};
        if (std::sscanf(line.c_str(), "%llx-%llx %4s", &begin, &end, flags) == 3 &&
            address >= begin && address < end)
            return flags[0] == 'r' && flags[1] == '-' && flags[2] == 'x';
    }
    return false;
}

void TestMappings() {
    using namespace backend::android17::os::detail;
    std::string error;
    MappedNativeParcelProgram mapped;
    Check(mapped.Load(TestNativeReturn(), &error), "map sealed native image RX");
    if (!mapped.entry()) { std::fprintf(stderr, "%s\n", error.c_str()); return; }
    NativeParcelFrame frame;
    NativeParcelApi api;
    Check(mapped.entry()(nullptr, &frame, &api) == 37, "execute native code at reconstructed entrypoint");
    Check(ReadExecuteOnly(mapped.entry()), "actual executable mapping is readable/executable and not writable");
    Check(!mapped.Load(TestNativeReturn(), &error), "mapped image cannot be replaced in place");
    MappedNativeParcelProgram moved(std::move(mapped));
    Check(!mapped.entry() && moved.entry()(nullptr, &frame, &api) == 37, "move transfers mapping ownership once");
    MappedNativeParcelProgram assigned;
    Check(assigned.Load(TestNativeReturn(51), &error), "load destination before move assignment");
    assigned = std::move(moved);
    Check(!moved.entry() && assigned.entry()(nullptr, &frame, &api) == 37, "move assignment replaces and owns mapping");

    auto displaced = TestNativeReturn(77);
    displaced.entry_offset = 16;
    MappedNativeParcelProgram offset;
    Check(!offset.Load(std::move(displaced), &error),
          "ELF entrypoint uses a named symbol and rejects legacy text offsets");
    auto wrong_arch = TestNativeReturn();
    wrong_arch.architecture = CurrentNativeParcelArchitecture() == NativeParcelArchitecture::AArch64
        ? NativeParcelArchitecture::X86_64 : NativeParcelArchitecture::AArch64;
    wrong_arch.code.resize(16, 0);
    MappedNativeParcelProgram rejected;
    Check(!rejected.Load(wrong_arch, &error) && error.find("architecture") != std::string::npos,
          "foreign architecture rejected before executable mapping");

    MappedNativeParcelProgram calls;
    Check(calls.Load(TestNativeReader(false), &error), "map synthetic function-table caller");
    if (!calls.entry()) return;
    std::array<NativeParcelValue, 2> values;
    int count = 0;
    frame = {values.data(), &count, 2, 0, 65536, 0};
    api.reads.fill(CountRead);
    Check(calls.entry()(nullptr, &frame, &api) == 0 && count == 3 && frame.steps == 3,
          "native code calls only the supplied current-process function table");
    api.reads.fill(RejectRead);
    count = 0;
    Check(calls.entry()(nullptr, &frame, &api) == -2 && count == 1,
          "same code observes replacement API pointers and propagates first failure");
}

void TestSealedFiles() {
    using namespace backend::android17::os::detail;
    std::string error;
    auto program = TestNativeReturn();
    Check(SealNativeParcelProgram(&program, &error), "seal a complete ELF image before loading");
    const int descriptor = NativeParcelFileDescriptor(program);
    if (descriptor < 0) { std::fprintf(stderr, "%s\n", error.c_str()); return; }
    Check((fcntl(descriptor, F_GETFD) & FD_CLOEXEC) != 0,
          "new code descriptors are close-on-exec until selected for handoff");
    const int required = F_SEAL_SEAL | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE;
    Check((fcntl(descriptor, F_GET_SEALS) & required) == required,
          "ELF files are sealed against writes, growth, shrinkage and seal changes");
    const unsigned char replacement = 0;
    Check(pwrite(descriptor, &replacement, 1, 0) == -1 && errno == EPERM,
          "kernel rejects writes after validation");
    Check(ftruncate(descriptor, static_cast<off_t>(program.code.size() + 1)) == -1 && errno == EPERM,
          "kernel rejects growing a validated ELF");

    auto duplicate = program;
    duplicate.file.reset();
    Check(AttachNativeParcelFile(&duplicate, descriptor, NativeParcelFileOwnership::duplicate, &error),
          "duplicate ownership only after validating a complete sealed image");
    const int copied_descriptor = NativeParcelFileDescriptor(duplicate);
    struct stat original{}, copied{};
    Check(copied_descriptor >= 0 && copied_descriptor != descriptor &&
          fstat(descriptor, &original) == 0 && fstat(copied_descriptor, &copied) == 0 &&
          original.st_ino == copied.st_ino && original.st_dev == copied.st_dev,
          "duplicate descriptor preserves the exact validated inode");
    auto mismatch = program;
    mismatch.file.reset();
    mismatch.code.back() ^= 1;
    Check(!AttachNativeParcelFile(&mismatch, descriptor, NativeParcelFileOwnership::duplicate, &error) &&
          !mismatch.file, "reject same-size contents that differ from the validated ELF");

    const int unsealed = static_cast<int>(syscall(SYS_memfd_create, "unsealed-elf-test", MFD_ALLOW_SEALING));
    Check(unsealed >= 0, "create test-only unsealed file");
    if (unsealed >= 0) {
        auto candidate = program;
        candidate.file.reset();
        Check(!AttachNativeParcelFile(&candidate, unsealed, NativeParcelFileOwnership::adopt, &error) &&
              fcntl(unsealed, F_GETFD) >= 0,
              "reject unsealed input without taking ownership on failure");
        (void)close(unsealed);
    }

    auto shared = program;
    program.file.reset();
    Check(fcntl(descriptor, F_GETFD) >= 0, "copied program retains its validated file owner");
    shared.file.reset();
    Check(fcntl(descriptor, F_GETFD) == -1 && errno == EBADF,
          "last shared owner closes the original file exactly once");
    duplicate.file.reset();
    Check(fcntl(copied_descriptor, F_GETFD) == -1 && errno == EBADF,
          "duplicated descriptor has independent RAII ownership");

    auto layouts = TestNativeParcelLayouts();
    Check(SealNativeParcelProgram(&layouts.application_info, &error) &&
          SealNativeParcelProgram(&layouts.configuration, &error), "seal both selected handoff files");
    Check(SetNativeParcelFileInheritance(layouts, true, &error) &&
          (fcntl(NativeParcelFileDescriptor(layouts.application_info), F_GETFD) & FD_CLOEXEC) == 0 &&
          (fcntl(NativeParcelFileDescriptor(layouts.configuration), F_GETFD) & FD_CLOEXEC) == 0,
          "only selected valid files become inheritable");
    Check(SetNativeParcelFileInheritance(layouts, false, &error) &&
          (fcntl(NativeParcelFileDescriptor(layouts.application_info), F_GETFD) & FD_CLOEXEC) != 0,
          "runtime restores close-on-exec after consuming the handoff");
    auto aliases = layouts;
    aliases.configuration.file = aliases.application_info.file;
    Check(!SetNativeParcelFileInheritance(aliases, true, &error),
          "reject aliased library descriptors before changing inheritance");
}

void TestReader() {
    using namespace backend::android17::os::detail;
    std::string error;
    MappedNativeParcelProgram application, configuration;
    Check(application.Load(TestNativeReader(false), &error), "load native application reader");
    Check(configuration.Load(TestNativeReader(true), &error), "load native configuration reader");
    std::vector<uint8_t> bytes;
    Word(bytes, 17); Word(bytes, 2);
    bytes.insert(bytes.end(), {'h', 'i', 0, 0}); Word(bytes, 1);
    AParcel reader;
    reader.bytes = bytes;
    const auto result = RunNativeParcel(application, &reader);
    Check(result.complete && result.consumed_bytes == 16 && result.steps == 3,
          "native function consumes actual bounded wire primitives");
    Check(result.registers.size() == 2 && result.registers[0].initialized &&
              result.registers[0].number == 1 && result.registers[1].is_object && result.registers[1].length == 2,
          "native register ABI preserves typed helper results");
    bytes[4] = 0xff; bytes[5] = 0xff; bytes[6] = 0xff; bytes[7] = 0x7f;
    AParcel malformed;
    malformed.bytes = bytes;
    const auto failed = RunNativeParcel(application, &malformed);
    Check(!failed.complete && failed.error.find("ApplicationInfo.syntheticName") != std::string::npos,
          "native helper error retains exact discovered field label");
    Check(failed.consumed_bytes == 8 && failed.steps == 2,
          "native helper failure stops before later reads");
    bytes.clear();
    for (uint32_t value : {23U, 11U, 22U, 111U, 222U, 1U}) Word(bytes, value);
    AParcel config_reader;
    config_reader.bytes = bytes;
    const auto config = RunNativeParcel(configuration, &config_reader);
    Check(config.complete && config.consumed_bytes == 24 && config.has_bounds &&
              config.bounds.left == 11 && config.bounds.bottom == 222,
          "native Configuration publishes a typed Rect through its current-process API");
    auto layouts = TestNativeParcelLayouts();
    Check(SealNativeParcelProgram(&layouts.application_info, &error) &&
          SealNativeParcelProgram(&layouts.configuration, &error), "seal both selected native layouts");
    Check(InstallNativeParcelLayouts(layouts, &error), "install inherited immutable native layouts once");
    const auto* installed = GetNativeParcelLayouts();
    Check(installed && installed->application_info.entry() && installed->configuration.entry(),
          "publish both executable mappings together");
    Check(!InstallNativeParcelLayouts(layouts, &error) && GetNativeParcelLayouts() == installed,
          "reinstallation cannot replace live Binder reader code");
}
}  // namespace

int main() {
    TestCodec();
    TestMappings();
    TestSealedFiles();
    TestReader();
    std::printf("Native Parcel code: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
