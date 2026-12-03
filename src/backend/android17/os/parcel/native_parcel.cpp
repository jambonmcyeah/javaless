#include "backend/android17/os/parcel/native_parcel.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <utility>

#if defined(__ANDROID__)
#include <android/dlext.h>
#endif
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

namespace backend::android17::os::detail {

class NativeParcelFile final {
public:
    explicit NativeParcelFile(int descriptor) noexcept : descriptor_(descriptor) {}
    ~NativeParcelFile() { if (descriptor_ >= 0) (void)close(descriptor_); }
    NativeParcelFile(const NativeParcelFile&) = delete;
    NativeParcelFile& operator=(const NativeParcelFile&) = delete;
    [[nodiscard]] int get() const noexcept { return descriptor_; }
private:
    int descriptor_;
};

namespace {

constexpr std::array<uint8_t, 8> kMagic = {'A', '1', '7', 'N', 'A', 'T', 'V', 0};
constexpr uint32_t kFormatVersion = 2;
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
    size_t size = kProgramHeaderSize + program.name.size() + program.module_name.size() + program.code.size();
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
    Put32(bytes + 40, static_cast<uint32_t>(program.module_name.size()));
    size_t position = kProgramHeaderSize;
    std::memcpy(bytes + position, program.name.data(), program.name.size());
    position += program.name.size();
    std::memcpy(bytes + position, program.module_name.data(), program.module_name.size());
    position += program.module_name.size();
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
    if (!std::all_of(bytes + 44, bytes + kProgramHeaderSize, [](uint8_t value) { return value == 0; }))
        return Fail(error, "native Parcel program reserved bytes are nonzero");
    const uint32_t code_size = Get32(bytes + 20);
    const uint32_t fields = Get32(bytes + 24);
    const uint32_t name_size = Get32(bytes + 28);
    const uint32_t module_size = Get32(bytes + 40);
    if (!code_size || code_size > kMaxNativeCodeBytes || !fields || fields > kMaxNativeInstructions ||
        !name_size || name_size > kMaxLabelBytes || !module_size || module_size > kMaxLabelBytes ||
        uint64_t{kProgramHeaderSize} + name_size + module_size + code_size + uint64_t{4} * fields > size)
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
    parsed.module_name.assign(reinterpret_cast<const char*>(bytes + position), module_size);
    position += module_size;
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
    explicit OwnedFd(int fd) noexcept : fd_(fd) {}
    ~OwnedFd() { if (fd_ >= 0) close(fd_); }
    int get() const { return fd_; }
    int release() noexcept { return std::exchange(fd_, -1); }
    OwnedFd(const OwnedFd&) = delete;
    OwnedFd& operator=(const OwnedFd&) = delete;
private:
    int fd_;
};

bool ValidateFile(int fd, const NativeParcelProgram& program, std::string* error) {
    if (fd < 0) return Fail(error, "native Parcel library descriptor is missing");
    // Establish immutability before inspecting the file size or contents.
    const int seals = fcntl(fd, F_GET_SEALS);
    if (seals < 0 || (seals & kImmutableSeals) != kImmutableSeals)
        return Fail(error, "native Parcel library requires an immutable sealed memfd");
    struct stat status {};
    if (fstat(fd, &status) < 0) return Fail(error, ErrnoMessage("stat native Parcel library", errno));
    if (!S_ISREG(status.st_mode) || status.st_size < 0 ||
        static_cast<uint64_t>(status.st_size) != program.code.size())
        return Fail(error, "native Parcel library size differs from its validated artifact");
    std::array<uint8_t, 16 * 1024> buffer{};
    size_t position = 0;
    while (position < program.code.size()) {
        const size_t requested = std::min(buffer.size(), program.code.size() - position);
        const ssize_t count = pread(fd, buffer.data(), requested, static_cast<off_t>(position));
        if (count < 0) {
            if (errno == EINTR) continue;
            return Fail(error, ErrnoMessage("reading sealed native Parcel library", errno));
        }
        if (count == 0) return Fail(error, "sealed native Parcel library ended before its artifact");
        if (std::memcmp(buffer.data(), program.code.data() + position, static_cast<size_t>(count)) != 0)
            return Fail(error, "sealed native Parcel library differs from its validated artifact");
        position += static_cast<size_t>(count);
    }
    return true;
}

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
    if (!ValidLabel(program.module_name, false) || program.module_name.size() > 249 ||
        program.module_name.find('/') != std::string::npos ||
        program.module_name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") != std::string::npos ||
        !program.module_name.ends_with(".so"))
        return Fail(error, "native Parcel module name is invalid");
    if (program.architecture != NativeParcelArchitecture::X86_64 &&
        program.architecture != NativeParcelArchitecture::AArch64)
        return Fail(error, "native Parcel program architecture is unsupported");
    if (program.abi_version != kNativeParcelAbiVersion)
        return Fail(error, "native Parcel program ABI version mismatch");
    if (!program.register_count || program.register_count > kMaxNativeRegisters)
        return Fail(error, "native Parcel register count exceeds its bounds");
    if (program.code.empty() || program.code.size() > kMaxNativeCodeBytes || program.entry_offset != 0)
        return Fail(error, "native Parcel ELF size or reserved entry offset is invalid");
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

int NativeParcelFileDescriptor(const NativeParcelProgram& program) noexcept {
    return program.file ? program.file->get() : -1;
}

bool ValidateNativeParcelFile(const NativeParcelProgram& program, std::string* error) {
    return ValidateNativeParcelDescriptor(program, NativeParcelFileDescriptor(program), error);
}

bool ValidateNativeParcelDescriptor(const NativeParcelProgram& program, int descriptor,
                                    std::string* error) {
    return ValidateNativeParcelProgram(program, error) && ValidateFile(descriptor, program, error);
}

bool AttachNativeParcelFile(NativeParcelProgram* program, int descriptor,
                            NativeParcelFileOwnership ownership, std::string* error) {
    if (!program || program->file) return Fail(error, "native Parcel file attachment requires an unbound program");
    if (!ValidateNativeParcelProgram(*program, error) || !ValidateFile(descriptor, *program, error)) return false;
    if (ownership == NativeParcelFileOwnership::adopt) {
        // Ownership transfers only after every bounded verification has passed.
        auto file = std::make_shared<NativeParcelFile>(descriptor);
        program->file = std::move(file);
    } else {
        OwnedFd copy(fcntl(descriptor, F_DUPFD_CLOEXEC, 0));
        if (copy.get() < 0) return Fail(error, ErrnoMessage("duplicating native Parcel library", errno));
        auto file = std::make_shared<NativeParcelFile>(copy.get());
        (void)copy.release();
        program->file = std::move(file);
    }
    if (error) error->clear();
    return true;
}

bool SealNativeParcelProgram(NativeParcelProgram* program, std::string* error) {
    if (!program) return Fail(error, "native Parcel sealing requires an output program");
    if (!ValidateNativeParcelProgram(*program, error)) return false;
    if (program->file) return ValidateNativeParcelFile(*program, error);
#if defined(__linux__) && defined(SYS_memfd_create)
    OwnedFd descriptor(static_cast<int>(syscall(SYS_memfd_create, program->module_name.c_str(),
                                              MFD_ALLOW_SEALING | MFD_CLOEXEC)));
    if (descriptor.get() < 0) return Fail(error, ErrnoMessage("native Parcel memfd_create", errno));
    if (ftruncate(descriptor.get(), static_cast<off_t>(program->code.size())) < 0)
        return Fail(error, ErrnoMessage("sizing native Parcel library", errno));
    size_t offset = 0;
    while (offset < program->code.size()) {
        const ssize_t count = pwrite(descriptor.get(), program->code.data() + offset,
                                     program->code.size() - offset, static_cast<off_t>(offset));
        if (count < 0) {
            if (errno == EINTR) continue;
            return Fail(error, ErrnoMessage("writing native Parcel library", errno));
        }
        if (!count) return Fail(error, "writing native Parcel library made no progress");
        offset += static_cast<size_t>(count);
    }
    if (fcntl(descriptor.get(), F_ADD_SEALS, kImmutableSeals) < 0)
        return Fail(error, ErrnoMessage("sealing native Parcel library", errno));
    if (!AttachNativeParcelFile(program, descriptor.get(), NativeParcelFileOwnership::adopt, error)) return false;
    (void)descriptor.release();
    return true;
#else
    return Fail(error, "native Parcel libraries require Linux memfd_create");
#endif
}

bool SetNativeParcelFileInheritance(const NativeParcelLayouts& layouts, bool inherit,
                                   std::string* error) {
    if (!ValidateNativeParcelLayouts(layouts, error) ||
        !ValidateNativeParcelFile(layouts.application_info, error) ||
        !ValidateNativeParcelFile(layouts.configuration, error)) return false;
    const std::array descriptors{NativeParcelFileDescriptor(layouts.application_info),
                                 NativeParcelFileDescriptor(layouts.configuration)};
    if (descriptors[0] == descriptors[1]) return Fail(error, "native Parcel libraries share one descriptor");
    std::array<int, 2> original{};
    for (size_t i = 0; i < descriptors.size(); ++i) {
        original[i] = fcntl(descriptors[i], F_GETFD);
        if (original[i] < 0) return Fail(error, ErrnoMessage("reading native Parcel descriptor flags", errno));
    }
    for (size_t i = 0; i < descriptors.size(); ++i) {
        const int flags = inherit ? (original[i] & ~FD_CLOEXEC) : (original[i] | FD_CLOEXEC);
        if (fcntl(descriptors[i], F_SETFD, flags) < 0) {
            const int failure = errno;
            for (size_t j = 0; j < i; ++j) (void)fcntl(descriptors[j], F_SETFD, original[j]);
            return Fail(error, ErrnoMessage("setting native Parcel descriptor inheritance", failure));
        }
    }
    if (error) error->clear();
    return true;
}

void NativeParcelLibraryCloser::operator()(void* handle) const noexcept {
    if (handle) (void)dlclose(handle);
}

MappedNativeParcelProgram::~MappedNativeParcelProgram() = default;

MappedNativeParcelProgram::MappedNativeParcelProgram(MappedNativeParcelProgram&& other) noexcept
    : program_(std::move(other.program_)), library_(std::move(other.library_)),
      entry_(std::exchange(other.entry_, nullptr)) {}

MappedNativeParcelProgram& MappedNativeParcelProgram::operator=(MappedNativeParcelProgram&& other) noexcept {
    if (this == &other) return *this;
    // Unload the old image before its descriptor owner can disappear.
    library_ = std::move(other.library_);
    program_ = std::move(other.program_);
    entry_ = std::exchange(other.entry_, nullptr);
    return *this;
}

bool MappedNativeParcelProgram::Load(NativeParcelProgram program, std::string* error) {
    if (library_) return Fail(error, "native Parcel library is already loaded");
    if (!ValidateNativeParcelProgram(program, error)) return false;
    if (program.architecture != CurrentNativeParcelArchitecture())
        return Fail(error, "native Parcel library architecture does not match this process");
    if (!SealNativeParcelProgram(&program, error)) return false;
    const int descriptor = NativeParcelFileDescriptor(program);
    (void)dlerror();
#if defined(__ANDROID__)
    android_dlextinfo extension{};
    extension.flags = ANDROID_DLEXT_USE_LIBRARY_FD;
    extension.library_fd = descriptor;
    std::unique_ptr<void, NativeParcelLibraryCloser> library(
        android_dlopen_ext(program.module_name.c_str(), RTLD_NOW | RTLD_LOCAL, &extension));
#else
    // The owned descriptor remains open while the loader handle exists, so
    // another module cannot reuse this /proc path during its loaded lifetime.
    const std::string path = "/proc/self/fd/" + std::to_string(descriptor);
    std::unique_ptr<void, NativeParcelLibraryCloser> library(dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL));
#endif
    if (!library) {
        const char* detail = dlerror();
        return Fail(error, "loading sealed native Parcel library " + program.module_name + ": " +
                           (detail ? detail : "platform loader returned no error detail"));
    }
    (void)dlerror();
    void* symbol = dlsym(library.get(), kNativeParcelEntryName);
    const char* detail = dlerror();
    if (detail || !symbol)
        return Fail(error, "resolving native Parcel entrypoint: " +
                           std::string(detail ? detail : "entrypoint is null"));
    entry_ = reinterpret_cast<NativeParcelEntry>(symbol);
    program_ = std::move(program);
    library_ = std::move(library);
    if (error) error->clear();
    return true;
}

bool InstallNativeParcelLayouts(NativeParcelLayouts layouts, std::string* error) {
    if (!ValidateNativeParcelLayouts(layouts, error) ||
        !ValidateNativeParcelFile(layouts.application_info, error) ||
        !ValidateNativeParcelFile(layouts.configuration, error)) return false;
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

}  // namespace backend::android17::os::detail
