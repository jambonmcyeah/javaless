#include "common/native_parcel.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <utility>

#if defined(__linux__)
#include <linux/memfd.h>
#endif
#ifndef F_ADD_SEALS
#define F_ADD_SEALS 1033
#define F_GET_SEALS 1034
#endif
#ifndef F_SEAL_SEAL
#define F_SEAL_SEAL 0x0001
#define F_SEAL_SHRINK 0x0002
#define F_SEAL_GROW 0x0004
#define F_SEAL_WRITE 0x0008
#endif

namespace execapp {
namespace {

constexpr std::array<uint8_t, 8> kMagic = {'A', '1', '7', 'N', 'A', 'T', 'V', 0};
constexpr uint32_t kFormatVersion = 1;
constexpr size_t kBundleHeaderSize = 32;
constexpr size_t kProgramHeaderSize = 64;
constexpr size_t kChecksumOffset = 32;
constexpr size_t kMaxLabelBytes = 256;
constexpr int kImmutableSeals = F_SEAL_SEAL | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE;
std::mutex g_install_mutex;
std::unique_ptr<const MappedNativeParcelLayouts> g_installed;
std::atomic<const MappedNativeParcelLayouts*> g_published{nullptr};

bool Fail(std::string* error, const std::string& reason) {
    if (error) *error = reason;
    return false;
}

std::string ErrnoMessage(const char* operation, int value) {
    return std::string(operation) + ": " + std::strerror(value);
}

void Put32(uint8_t* bytes, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes[i] = static_cast<uint8_t>(value >> (i * 8));
}

void Put64(uint8_t* bytes, uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) bytes[i] = static_cast<uint8_t>(value >> (i * 8));
}

uint32_t Get32(const uint8_t* bytes) {
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) value |= uint32_t{bytes[i]} << (i * 8);
    return value;
}

uint64_t Get64(const uint8_t* bytes) {
    uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i) value |= uint64_t{bytes[i]} << (i * 8);
    return value;
}

// Detect accidental artifact corruption. The inherited file's immutable seals
// establish the handoff invariant; this checksum is not an authenticity claim.
uint64_t Checksum(const uint8_t* bytes, size_t size) {
    uint64_t value = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < size; ++i) {
        if (i >= kChecksumOffset && i < kChecksumOffset + 8) continue;
        value = (value ^ bytes[i]) * UINT64_C(1099511628211);
    }
    return value;
}

bool ValidLabel(const std::string& text, bool allow_empty) {
    return (allow_empty || !text.empty()) && text.size() <= kMaxLabelBytes &&
           text.find('\0') == std::string::npos;
}

size_t EncodedSize(const NativeParcelProgram& program) {
    size_t size = kProgramHeaderSize + program.name.size() + program.code.size();
    for (const auto& field : program.fields) size += 4 + field.size();
    return size;
}

void EncodeProgram(const NativeParcelProgram& program, uint8_t* bytes, size_t size) {
    Put32(bytes, static_cast<uint32_t>(program.architecture));
    Put32(bytes + 4, program.abi_version);
    Put32(bytes + 8, program.register_count);
    Put32(bytes + 12, program.entry_offset);
    Put32(bytes + 16, program.capture_count);
    Put32(bytes + 20, static_cast<uint32_t>(program.code.size()));
    Put32(bytes + 24, static_cast<uint32_t>(program.fields.size()));
    Put32(bytes + 28, static_cast<uint32_t>(program.name.size()));
    size_t position = kProgramHeaderSize;
    std::memcpy(bytes + position, program.name.data(), program.name.size());
    position += program.name.size();
    std::memcpy(bytes + position, program.code.data(), program.code.size());
    position += program.code.size();
    for (const auto& field : program.fields) {
        Put32(bytes + position, static_cast<uint32_t>(field.size()));
        position += 4;
        if (!field.empty()) std::memcpy(bytes + position, field.data(), field.size());
        position += field.size();
    }
    Put64(bytes + kChecksumOffset, Checksum(bytes, size));
}

