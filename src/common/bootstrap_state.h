#pragma once

#include "common/framework_protocol.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <sys/types.h>
#include <vector>

namespace execapp {

// Wire format v2 is 512 bytes, encoded explicitly as little-endian integers.
// It contains no addresses, JNI references, or Binder handles. Binder descriptor
// numbers refer only to inherited Linux FDs that must remain open until exit.
// The final region holds the installed framework's 28 transaction numbers.
constexpr std::size_t kHandoffSize = 512;
constexpr std::size_t kMaxBinderKeepaliveFds = 16;
constexpr std::size_t kMaxBuildIdBytes = 255;

struct BootstrapState {
    int32_t pid = -1;
    int32_t uid = -1;
    int64_t start_seq = -1;
    std::vector<int> binder_keepalive_fds;
    std::string build_id;
    FrameworkTransactionIds framework_transactions{};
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
// keepalive FDs. It does not close any FD. A successful caller may close only
// handoff_fd; binder_keepalive_fds must survive until the process exits.
bool ParseLaunchArgs(int argc, char* const argv[], LaunchOptions* result,
                     std::string* error);

// Writes one four-byte BIG-ENDIAN PID to WrapperInit's report pipe. fd == 0 is
// a no-op. Takes ownership of a positive fd and closes it on success or I/O
// failure. This needs to run promptly, before Binder/runtime initialization.
bool ReportWrappedPid(int fd, pid_t pid, std::string* error);

// Write uses pwrite; Read maps the record PROT_READ, copies its validated scalar
// data, and unmaps it. The FD's seek position is irrelevant. Read checks the
// record, not the live process identity or descriptor ownership.
bool WriteHandoff(int fd, const BootstrapState& state, std::string* error);
bool ReadHandoff(int fd, BootstrapState* state, std::string* error);

// Creates a non-CLOEXEC memfd, writes the record, and seals it against writes,
// growth, and truncation. Returns -1 on failure. Caller owns the result.
int CreateHandoff(const BootstrapState& state, std::string* error);

}  // namespace execapp
