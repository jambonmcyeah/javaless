#include "common/native_parcel_reader.h"
#include "common/parcel_memory_reader.h"
#include "native_parcel_fixture.h"

#include <cstdio>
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
    using namespace execapp;
    auto layouts = TestNativeParcelLayouts();
    std::string error;
    std::vector<uint8_t> encoded, roundtrip;
    Check(EncodeNativeParcelLayouts(layouts, &encoded, &error), "encode native text and labels");
    NativeParcelLayouts decoded;
    Check(DecodeNativeParcelLayouts(encoded, &decoded, &error), "decode native text and labels");
    Check(EncodeNativeParcelLayouts(decoded, &roundtrip, &error) && encoded == roundtrip,
          "native artifact roundtrip preserves all bytes and metadata");
    for (size_t index = 0; index < encoded.size(); ++index) {
        auto corrupt = encoded;
        corrupt[index] ^= 0x80;
        decoded.application_info.name = "unchanged";
        Check(!DecodeNativeParcelLayouts(corrupt, &decoded, &error), "reject every single-byte artifact corruption");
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
    invalid.code = {0xc0, 0x03, 0x5f, 0xd6}; invalid.entry_offset = 1;
    Check(!ValidateNativeParcelProgram(invalid, &error), "reject unaligned AArch64 entrypoint");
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

int32_t CountRead(execapp::NativeParcelFrame* frame, uint32_t destination, uint32_t flags) {
    ++*static_cast<int*>(frame->reader);
    frame->values[destination] = {123 + flags, -1, execapp::kNativeValueInitialized};
    return 0;
}

int32_t RejectRead(execapp::NativeParcelFrame* frame, uint32_t, uint32_t) {
    ++*static_cast<int*>(frame->reader);
    return static_cast<int32_t>(execapp::NativeParcelStatus::StepLimit);
}

bool ReadExecuteOnly(execapp::NativeParcelEntry entry) {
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
    using namespace execapp;
    std::string error;
    MappedNativeParcelProgram mapped;
    Check(mapped.Load(TestNativeReturn(), &error), "map sealed native image RX");
    if (!mapped.entry()) { std::fprintf(stderr, "%s\n", error.c_str()); return; }
    NativeParcelFrame frame;
    NativeParcelApi api;
    Check(mapped.entry()(&frame, &api) == 37, "execute native code at reconstructed entrypoint");
    Check(ReadExecuteOnly(mapped.entry()), "actual executable mapping is readable/executable and not writable");
    Check(!mapped.Load(TestNativeReturn(), &error), "mapped image cannot be replaced in place");
    MappedNativeParcelProgram moved(std::move(mapped));
    Check(!mapped.entry() && moved.entry()(&frame, &api) == 37, "move transfers mapping ownership once");
    MappedNativeParcelProgram assigned;
    Check(assigned.Load(TestNativeReturn(51), &error), "load destination before move assignment");
    assigned = std::move(moved);
    Check(!moved.entry() && assigned.entry()(&frame, &api) == 37, "move assignment replaces and owns mapping");

    auto displaced = TestNativeReturn(77);
    displaced.code.insert(displaced.code.begin(), 16, 0);
    displaced.entry_offset = 16;
    MappedNativeParcelProgram offset;
    Check(offset.Load(std::move(displaced), &error) && offset.entry()(&frame, &api) == 77,
          "entry offsets survive arbitrary new mapping addresses");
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
    Check(calls.entry()(&frame, &api) == 0 && count == 3 && frame.steps == 3,
          "native code calls only the supplied current-process function table");
    api.reads.fill(RejectRead);
    count = 0;
    Check(calls.entry()(&frame, &api) == -2 && count == 1,
          "same code observes replacement API pointers and propagates first failure");
}

void TestReader() {
    using namespace execapp;
    std::string error;
    MappedNativeParcelProgram application, configuration;
    Check(application.Load(TestNativeReader(false), &error), "load native application reader");
    Check(configuration.Load(TestNativeReader(true), &error), "load native configuration reader");
    std::vector<uint8_t> bytes;
    Word(bytes, 17); Word(bytes, 2);
    bytes.insert(bytes.end(), {'h', 'i', 0, 0}); Word(bytes, 1);
    ParcelMemoryReader reader(bytes);
    const auto result = RunNativeParcel(application, reader);
    Check(result.complete && result.consumed_bytes == 16 && result.steps == 3,
          "native function consumes actual bounded wire primitives");
    Check(result.registers.size() == 2 && result.registers[0].initialized &&
              result.registers[0].number == 1 && result.registers[1].is_object && result.registers[1].length == 2,
          "native register ABI preserves typed helper results");
    bytes[4] = 0xff; bytes[5] = 0xff; bytes[6] = 0xff; bytes[7] = 0x7f;
    ParcelMemoryReader malformed(bytes);
    const auto failed = RunNativeParcel(application, malformed);
    Check(!failed.complete && failed.error.find("ApplicationInfo.syntheticName") != std::string::npos,
          "native helper error retains exact discovered field label");
    Check(failed.consumed_bytes == 8 && failed.steps == 2,
          "native helper failure stops before later reads");
    bytes.clear();
    for (uint32_t value : {23U, 11U, 22U, 111U, 222U, 1U}) Word(bytes, value);
    ParcelMemoryReader config_reader(bytes);
    const auto config = RunNativeParcel(configuration, config_reader);
    Check(config.complete && config.consumed_bytes == 24 && config_reader.has_bounds &&
              config_reader.bounds.left == 11 && config_reader.bounds.bottom == 222,
          "native Configuration publishes a typed Rect through its current-process API");
    Check(InstallNativeParcelLayouts(TestNativeParcelLayouts(), &error), "install immutable native layouts once");
    const auto* installed = GetNativeParcelLayouts();
    Check(installed && installed->application_info.entry() && installed->configuration.entry(),
          "publish both executable mappings together");
    Check(!InstallNativeParcelLayouts(TestNativeParcelLayouts(), &error) && GetNativeParcelLayouts() == installed,
          "reinstallation cannot replace live Binder reader code");
}
}  // namespace

int main() {
    TestCodec();
    TestMappings();
    TestReader();
    std::printf("Native Parcel code: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