bool DecodeProgram(const uint8_t* bytes, size_t size, NativeParcelProgram* result, std::string* error) {
    if (size < kProgramHeaderSize || size > kMaxNativeLayoutsBytes)
        return Fail(error, "native Parcel program size is invalid");
    if (Get64(bytes + kChecksumOffset) != Checksum(bytes, size))
        return Fail(error, "native Parcel program checksum mismatch");
    if (!std::all_of(bytes + 40, bytes + kProgramHeaderSize, [](uint8_t value) { return value == 0; }))
        return Fail(error, "native Parcel program reserved bytes are nonzero");
    const uint32_t code_size = Get32(bytes + 20);
    const uint32_t fields = Get32(bytes + 24);
    const uint32_t name_size = Get32(bytes + 28);
    if (!code_size || code_size > kMaxNativeCodeBytes || !fields || fields > kMaxNativeInstructions ||
        !name_size || name_size > kMaxLabelBytes ||
        uint64_t{kProgramHeaderSize} + name_size + code_size + uint64_t{4} * fields > size)
        return Fail(error, "native Parcel program counts exceed their bounds");
    NativeParcelProgram parsed;
    parsed.architecture = static_cast<NativeParcelArchitecture>(Get32(bytes));
    parsed.abi_version = Get32(bytes + 4);
    parsed.register_count = Get32(bytes + 8);
    parsed.entry_offset = Get32(bytes + 12);
    parsed.capture_count = Get32(bytes + 16);
    size_t position = kProgramHeaderSize;
    parsed.name.assign(reinterpret_cast<const char*>(bytes + position), name_size);
    position += name_size;
    parsed.code.assign(bytes + position, bytes + position + code_size);
    position += code_size;
    parsed.fields.reserve(fields);
    for (uint32_t i = 0; i < fields; ++i) {
        if (size - position < 4) return Fail(error, "truncated native Parcel field length");
        const uint32_t length = Get32(bytes + position);
        position += 4;
        if (length > kMaxLabelBytes || length > size - position)
            return Fail(error, "truncated or oversized native Parcel field label");
        parsed.fields.emplace_back(reinterpret_cast<const char*>(bytes + position), length);
        position += length;
    }
    if (position != size) return Fail(error, "trailing bytes after native Parcel program");
    if (!ValidateNativeParcelProgram(parsed, error)) return false;
    *result = std::move(parsed);
    return true;
}

class OwnedFd {
public:
    explicit OwnedFd(int fd) : fd_(fd) {}
    ~OwnedFd() { if (fd_ >= 0) close(fd_); }
    int get() const { return fd_; }
    OwnedFd(const OwnedFd&) = delete;
    OwnedFd& operator=(const OwnedFd&) = delete;
private:
    int fd_;
};

}  // namespace

NativeParcelArchitecture CurrentNativeParcelArchitecture() {
#if defined(__aarch64__)
    return NativeParcelArchitecture::AArch64;
#elif defined(__x86_64__)
    return NativeParcelArchitecture::X86_64;
#else
#error "native Parcel code supports AArch64 and x86_64 only"
#endif
}

bool ValidateNativeParcelProgram(const NativeParcelProgram& program, std::string* error) {
    if (!ValidLabel(program.name, false)) return Fail(error, "native Parcel program name is invalid");
    if (program.architecture != NativeParcelArchitecture::X86_64 &&
        program.architecture != NativeParcelArchitecture::AArch64)
        return Fail(error, "native Parcel program architecture is unsupported");
    if (program.abi_version != kNativeParcelAbiVersion)
        return Fail(error, "native Parcel program ABI version mismatch");
    if (!program.register_count || program.register_count > kMaxNativeRegisters)
        return Fail(error, "native Parcel register count exceeds its bounds");
    if (program.code.empty() || program.code.size() > kMaxNativeCodeBytes ||
        program.entry_offset >= program.code.size())
        return Fail(error, "native Parcel code or entrypoint is outside its bounds");
    if (program.architecture == NativeParcelArchitecture::AArch64 &&
        ((program.entry_offset & 3) || (program.code.size() & 3)))
        return Fail(error, "AArch64 native Parcel code and entrypoint must be instruction aligned");
    if (program.capture_count > 1) return Fail(error, "native Parcel declares too many bounds captures");
    if (program.fields.empty() || program.fields.size() > kMaxNativeInstructions)
        return Fail(error, "native Parcel instruction label count exceeds its bounds");
    for (const auto& field : program.fields)
        if (!ValidLabel(field, true)) return Fail(error, "native Parcel field label is invalid");
    if (error) error->clear();
    return true;
}

