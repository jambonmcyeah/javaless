#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct AParcel;

namespace backend::android17::os::detail {

inline constexpr uint32_t kNativeParcelAbiVersion = 2;
inline constexpr char kNativeParcelEntryName[] = "execapp_parcel_entry";
inline constexpr uint32_t kNativeValueInitialized = 1;
inline constexpr uint32_t kNativeValueObject = 2;
inline constexpr uint32_t kNativeBundleHasIntent = 1;
inline constexpr uint32_t kNativeCaptureRect = 1;
inline constexpr uint32_t kMaxNativeRegisters = 4096;
inline constexpr uint32_t kMaxNativeInstructions = 8192;
inline constexpr size_t kMaxNativeCodeBytes = 2 * 1024 * 1024;
inline constexpr size_t kMaxNativeLayoutsBytes = 8 * 1024 * 1024;

enum class NativeParcelArchitecture : uint32_t { X86_64 = 1, AArch64 = 2 };
NativeParcelArchitecture CurrentNativeParcelArchitecture();

// This ABI is private to this APK build and explicitly checked by the compiler
// and loader. The generated function never embeds a process address. It gets
// all pointers from its arguments after exec. Public AParcel imports are
// resolved by the platform ELF loader; compound helpers are passed explicitly.
struct NativeParcelValue {
    int64_t number = 0;
    int32_t length = -1;
    uint32_t flags = 0;
};
struct NativeParcelFrame {
    NativeParcelValue* values = nullptr;
    void* reader = nullptr;
    uint32_t register_count = 0;
    uint32_t steps = 0;
    uint32_t max_steps = 65536;
    uint32_t instruction = 0;
    int32_t transport_status = 0;
};

enum class NativeParcelRead : uint32_t {
    I32 = 0, I64, Boolean, String8, String16, String8Array, String16Array,
    IntArray, LongArray, ByteArray, Bundle, PlainCharSequence, EmptyList,
    NullableBoolean, String16Set, Rect, Count,
};
inline constexpr size_t kNativeParcelReadCount = static_cast<size_t>(NativeParcelRead::Count);
using NativeParcelReadFunction = int32_t (*)(NativeParcelFrame*, uint32_t destination,
                                           uint32_t flags);
struct NativeParcelApi {
    uint32_t version = kNativeParcelAbiVersion;
    uint32_t count = kNativeParcelReadCount;
    std::array<NativeParcelReadFunction, kNativeParcelReadCount> reads{};
};
using NativeParcelEntry = int32_t (*)(const AParcel*, NativeParcelFrame*, const NativeParcelApi*) noexcept;
enum class NativeParcelStatus : int32_t {
    Complete = 0, ReadFailure = -1, StepLimit = -2, UninitializedValue = -3,
    NumericObject = -4, InvalidLength = -5, ObjectComparison = -6, InvalidAbi = -7,
    InvalidBoolean = -8,
};

static_assert(sizeof(void*) == 8, "native Parcel code supports 64-bit targets only");
static_assert(sizeof(NativeParcelValue) == 16 && offsetof(NativeParcelValue, number) == 0 &&
              offsetof(NativeParcelValue, length) == 8 && offsetof(NativeParcelValue, flags) == 12);
static_assert(sizeof(NativeParcelFrame) == 40 && offsetof(NativeParcelFrame, values) == 0 &&
              offsetof(NativeParcelFrame, reader) == 8 && offsetof(NativeParcelFrame, register_count) == 16 &&
              offsetof(NativeParcelFrame, steps) == 20 && offsetof(NativeParcelFrame, max_steps) == 24 &&
              offsetof(NativeParcelFrame, instruction) == 28 &&
              offsetof(NativeParcelFrame, transport_status) == 32);
static_assert(offsetof(NativeParcelApi, reads) == 8);

struct NativeParcelProgram {
    std::string name;
    std::string module_name;
    NativeParcelArchitecture architecture = CurrentNativeParcelArchitecture();
    uint32_t abi_version = kNativeParcelAbiVersion;
    uint32_t register_count = 0;
    // Reserved in the artifact format; entrypoints are resolved by name.
    uint32_t entry_offset = 0;
    uint32_t capture_count = 0;
    std::vector<uint8_t> code;  // Complete, validated ET_DYN image.
    // Diagnostic labels only, indexed by frame.instruction. No DEX, LLVM IR,
    // Parcel bytecode, JNI references, or function pointers cross exec.
    std::vector<std::string> fields;
    // Copies deliberately share the exact sealed file validated before exec.
    // The file owner is process-local and is never encoded in the artifact.
    std::shared_ptr<const class NativeParcelFile> file;
};
struct NativeParcelLayouts {
    NativeParcelProgram application_info;
    NativeParcelProgram configuration;
};

bool ValidateNativeParcelProgram(const NativeParcelProgram&, std::string* error);
bool ValidateNativeParcelLayouts(const NativeParcelLayouts&, std::string* error);
enum class NativeParcelFileOwnership { duplicate, adopt };
[[nodiscard]] bool SealNativeParcelProgram(NativeParcelProgram*, std::string* error);
[[nodiscard]] bool AttachNativeParcelFile(NativeParcelProgram*, int fd,
                                        NativeParcelFileOwnership, std::string* error);
[[nodiscard]] bool ValidateNativeParcelFile(const NativeParcelProgram&, std::string* error);
[[nodiscard]] bool ValidateNativeParcelDescriptor(const NativeParcelProgram&, int fd,
                                                  std::string* error);
[[nodiscard]] int NativeParcelFileDescriptor(const NativeParcelProgram&) noexcept;
[[nodiscard]] bool SetNativeParcelFileInheritance(const NativeParcelLayouts&, bool inherit,
                                                 std::string* error);
bool EncodeNativeParcelLayouts(const NativeParcelLayouts&, std::vector<uint8_t>*, std::string* error);
bool DecodeNativeParcelLayouts(const uint8_t*, size_t, NativeParcelLayouts*, std::string* error);
inline bool DecodeNativeParcelLayouts(const std::vector<uint8_t>& bytes, NativeParcelLayouts* result,
                                      std::string* error) {
    return DecodeNativeParcelLayouts(bytes.data(), bytes.size(), result, error);
}

struct NativeParcelLibraryCloser {
    void operator()(void* handle) const noexcept;
};

// A complete ELF DSO is written to a memfd, sealed, and loaded by the platform
// linker. The validated file survives exec; neither an address nor a loader
// handle does. Permission denial is a named error, never a fallback to a VM.
class MappedNativeParcelProgram {
public:
    MappedNativeParcelProgram() = default;
    ~MappedNativeParcelProgram();
    MappedNativeParcelProgram(const MappedNativeParcelProgram&) = delete;
    MappedNativeParcelProgram& operator=(const MappedNativeParcelProgram&) = delete;
    MappedNativeParcelProgram(MappedNativeParcelProgram&&) noexcept;
    MappedNativeParcelProgram& operator=(MappedNativeParcelProgram&&) noexcept;
    bool Load(NativeParcelProgram program, std::string* error);
    const NativeParcelProgram& program() const { return program_; }
    NativeParcelEntry entry() const { return entry_; }
private:
    NativeParcelProgram program_;
    std::unique_ptr<void, NativeParcelLibraryCloser> library_;
    NativeParcelEntry entry_ = nullptr;
};
struct MappedNativeParcelLayouts {
    MappedNativeParcelProgram application_info;
    MappedNativeParcelProgram configuration;
};
bool InstallNativeParcelLayouts(NativeParcelLayouts layouts, std::string* error);
const MappedNativeParcelLayouts* GetNativeParcelLayouts();

}  // namespace backend::android17::os::detail
