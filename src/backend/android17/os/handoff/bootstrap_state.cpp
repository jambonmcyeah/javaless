#include "backend/android17/os/handoff/bootstrap_state.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <climits>
#include <cstring>
#include <elf.h>
#include <fcntl.h>
#include <limits>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <utility>

#if defined(__linux__)
#include <linux/memfd.h>
#endif

// These are Linux UAPI values. Some host libc header configurations hide them.
#ifndef F_ADD_SEALS
#define F_ADD_SEALS 1033
#endif
#ifndef F_GET_SEALS
#define F_GET_SEALS 1034
#endif
#ifndef F_SEAL_SEAL
#define F_SEAL_SEAL 0x0001
#define F_SEAL_SHRINK 0x0002
#define F_SEAL_GROW 0x0004
#define F_SEAL_WRITE 0x0008
#endif

namespace backend::android17::os::detail {
namespace {

constexpr std::array<uint8_t, 8> kMagic = {'A', '1', '7', 'E', 'X', 'E', 'C', 0};
constexpr uint32_t kVersion = 6;
constexpr std::size_t kFdOffset = 40;
constexpr std::size_t kBuildIdOffset = 104;
constexpr std::size_t kReservedOffset = 360;
constexpr std::size_t kProtocolIdsOffset = 384;
constexpr std::size_t kLayoutHeaderOffset = 368;
constexpr std::size_t kNativeFileOffset = 496;
constexpr std::size_t kCodecSizeOffset = 504;
constexpr std::size_t kCodecFileOffset = 508;
static_assert(kProtocolIdsOffset + 4 * kFrameworkMethodCount <= kNativeFileOffset);
static_assert(kNativeFileOffset + 8 == kCodecSizeOffset);
static_assert(kCodecFileOffset + 4 == kHandoffSize);
constexpr const char* kWrapperClass = "com.android.internal.os.WrapperInit";
constexpr const char* kActivityThreadClass = "android.app.ActivityThread";
constexpr const char* kHandoffArgument = "--handoff-fd=";

bool Fail(std::string* error, const std::string& message) noexcept {
    if (error != nullptr) *error = message;
    return false;
}

std::string ErrnoMessage(const char* operation, int saved_errno) noexcept {
    return std::string(operation) + ": " + std::strerror(saved_errno);
}

bool ParseDecimal(const char* value, uint64_t maximum, uint64_t* result) noexcept {
    if (value == nullptr || *value == '\0') return false;
    uint64_t parsed = 0;
    for (const char* p = value; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9') return false;
        const auto digit = static_cast<uint64_t>(*p - '0');
        if (digit > maximum || parsed > (maximum - digit) / 10) return false;
        parsed = parsed * 10 + digit;
    }
    *result = parsed;
    return true;
}

void Put32(uint8_t* output, uint32_t value) noexcept {
    for (unsigned int i = 0; i < 4; ++i) {
        output[i] = static_cast<uint8_t>(value >> (8 * i));
    }
}

void Put64(uint8_t* output, uint64_t value) noexcept {
    for (unsigned int i = 0; i < 8; ++i) {
        output[i] = static_cast<uint8_t>(value >> (8 * i));
    }
}

uint32_t Get32(const uint8_t* input) noexcept {
    uint32_t value = 0;
    for (unsigned int i = 0; i < 4; ++i) {
        value |= static_cast<uint32_t>(input[i]) << (8 * i);
    }
    return value;
}

uint64_t Get64(const uint8_t* input) noexcept {
    uint64_t value = 0;
    for (unsigned int i = 0; i < 8; ++i) {
        value |= static_cast<uint64_t>(input[i]) << (8 * i);
    }
    return value;
}

bool ValidateState(const BootstrapState& state, std::string* error) noexcept {
    if (state.pid <= 0) return Fail(error, "handoff PID must be positive");
    if (state.uid < 0) return Fail(error, "handoff UID must not be negative");
    if (state.start_seq <= 0) {
        return Fail(error, "handoff start sequence must be the positive framework value");
    }
    if (state.binder_keepalive_fds.empty() ||
        state.binder_keepalive_fds.size() > kMaxBinderKeepaliveFds) {
        return Fail(error, "handoff must contain between 1 and 16 Binder keepalive FDs");
    }
    for (std::size_t i = 0; i < state.binder_keepalive_fds.size(); ++i) {
        const int fd = state.binder_keepalive_fds[i];
        if (fd < 0) return Fail(error, "handoff contains a negative keepalive FD");
        if (std::find(state.binder_keepalive_fds.begin(),
                      state.binder_keepalive_fds.begin() + i, fd) !=
            state.binder_keepalive_fds.begin() + i) {
            return Fail(error, "handoff contains a duplicate keepalive FD");
        }
    }
    if (state.build_id.size() > kMaxBuildIdBytes ||
        state.build_id.find('\0') != std::string::npos) {
        return Fail(error, "handoff build ID is too long or contains a NUL byte");
    }
    if (!ValidateFrameworkTransactions(state.framework_transactions, error)) return false;
    if (!ValidateNativeParcelLayouts(state.framework_layouts, error)) return false;
    if (state.framework_layouts.application_info.architecture != CurrentNativeParcelArchitecture())
        return Fail(error, "handoff native code architecture does not match this process");
    const auto codec = validate_codec_artifact(state.rect_codec);
    if (!codec) return Fail(error, "generated Rect artifact: " + codec.error().message);
    const auto codec_machine = CurrentNativeParcelArchitecture() == NativeParcelArchitecture::AArch64
        ? EM_AARCH64 : EM_X86_64;
    if (state.rect_codec.elf_machine != codec_machine)
        return Fail(error, "handoff generated Rect architecture does not match this process");
    return true;
}

bool PwriteAll(int fd, const uint8_t* bytes, std::size_t size, std::string* error) noexcept {
    std::size_t offset = 0;
    while (offset < size) {
        const ssize_t written =
            pwrite(fd, bytes + offset, size - offset, static_cast<off_t>(offset));
        if (written < 0) {
            if (errno == EINTR) continue;
            return Fail(error, ErrnoMessage("writing handoff", errno));
        }
        if (written == 0) return Fail(error, "writing handoff made no progress");
        offset += static_cast<std::size_t>(written);
    }
    return true;
}

bool ReadMappedRecord(int fd, uint8_t* bytes, std::size_t size, std::string* error) noexcept {
    // The bootstrap seals the memfd before exec. Copy bounded metadata and
    // native image bytes from a read-only view; no mapped pointer escapes.
    void* mapping = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (mapping == MAP_FAILED) return Fail(error, ErrnoMessage("mapping handoff", errno));
    std::memcpy(bytes, mapping, size);
    if (munmap(mapping, size) < 0) return Fail(error, ErrnoMessage("unmapping handoff", errno));
    return true;
}

bool IsZero(const uint8_t* begin, const uint8_t* end) noexcept {
    return std::all_of(begin, end, [](uint8_t byte) noexcept { return byte == 0; });
}

class OwnedHandoffFd final {
public:
    explicit OwnedHandoffFd(int descriptor) noexcept : descriptor_(descriptor) {}
    ~OwnedHandoffFd() noexcept { if (descriptor_ >= 0) (void)close(descriptor_); }
    OwnedHandoffFd(const OwnedHandoffFd&) = delete;
    OwnedHandoffFd& operator=(const OwnedHandoffFd&) = delete;
    [[nodiscard]] int get() const noexcept { return descriptor_; }
    [[nodiscard]] int release() noexcept { return std::exchange(descriptor_, -1); }
private:
    int descriptor_;
};

}  // namespace

bool WriteHandoff(int fd, const BootstrapState& state, std::string* error) noexcept {
    if (fd < 0) return Fail(error, "handoff FD is negative");
    if (!ValidateState(state, error)) return false;
    if (!ValidateNativeParcelFile(state.framework_layouts.application_info, error) ||
        !ValidateNativeParcelFile(state.framework_layouts.configuration, error)) return false;
    const auto codec_file = validate_codec_descriptor(state.rect_codec, state.rect_codec_file->descriptor());
    if (!codec_file) return Fail(error, "generated Rect descriptor: " + codec_file.error().message);
    const std::array code_fds{NativeParcelFileDescriptor(state.framework_layouts.application_info),
                             NativeParcelFileDescriptor(state.framework_layouts.configuration),
                             state.rect_codec_file->descriptor()};
    if (code_fds[0] == code_fds[1] || code_fds[0] == code_fds[2] || code_fds[1] == code_fds[2])
        return Fail(error, "handoff native libraries share one descriptor");
    for (int code_fd : code_fds) {
        if (code_fd == fd || std::find(state.binder_keepalive_fds.begin(), state.binder_keepalive_fds.end(), code_fd) !=
                              state.binder_keepalive_fds.end())
            return Fail(error, "handoff native library descriptor aliases another handoff resource");
    }

    std::vector<uint8_t> layouts;
    if (!EncodeNativeParcelLayouts(state.framework_layouts, &layouts, error)) return false;
    if (layouts.empty() || layouts.size() > kMaxNativeLayoutsBytes) {
        return Fail(error, "native framework layouts exceed the handoff payload limit");
    }
    auto codec = encode_codec_artifact(state.rect_codec);
    if (!codec) return Fail(error, "generated Rect handoff: " + codec.error().message);
    std::vector<uint8_t> record(kHandoffSize + layouts.size() + codec->size(), 0);
    std::copy(kMagic.begin(), kMagic.end(), record.begin());
    Put32(record.data() + 8, kVersion);
    Put32(record.data() + 12, static_cast<uint32_t>(record.size()));
    Put32(record.data() + 16, static_cast<uint32_t>(state.pid));
    Put32(record.data() + 20, static_cast<uint32_t>(state.uid));
    Put64(record.data() + 24, static_cast<uint64_t>(state.start_seq));
    Put32(record.data() + 32, static_cast<uint32_t>(state.binder_keepalive_fds.size()));
    Put32(record.data() + 36, static_cast<uint32_t>(state.build_id.size()));
    for (std::size_t i = 0; i < state.binder_keepalive_fds.size(); ++i) {
        Put32(record.data() + kFdOffset + 4 * i,
              static_cast<uint32_t>(state.binder_keepalive_fds[i]));
    }
    std::copy(state.build_id.begin(), state.build_id.end(),
              record.begin() + kBuildIdOffset);
    Put32(record.data() + kReservedOffset, kFrameworkProtocolSchemaVersion);
    Put32(record.data() + kReservedOffset + 4, static_cast<uint32_t>(kFrameworkMethodCount));
    Put32(record.data() + kLayoutHeaderOffset, 2);  // Sealed ELF bundle schema version.
    Put32(record.data() + kLayoutHeaderOffset + 4, static_cast<uint32_t>(kHandoffSize));
    Put32(record.data() + kLayoutHeaderOffset + 8, static_cast<uint32_t>(layouts.size()));
    Put32(record.data() + kLayoutHeaderOffset + 12, 2);  // Exactly two native reader images.
    for (std::size_t i = 0; i < kFrameworkMethodCount; ++i) {
        Put32(record.data() + kProtocolIdsOffset + 4 * i, state.framework_transactions[i]);
    }
    for (size_t i = 0; i < 2; ++i)
        Put32(record.data() + kNativeFileOffset + 4 * i, static_cast<uint32_t>(code_fds[i]));
    Put32(record.data() + kCodecSizeOffset, static_cast<uint32_t>(codec->size()));
    Put32(record.data() + kCodecFileOffset, static_cast<uint32_t>(code_fds[2]));
    std::copy(layouts.begin(), layouts.end(), record.begin() + kHandoffSize);
    std::copy(codec->begin(), codec->end(), record.begin() + kHandoffSize + layouts.size());

    if (ftruncate(fd, static_cast<off_t>(record.size())) < 0) {
        return Fail(error, ErrnoMessage("sizing handoff", errno));
    }
    return PwriteAll(fd, record.data(), record.size(), error);
}

namespace {

bool ReadHandoffRecord(int fd, BootstrapState* state, std::string* error,
                       NativeParcelFileOwnership ownership, bool live_launch) noexcept {
    if (state == nullptr) return Fail(error, "null handoff output");
    // Establish immutability before reading the size, so no concurrent writer
    // can change the file between fstat and its read-only mapping.
    constexpr int required_seals = F_SEAL_SEAL | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE;
    const int seals = fcntl(fd, F_GET_SEALS);
    if (seals < 0 || (seals & required_seals) != required_seals) {
        return Fail(error, "handoff read requires an immutable sealed memfd");
    }
    struct stat status {};
    if (fstat(fd, &status) < 0) {
        return Fail(error, ErrnoMessage("stat handoff", errno));
    }
    if (!S_ISREG(status.st_mode) || status.st_size <= static_cast<off_t>(kHandoffSize) ||
        status.st_size > static_cast<off_t>(kMaxHandoffSize)) {
        return Fail(error, "handoff must contain a 512-byte header and bounded native-code payload");
    }
    std::vector<uint8_t> record(static_cast<size_t>(status.st_size));
    if (!ReadMappedRecord(fd, record.data(), record.size(), error)) return false;
    if (!std::equal(kMagic.begin(), kMagic.end(), record.begin())) {
        return Fail(error, "handoff magic does not match");
    }
    if (Get32(record.data() + 8) != kVersion ||
        Get32(record.data() + 12) != record.size()) {
        return Fail(error, "unsupported handoff version or size");
    }
    if (Get32(record.data() + kReservedOffset) != kFrameworkProtocolSchemaVersion ||
        Get32(record.data() + kReservedOffset + 4) != kFrameworkMethodCount) {
        return Fail(error, "unsupported framework transaction schema or count");
    }
    const uint32_t layout_size = Get32(record.data() + kLayoutHeaderOffset + 8);
    const uint32_t codec_size = Get32(record.data() + kCodecSizeOffset);
    if (Get32(record.data() + kLayoutHeaderOffset) != 2 ||
        Get32(record.data() + kLayoutHeaderOffset + 4) != kHandoffSize ||
        Get32(record.data() + kLayoutHeaderOffset + 12) != 2 ||
        layout_size == 0 || layout_size > kMaxNativeLayoutsBytes ||
        codec_size == 0 || codec_size > max_codec_artifact_bytes ||
        uint64_t{kHandoffSize} + layout_size + codec_size != record.size()) {
        return Fail(error, "unsupported layout schema, count, offset, or exact payload size");
    }

    const uint32_t pid = Get32(record.data() + 16);
    const uint32_t uid = Get32(record.data() + 20);
    const uint64_t seq = Get64(record.data() + 24);
    const uint32_t fd_count = Get32(record.data() + 32);
    const uint32_t build_length = Get32(record.data() + 36);
    if (pid > static_cast<uint32_t>(INT32_MAX) ||
        uid > static_cast<uint32_t>(INT32_MAX) ||
        seq > static_cast<uint64_t>(INT64_MAX)) {
        return Fail(error, "handoff identity or sequence exceeds its signed range");
    }
    if (fd_count > kMaxBinderKeepaliveFds || build_length > kMaxBuildIdBytes) {
        return Fail(error, "handoff FD count or build ID length exceeds its limit");
    }
    if (!IsZero(record.data() + kFdOffset + 4 * fd_count,
                record.data() + kBuildIdOffset) ||
        !IsZero(record.data() + kBuildIdOffset + build_length,
                record.data() + kReservedOffset) ||
        !IsZero(record.data() + kProtocolIdsOffset + 4 * kFrameworkMethodCount,
                record.data() + kNativeFileOffset)) {
        return Fail(error, "handoff padding or reserved fields are not zero");
    }

    BootstrapState parsed;
    parsed.pid = static_cast<int32_t>(pid);
    parsed.uid = static_cast<int32_t>(uid);
    parsed.start_seq = static_cast<int64_t>(seq);
    for (uint32_t i = 0; i < fd_count; ++i) {
        const uint32_t fd = Get32(record.data() + kFdOffset + 4 * i);
        if (fd > static_cast<uint32_t>(INT_MAX)) {
            return Fail(error, "handoff FD exceeds the descriptor range");
        }
        parsed.binder_keepalive_fds.push_back(static_cast<int>(fd));
    }
    parsed.build_id.assign(reinterpret_cast<const char*>(record.data() + kBuildIdOffset),
                           build_length);
    for (std::size_t i = 0; i < kFrameworkMethodCount; ++i) {
        parsed.framework_transactions[i] = Get32(record.data() + kProtocolIdsOffset + 4 * i);
    }
    if (!DecodeNativeParcelLayouts(record.data() + kHandoffSize, layout_size,
                                  &parsed.framework_layouts, error)) return false;
    auto codec = decode_codec_artifact(std::span{record.data() + kHandoffSize + layout_size, codec_size});
    if (!codec) return Fail(error, "generated Rect handoff: " + codec.error().message);
    parsed.rect_codec = std::move(*codec);
    if (!ValidateState(parsed, error)) return false;
    // Live launch checks must run before ownership transfers. A wrong process
    // identity or missing Binder keepalive must leave every inherited native
    // file with its original owner, just like malformed artifact metadata.
    if (live_launch) {
        if (parsed.pid != getpid() || static_cast<uid_t>(parsed.uid) != getuid())
            return Fail(error, "handoff PID/UID do not match this process; same-PID exec is required");
        for (int keepalive : parsed.binder_keepalive_fds) {
            if (keepalive == fd) return Fail(error, "handoff FD cannot also be a Binder keepalive FD");
            if (fcntl(keepalive, F_GETFD) < 0)
                return Fail(error, ErrnoMessage("inherited Binder keepalive FD is not open", errno));
        }
    }
    const std::array<uint32_t, 3> encoded_fds{Get32(record.data() + kNativeFileOffset),
                                            Get32(record.data() + kNativeFileOffset + 4),
                                            Get32(record.data() + kCodecFileOffset)};
    if (encoded_fds[0] == encoded_fds[1] || encoded_fds[0] == encoded_fds[2] || encoded_fds[1] == encoded_fds[2])
        return Fail(error, "handoff native libraries share one descriptor");
    for (uint32_t code_fd : encoded_fds) {
        if (code_fd > static_cast<uint32_t>(INT_MAX) || static_cast<int>(code_fd) == fd ||
            std::find(parsed.binder_keepalive_fds.begin(), parsed.binder_keepalive_fds.end(),
                      static_cast<int>(code_fd)) != parsed.binder_keepalive_fds.end())
            return Fail(error, "handoff native library descriptor is invalid or aliases another resource");
    }
    const std::array programs{&parsed.framework_layouts.application_info, &parsed.framework_layouts.configuration};
    // Validate every artifact before adopting any descriptor. A malformed
    // artifact must not consume ownership of another inherited file.
    for (size_t i = 0; i < programs.size(); ++i)
        if (!ValidateNativeParcelDescriptor(*programs[i], static_cast<int>(encoded_fds[i]), error)) return false;
    const int codec_fd = static_cast<int>(encoded_fds.back());
    auto checked_codec = validate_codec_descriptor(parsed.rect_codec, codec_fd);
    if (!checked_codec) return Fail(error, "generated Rect descriptor: " + checked_codec.error().message);
    if (live_launch) {
        std::array<int, encoded_fds.size()> original_flags{};
        for (std::size_t index = 0; index < encoded_fds.size(); ++index) {
            original_flags[index] = fcntl(static_cast<int>(encoded_fds[index]), F_GETFD);
            if (original_flags[index] < 0)
                return Fail(error, ErrnoMessage("reading inherited native descriptor flags", errno));
        }
        for (std::size_t index = 0; index < encoded_fds.size(); ++index) {
            if (fcntl(static_cast<int>(encoded_fds[index]), F_SETFD, original_flags[index] | FD_CLOEXEC) < 0) {
                const int saved_errno = errno;
                for (std::size_t previous = 0; previous < index; ++previous)
                    (void)fcntl(static_cast<int>(encoded_fds[previous]), F_SETFD, original_flags[previous]);
                return Fail(error, ErrnoMessage("securing inherited native descriptor", saved_errno));
            }
        }
    }
    auto codec_file = ownership == NativeParcelFileOwnership::adopt
        ? CodecFile::adopt(parsed.rect_codec, codec_fd) : CodecFile::duplicate(parsed.rect_codec, codec_fd);
    if (!codec_file) return Fail(error, "generated Rect ownership: " + codec_file.error().message);
    parsed.rect_codec_file = std::move(*codec_file);
    for (size_t i = 0; i < programs.size(); ++i)
        if (!AttachNativeParcelFile(programs[i], static_cast<int>(encoded_fds[i]), ownership, error)) return false;
    *state = std::move(parsed);
    return true;
}

} // namespace

bool ReadHandoff(int fd, BootstrapState* state, std::string* error,
                 NativeParcelFileOwnership ownership) noexcept {
    return ReadHandoffRecord(fd, state, error, ownership, false);
}

int CreateHandoff(const BootstrapState& state, std::string* error) noexcept {
    if (!ValidateState(state, error)) return -1;
#if defined(__linux__) && defined(SYS_memfd_create)
    OwnedHandoffFd descriptor(static_cast<int>(
        syscall(SYS_memfd_create, "android17-exec-handoff", MFD_ALLOW_SEALING | MFD_CLOEXEC)));
    const int fd = descriptor.get();
    if (fd < 0) {
        Fail(error, ErrnoMessage("memfd_create handoff", errno));
        return -1;
    }
    if (!WriteHandoff(fd, state, error)) return -1;
    const int seals = F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL;
    if (fcntl(fd, F_ADD_SEALS, seals) < 0) {
        const int saved_errno = errno;
        Fail(error, ErrnoMessage("sealing handoff memfd", saved_errno));
        return -1;
    }
    if (!SetNativeParcelFileInheritance(state.framework_layouts, true, error)) return -1;
    auto inherit_codec = state.rect_codec_file->inherit(true);
    if (!inherit_codec) {
        (void)SetNativeParcelFileInheritance(state.framework_layouts, false, nullptr);
        Fail(error, "making generated Rect descriptor inheritable: " + inherit_codec.error().message);
        return -1;
    }
    const int flags = fcntl(fd, F_GETFD);
    if (flags < 0 || fcntl(fd, F_SETFD, flags & ~FD_CLOEXEC) < 0) {
        const int saved_errno = errno;
        (void)SetNativeParcelFileInheritance(state.framework_layouts, false, nullptr);
        (void)state.rect_codec_file->inherit(false);
        Fail(error, ErrnoMessage("making handoff descriptor inheritable", saved_errno));
        return -1;
    }
    return descriptor.release();
#else
    Fail(error, "memfd_create is unavailable in this build");
    return -1;
#endif
}

bool ParseLaunchArgs(int argc, char* const argv[], LaunchOptions* result,
                     std::string* error) noexcept {
    if (result == nullptr) return Fail(error, "null launch options output");
    if (argc < 2 || argv == nullptr) {
        return Fail(error, "expected --wrapped or --handoff-fd=<fd>");
    }
    for (int i = 0; i < argc; ++i) {
        if (argv[i] == nullptr) return Fail(error, "null launch argument");
    }
    LaunchOptions parsed;
    if (std::strncmp(argv[1], kHandoffArgument, std::strlen(kHandoffArgument)) == 0) {
        if (argc != 2) return Fail(error, "handoff launch does not accept extra arguments");
        uint64_t fd = 0;
        if (!ParseDecimal(argv[1] + std::strlen(kHandoffArgument), INT_MAX, &fd)) {
            return Fail(error, "invalid handoff descriptor argument");
        }
        parsed.mode = LaunchMode::Handoff;
        parsed.handoff_fd = static_cast<int>(fd);
        // A mapped record must not be truncated or changed while it is read.
        // CreateHandoff applies these seals before exec; require them here.
        constexpr int required_seals = F_SEAL_SEAL | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE;
        const int seals = fcntl(parsed.handoff_fd, F_GET_SEALS);
        if (seals < 0 || (seals & required_seals) != required_seals) {
            return Fail(error, "handoff launch requires an immutable sealed memfd");
        }
        if (!ReadHandoffRecord(parsed.handoff_fd, &parsed.state, error, NativeParcelFileOwnership::adopt, true)) return false;
        *result = std::move(parsed);
        return true;
    }

    if (std::strcmp(argv[1], "--wrapped") != 0) {
        return Fail(error, "unknown launch mode; expected --wrapped or --handoff-fd=<fd>");
    }
    int wrapper_index = -1;
    for (int i = 2; i < argc; ++i) {
        if (std::strcmp(argv[i], kWrapperClass) == 0) {
            if (wrapper_index != -1) return Fail(error, "duplicate WrapperInit class argument");
            wrapper_index = i;
        }
    }
    if (wrapper_index < 0 || argc - wrapper_index < 5) {
        return Fail(error, "WrapperInit command is missing PID FD, target SDK, entry point, or seq");
    }
    uint64_t pipe_fd = 0;
    uint64_t target_sdk = 0;
    if (!ParseDecimal(argv[wrapper_index + 1], INT_MAX, &pipe_fd) ||
        !ParseDecimal(argv[wrapper_index + 2], INT_MAX, &target_sdk) || target_sdk == 0) {
        return Fail(error, "invalid WrapperInit PID FD or target SDK");
    }
    if (std::strcmp(argv[wrapper_index + 3], kActivityThreadClass) != 0) {
        return Fail(error, "WrapperInit entry point is not android.app.ActivityThread");
    }
    bool found_seq = false;
    uint64_t seq = 0;
    for (int i = wrapper_index + 4; i < argc; ++i) {
        if (std::strncmp(argv[i], "seq=", 4) != 0) continue;
        if (found_seq) return Fail(error, "duplicate process start sequence");
        if (!ParseDecimal(argv[i] + 4, INT64_MAX, &seq) || seq == 0) {
            return Fail(error, "invalid or zero process start sequence");
        }
        found_seq = true;
    }
    if (!found_seq) return Fail(error, "WrapperInit command has no seq=<start sequence> argument");
    if (getuid() > static_cast<uid_t>(INT32_MAX)) {
        return Fail(error, "current UID exceeds the handoff representation");
    }
    parsed.mode = LaunchMode::Wrapped;
    parsed.state.pid = static_cast<int32_t>(getpid());
    parsed.state.uid = static_cast<int32_t>(getuid());
    parsed.state.start_seq = static_cast<int64_t>(seq);
    parsed.wrapper_pid_fd = static_cast<int>(pipe_fd);
    parsed.wrapper_target_sdk = static_cast<int>(target_sdk);
    *result = std::move(parsed);
    return true;
}

bool ReportWrappedPid(int fd, pid_t pid, std::string* error) noexcept {
    if (fd == 0) return true;
    if (fd < 0) return Fail(error, "negative WrapperInit PID pipe");
    if (pid <= 0) {
        close(fd);
        return Fail(error, "reported WrapperInit PID must be positive");
    }
    const auto value = static_cast<uint32_t>(pid);
    const std::array<uint8_t, 4> bytes = {
        static_cast<uint8_t>(value >> 24), static_cast<uint8_t>(value >> 16),
        static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value)};
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const ssize_t count = write(fd, bytes.data() + offset, bytes.size() - offset);
        if (count < 0) {
            if (errno == EINTR) continue;
            const int saved_errno = errno;
            close(fd);
            return Fail(error, ErrnoMessage("reporting WrapperInit PID", saved_errno));
        }
        if (count == 0) {
            close(fd);
            return Fail(error, "reporting WrapperInit PID made no progress");
        }
        offset += static_cast<std::size_t>(count);
    }
    if (close(fd) < 0) return Fail(error, ErrnoMessage("closing WrapperInit PID pipe", errno));
    return true;
}

}  // namespace backend::android17::os::detail