bool ValidateNativeParcelLayouts(const NativeParcelLayouts& layouts, std::string* error) {
    if (layouts.application_info.name != "ApplicationInfo" || layouts.configuration.name != "Configuration")
        return Fail(error, "native layouts must contain ApplicationInfo and Configuration");
    if (!ValidateNativeParcelProgram(layouts.application_info, error) ||
        !ValidateNativeParcelProgram(layouts.configuration, error)) return false;
    if (layouts.application_info.architecture != layouts.configuration.architecture)
        return Fail(error, "native layout architectures differ");
    if (layouts.application_info.capture_count != 0 || layouts.configuration.capture_count != 1)
        return Fail(error, "native layouts require zero ApplicationInfo and one Configuration bounds capture");
    if (kBundleHeaderSize + EncodedSize(layouts.application_info) + EncodedSize(layouts.configuration) >
        kMaxNativeLayoutsBytes) return Fail(error, "native layouts exceed their aggregate byte limit");
    if (error) error->clear();
    return true;
}

bool EncodeNativeParcelLayouts(const NativeParcelLayouts& layouts, std::vector<uint8_t>* result,
                               std::string* error) {
    if (!result) return Fail(error, "null native layouts output");
    if (!ValidateNativeParcelLayouts(layouts, error)) return false;
    const size_t application = EncodedSize(layouts.application_info);
    const size_t configuration = EncodedSize(layouts.configuration);
    std::vector<uint8_t> bytes(kBundleHeaderSize + application + configuration, 0);
    std::copy(kMagic.begin(), kMagic.end(), bytes.begin());
    Put32(bytes.data() + 8, kFormatVersion);
    Put32(bytes.data() + 12, static_cast<uint32_t>(bytes.size()));
    Put32(bytes.data() + 16, 2);
    Put32(bytes.data() + 20, static_cast<uint32_t>(application));
    Put32(bytes.data() + 24, static_cast<uint32_t>(configuration));
    EncodeProgram(layouts.application_info, bytes.data() + kBundleHeaderSize, application);
    EncodeProgram(layouts.configuration, bytes.data() + kBundleHeaderSize + application, configuration);
    *result = std::move(bytes);
    return true;
}

bool DecodeNativeParcelLayouts(const uint8_t* bytes, size_t size, NativeParcelLayouts* result,
                               std::string* error) {
    if (!result) return Fail(error, "null native layouts decoder output");
    if (!bytes || size < kBundleHeaderSize || size > kMaxNativeLayoutsBytes)
        return Fail(error, "native layout bundle size exceeds its bounds");
    if (!std::equal(kMagic.begin(), kMagic.end(), bytes) || Get32(bytes + 8) != kFormatVersion)
        return Fail(error, "native layout magic or version mismatch");
    const uint32_t application = Get32(bytes + 20);
    const uint32_t configuration = Get32(bytes + 24);
    if (Get32(bytes + 12) != size || Get32(bytes + 16) != 2 || Get32(bytes + 28) != 0 ||
        application < kProgramHeaderSize || configuration < kProgramHeaderSize ||
        uint64_t{kBundleHeaderSize} + application + configuration != size)
        return Fail(error, "native layout bundle has invalid counts or exact boundaries");
    NativeParcelLayouts decoded;
    if (!DecodeProgram(bytes + kBundleHeaderSize, application, &decoded.application_info, error) ||
        !DecodeProgram(bytes + kBundleHeaderSize + application, configuration, &decoded.configuration, error) ||
        !ValidateNativeParcelLayouts(decoded, error)) return false;
    *result = std::move(decoded);
    return true;
}

MappedNativeParcelProgram::~MappedNativeParcelProgram() {
    if (mapping_) munmap(mapping_, mapping_size_);
}

MappedNativeParcelProgram::MappedNativeParcelProgram(MappedNativeParcelProgram&& other) noexcept
    : program_(std::move(other.program_)), mapping_(other.mapping_), mapping_size_(other.mapping_size_),
      entry_(other.entry_) {
    other.mapping_ = nullptr;
    other.mapping_size_ = 0;
    other.entry_ = nullptr;
}

