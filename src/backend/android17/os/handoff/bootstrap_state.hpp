#pragma once

#include "backend/android17/os/protocol/framework_protocol.hpp"
#include "backend/android17/os/parcel/native_parcel.hpp"
#include "backend/android17/os/parcel/codec_module.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <sys/types.h>
#include <vector>

namespace backend::android17::os::detail {

// Wire format v6 has a 512-byte header and required bounded native-code
// payload, encoded explicitly as little-endian integers. Earlier records are
// not accepted. Generated ELF images are architecture checked before exec.
// It contains no addresses, JNI references, or Binder handles. Binder descriptor
// numbers refer only to inherited Linux FDs that must remain open until exit.
// The header holds the installed framework's 28 transaction numbers; the
// payload carries two legacy reader ELF images followed by the generated Rect
// artifact. All three sealed descriptor numbers are in the fixed header. It
// identifies the exact sealed memfds validated before exec; the platform loader
// consumes these inherited files instead of reconstructing executable mappings.
constexpr std::size_t kHandoffSize = 512;
constexpr std::size_t kMaxHandoffSize = kHandoffSize + kMaxNativeLayoutsBytes + max_codec_artifact_bytes;
constexpr std::size_t kMaxBinderKeepaliveFds = 16;
constexpr std::size_t kMaxBuildIdBytes = 255;

struct BootstrapState {
    int32_t pid = -1;
    int32_t uid = -1;
    int64_t start_seq = -1;
    std::vector<int> binder_keepalive_fds;
    std::string build_id;
    FrameworkTransactionIds framework_transactions{};
    NativeParcelLayouts framework_layouts;
    CodecArtifact rect_codec;
    core::owned<CodecFile> rect_codec_file;
};

enum class LaunchMode {
    Wrapped,
    Handoff,
};

struct LaunchOptions {
    LaunchMode mode = LaunchMode::Wrapped;
    BootstrapState state;
    int wrapper_pid_fd = -1;       // 0 is WrapperInit's no-report sentinel.
    int wrapper_target_sdk = -1;
    int handoff_fd = -1;
};

// Accepted launches:
//   executable --wrapped <the original app_process/WrapperInit argv...>
//   executable --handoff-fd=<fd>
// The second form reads the record and validates the current PID, UID, and open
// keepalive FDs. The decoded programs adopt all three inherited library FDs;
// a successful caller may close handoff_fd. Binder keepalive FDs must survive
// until the process exits. The generated codec descriptor has one owner.
bool ParseLaunchArgs(int argc, char* const argv[], LaunchOptions* result,
                     std::string* error) noexcept;

// Writes one four-byte BIG-ENDIAN PID to WrapperInit's report pipe. fd == 0 is
// a no-op. Takes ownership of a positive fd and closes it on success or I/O
// failure. This needs to run promptly, before Binder/runtime initialization.
bool ReportWrappedPid(int fd, pid_t pid, std::string* error) noexcept;

// Write uses pwrite; Read maps the record PROT_READ, copies its validated
// metadata and native text, and unmaps it. The FD's seek position is irrelevant. Read checks the
// record and its immutable seals, not the live process identity or descriptor
// ownership. By default, code descriptors are duplicated and owned by the
// resulting programs. The explicit adopt mode transfers them after validation.
// No pointer into the mapping survives the read.
bool WriteHandoff(int fd, const BootstrapState& state, std::string* error) noexcept;
bool ReadHandoff(int fd, BootstrapState* state, std::string* error,
                 NativeParcelFileOwnership ownership = NativeParcelFileOwnership::duplicate) noexcept;

// Creates a non-CLOEXEC memfd, writes the record, and seals it against writes,
// growth, and truncation. Only after sealing succeeds are the selected native
// library descriptors made inheritable. Returns -1 on failure; caller owns it.
int CreateHandoff(const BootstrapState& state, std::string* error) noexcept;

}  // namespace backend::android17::os::detail