MappedNativeParcelProgram& MappedNativeParcelProgram::operator=(MappedNativeParcelProgram&& other) noexcept {
    if (this == &other) return *this;
    if (mapping_) munmap(mapping_, mapping_size_);
    program_ = std::move(other.program_);
    mapping_ = other.mapping_;
    mapping_size_ = other.mapping_size_;
    entry_ = other.entry_;
    other.mapping_ = nullptr;
    other.mapping_size_ = 0;
    other.entry_ = nullptr;
    return *this;
}

bool MappedNativeParcelProgram::Load(NativeParcelProgram program, std::string* error) {
    if (mapping_) return Fail(error, "native Parcel program is already mapped");
    if (!ValidateNativeParcelProgram(program, error)) return false;
    if (program.architecture != CurrentNativeParcelArchitecture())
        return Fail(error, "native Parcel code architecture does not match this process");
#if defined(__linux__) && defined(SYS_memfd_create)
    const long page = sysconf(_SC_PAGESIZE);
    if (page <= 0 || (static_cast<unsigned long>(page) & (static_cast<unsigned long>(page) - 1)) != 0 ||
        static_cast<unsigned long>(page) > kMaxNativeCodeBytes)
        return Fail(error, "unsupported native Parcel executable mapping page size");
    const size_t page_size = static_cast<size_t>(page);
    const size_t mapped_size = (program.code.size() + page_size - 1) & ~(page_size - 1);
    OwnedFd fd(static_cast<int>(syscall(SYS_memfd_create, "execapp-native-parcel", MFD_ALLOW_SEALING | MFD_CLOEXEC)));
    if (fd.get() < 0) return Fail(error, ErrnoMessage("native Parcel memfd_create", errno));
    if (ftruncate(fd.get(), static_cast<off_t>(mapped_size)) < 0)
        return Fail(error, ErrnoMessage("sizing native Parcel code memfd", errno));
    size_t offset = 0;
    while (offset < program.code.size()) {
        const ssize_t count = pwrite(fd.get(), program.code.data() + offset, program.code.size() - offset,
                                     static_cast<off_t>(offset));
        if (count < 0) {
            if (errno == EINTR) continue;
            return Fail(error, ErrnoMessage("writing native Parcel code memfd", errno));
        }
        if (!count) return Fail(error, "writing native Parcel code made no progress");
        offset += static_cast<size_t>(count);
    }
    if (fcntl(fd.get(), F_ADD_SEALS, kImmutableSeals) < 0)
        return Fail(error, ErrnoMessage("sealing native Parcel code memfd", errno));
    const int seals = fcntl(fd.get(), F_GET_SEALS);
    if (seals < 0 || (seals & kImmutableSeals) != kImmutableSeals)
        return Fail(error, "native Parcel code memfd did not retain immutable seals");
    void* mapping = mmap(nullptr, mapped_size, PROT_READ | PROT_EXEC, MAP_PRIVATE, fd.get(), 0);
    if (mapping == MAP_FAILED)
        return Fail(error, ErrnoMessage("mapping sealed native Parcel code read/execute", errno));
    if (std::memcmp(mapping, program.code.data(), program.code.size()) != 0) {
        munmap(mapping, mapped_size);
        return Fail(error, "native Parcel executable mapping differs from validated code");
    }
    auto* begin = static_cast<char*>(mapping);
    __builtin___clear_cache(begin, begin + program.code.size());
    entry_ = reinterpret_cast<NativeParcelEntry>(begin + program.entry_offset);
    program_ = std::move(program);
    mapping_ = mapping;
    mapping_size_ = mapped_size;
    if (error) error->clear();
    return true;
#else
    return Fail(error, "native Parcel executable mappings require Linux memfd_create");
#endif
}

bool InstallNativeParcelLayouts(NativeParcelLayouts layouts, std::string* error) {
    if (!ValidateNativeParcelLayouts(layouts, error)) return false;
    std::lock_guard<std::mutex> lock(g_install_mutex);
    if (g_installed) return Fail(error, "native Parcel layouts are already installed");
    auto mapped = std::make_unique<MappedNativeParcelLayouts>();
    if (!mapped->application_info.Load(std::move(layouts.application_info), error) ||
        !mapped->configuration.Load(std::move(layouts.configuration), error)) return false;
    g_installed = std::move(mapped);
    g_published.store(g_installed.get(), std::memory_order_release);
    return true;
}

const MappedNativeParcelLayouts* GetNativeParcelLayouts() {
    return g_published.load(std::memory_order_acquire);
}

}  // namespace execapp
