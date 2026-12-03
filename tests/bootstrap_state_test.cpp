#include "backend/android17/os/handoff/bootstrap_state.hpp"
#include "native_parcel_fixture.h"

#include <array>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <linux/memfd.h>
#include <poll.h>
#include <string>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#ifndef F_GET_SEALS
#define F_GET_SEALS 1034
#endif
#ifndef F_ADD_SEALS
#define F_ADD_SEALS 1033
#endif
#ifndef F_SEAL_SEAL
#define F_SEAL_SEAL 0x0001
#define F_SEAL_SHRINK 0x0002
#define F_SEAL_GROW 0x0004
#endif
#ifndef F_SEAL_WRITE
#define F_SEAL_WRITE 0x0008
#endif

namespace {

int failures = 0;
int checks = 0;

void Check(bool condition, const char* message) {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", message);
    }
}

backend::android17::os::detail::BootstrapState ExampleState(int keepalive = 8) {
    backend::android17::os::detail::BootstrapState state;
    state.pid = static_cast<int32_t>(getpid());
    state.uid = static_cast<int32_t>(getuid());
    state.start_seq = 0x0102030405060708LL;
    state.binder_keepalive_fds = {keepalive};
    state.build_id = "test/device/android17:37/example:user/release-keys";
    state.framework_transactions = backend::android17::os::detail::PinnedFrameworkTransactions();
    // Deliberately different from the compiled profile: prove the handoff
    // preserves device-derived IDs rather than recreating the pinned table.
    for (auto& code : state.framework_transactions) code += 7;
    state.framework_layouts = TestNativeParcelLayouts();
    std::string error;
    if (!backend::android17::os::detail::SealNativeParcelProgram(&state.framework_layouts.application_info, &error) ||
        !backend::android17::os::detail::SealNativeParcelProgram(&state.framework_layouts.configuration, &error)) {
        std::fprintf(stderr, "native handoff fixture: %s\n", error.c_str());
        std::abort();
    }
    return state;
}

bool SameLayouts(const backend::android17::os::detail::NativeParcelLayouts& left, const backend::android17::os::detail::NativeParcelLayouts& right) {
    std::vector<uint8_t> left_bytes, right_bytes;
    std::string error;
    return backend::android17::os::detail::EncodeNativeParcelLayouts(left, &left_bytes, &error) &&
           backend::android17::os::detail::EncodeNativeParcelLayouts(right, &right_bytes, &error) && left_bytes == right_bytes;
}

bool Seal(int fd) {
    return fcntl(fd, F_ADD_SEALS, F_SEAL_SEAL | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE) == 0;
}

bool Parse(std::vector<std::string> arguments, backend::android17::os::detail::LaunchOptions* options,
           std::string* error) {
    std::vector<char*> argv;
    for (std::string& arg : arguments) argv.push_back(arg.data());
    argv.push_back(nullptr);
    return backend::android17::os::detail::ParseLaunchArgs(static_cast<int>(arguments.size()), argv.data(), options, error);
}

std::vector<std::string> WrappedArgs() {
    return {"libnative_app.so", "--wrapped", "/system/bin/app_process64",
            "-Xcompiler-option", "--generate-mini-debug-info", "/system/bin",
            "--application", "--nice-name=dev.execapp.poc",
            "com.android.internal.os.WrapperInit", "17", "37",
            "android.app.ActivityThread", "seq=1234567890123", "--use-deliqueue=true"};
}

void TestWrapperParsing() {
    backend::android17::os::detail::LaunchOptions options;
    std::string error;
    Check(Parse(WrappedArgs(), &options, &error), "parse actual WrapperInit command shape");
    Check(options.mode == backend::android17::os::detail::LaunchMode::Wrapped, "recognize wrapper launch mode");
    Check(options.wrapper_pid_fd == 17, "read wrapper PID pipe FD");
    Check(options.wrapper_target_sdk == 37, "read wrapper target SDK");
    Check(options.state.start_seq == 1234567890123LL, "preserve 64-bit start sequence");
    Check(options.state.pid == getpid() && static_cast<uid_t>(options.state.uid) == getuid(),
          "wrapper captures current process identity");
    Check(options.state.binder_keepalive_fds.empty(), "pre-attach wrapper has no old Binder connection");

    auto args = WrappedArgs();
    args[9] = "0";
    Check(Parse(args, &options, &error) && options.wrapper_pid_fd == 0,
          "accept WrapperInit no-PID-pipe sentinel");
    for (const char* bad_seq : {"seq=", "seq=0", "seq=-1", "seq=+1", "seq=12junk",
                               "seq=9223372036854775808", "seq=99999999999999999999999999999999"}) {
        args = WrappedArgs();
        args[12] = bad_seq;
        Check(!Parse(args, &options, &error), "reject invalid start sequence");
    }
    args = WrappedArgs();
    args[12] = "seq=9223372036854775807";
    Check(Parse(args, &options, &error) && options.state.start_seq == INT64_MAX,
          "accept maximum positive Java long sequence");
    args = WrappedArgs();
    args.push_back("seq=42");
    Check(!Parse(args, &options, &error), "reject ambiguous duplicate sequence");
    args = WrappedArgs();
    args[12] = "startSeq=42";
    Check(!Parse(args, &options, &error), "do not invent a missing framework sequence");
    args = WrappedArgs();
    args[9] = "-3";
    Check(!Parse(args, &options, &error), "reject negative wrapper PID FD");
    args = WrappedArgs();
    args[10] = "0";
    Check(!Parse(args, &options, &error), "reject zero wrapper target SDK");
    args = WrappedArgs();
    args[11] = "not.an.ActivityThread";
    Check(!Parse(args, &options, &error), "reject unsupported wrapper entry point");
    args = WrappedArgs();
    args.push_back("com.android.internal.os.WrapperInit");
    Check(!Parse(args, &options, &error), "reject duplicate wrapper marker");
    Check(!Parse({"native"}, &options, &error), "reject absent bootstrap arguments");
    Check(!Parse({"native", "--start-seq=1"}, &options, &error), "reject unrecognized manual launch");
    Check(!Parse({"native", "--handoff-fd=-1"}, &options, &error), "reject negative handoff descriptor");
    Check(!Parse({"native", "--handoff-fd=12", "extra"}, &options, &error),
          "reject surplus handoff arguments");
}

void TestPidReport() {
    int pipe_fds[2];
    if (pipe(pipe_fds) != 0) {
        Check(false, "create PID-report test pipe");
        return;
    }
    std::string error;
    Check(backend::android17::os::detail::ReportWrappedPid(pipe_fds[1], static_cast<pid_t>(0x01020304), &error),
          "report wrapper PID");
    std::array<uint8_t, 5> bytes{};
    Check(read(pipe_fds[0], bytes.data(), bytes.size()) == 4, "PID report is exactly four bytes");
    Check(bytes[0] == 1 && bytes[1] == 2 && bytes[2] == 3 && bytes[3] == 4,
          "PID report matches Java DataOutputStream big-endian encoding");
    Check(fcntl(pipe_fds[1], F_GETFD) == -1 && errno == EBADF,
          "PID-report helper closes its owned write FD");
    close(pipe_fds[0]);
    Check(backend::android17::os::detail::ReportWrappedPid(0, getpid(), &error), "PID pipe zero is a no-op");
    Check(!backend::android17::os::detail::ReportWrappedPid(-1, getpid(), &error), "reject negative PID-report FD");
}

int MutableHandoff(const backend::android17::os::detail::BootstrapState& state) {
    const int fd = static_cast<int>(syscall(SYS_memfd_create, "handoff-negative-test", MFD_ALLOW_SEALING));
    if (fd < 0) return -1;
    std::string error;
    if (!backend::android17::os::detail::WriteHandoff(fd, state, &error)) {
        close(fd);
        return -1;
    }
    return fd;
}

void TestRecord() {
    const auto expected = ExampleState();
    std::string error;
    const int fd = backend::android17::os::detail::CreateHandoff(expected, &error);
    Check(fd >= 0, "create sealed handoff memfd");
    if (fd < 0) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return;
    }
    struct stat status {};
    std::vector<uint8_t> payload;
    Check(backend::android17::os::detail::EncodeNativeParcelLayouts(expected.framework_layouts, &payload, &error),
          "encode expected handoff programs");
    Check(fstat(fd, &status) == 0 &&
              status.st_size == static_cast<off_t>(backend::android17::os::detail::kHandoffSize + payload.size()),
          "handoff has an exact fixed header plus bounded layout payload");
    Check((fcntl(fd, F_GETFD) & FD_CLOEXEC) == 0, "handoff survives exec");
    Check((fcntl(fd, F_GET_SEALS) & F_SEAL_WRITE) != 0, "handoff is sealed against writes");
    Check(lseek(fd, 177, SEEK_SET) == 177, "move handoff seek position");
    backend::android17::os::detail::BootstrapState decoded;
    Check(backend::android17::os::detail::ReadHandoff(fd, &decoded, &error), "read sealed handoff independent of seek offset");
    Check(decoded.pid == expected.pid && decoded.uid == expected.uid &&
              decoded.start_seq == expected.start_seq &&
              decoded.binder_keepalive_fds == expected.binder_keepalive_fds &&
              decoded.build_id == expected.build_id &&
              decoded.framework_transactions == expected.framework_transactions &&
              SameLayouts(decoded.framework_layouts, expected.framework_layouts),
          "handoff preserves all fields");
    uint8_t byte = 0xff;
    Check(pwrite(fd, &byte, 1, 0) == -1 && errno == EPERM, "kernel rejects sealed handoff mutation");
    Check(ftruncate(fd, 0) == -1 && errno == EPERM, "kernel rejects sealed handoff truncation");
    close(fd);

    // Malformed inputs test actual wire boundaries, not only the encoder.
    for (off_t corrupt_offset : {off_t{0}, off_t{8}, off_t{12}, off_t{35}, off_t{39},
                                 off_t{360}, off_t{364}, off_t{368}, off_t{372}, off_t{376},
                                 off_t{380}, off_t{387}, off_t{499}, off_t{503}, off_t{511}, off_t{512}, off_t{520},
                                 off_t{528}}) {
        const int corrupt_fd = MutableHandoff(expected);
        Check(corrupt_fd >= 0, "create corrupt-record fixture");
        if (corrupt_fd < 0) continue;
        Check(pwrite(corrupt_fd, &byte, 1, corrupt_offset) == 1, "mutate one wire byte");
        Check(Seal(corrupt_fd), "seal corrupt fixture before decoder validation");
        decoded.start_seq = 91;
        Check(!backend::android17::os::detail::ReadHandoff(corrupt_fd, &decoded, &error),
              "reject corrupt magic, version, size, count, length, or reserved fields");
        Check(decoded.start_seq == 91, "invalid record does not publish partial bootstrap state");
        close(corrupt_fd);
    }
    for (const off_t length : {static_cast<off_t>(backend::android17::os::detail::kHandoffSize - 1),
                               static_cast<off_t>(backend::android17::os::detail::kHandoffSize),
                               status.st_size - 1, status.st_size + 1,
                               static_cast<off_t>(backend::android17::os::detail::kMaxHandoffSize + 1)}) {
        const int size_fd = MutableHandoff(expected);
        Check(size_fd >= 0, "create record-size fixture");
        if (size_fd < 0) continue;
        Check(ftruncate(size_fd, length) == 0, "change record to an invalid exact size");
        Check(Seal(size_fd), "seal resized record");
        Check(!backend::android17::os::detail::ReadHandoff(size_fd, &decoded, &error),
              "reject absent/truncated payload, trailing bytes, and oversized record");
        close(size_fd);
    }
    for (uint8_t version : {uint8_t{2}, uint8_t{3}, uint8_t{4}}) {
        const int old_version = MutableHandoff(expected);
        Check(old_version >= 0, "create old-version record fixture");
        if (old_version < 0) continue;
        Check(pwrite(old_version, &version, 1, 8) == 1 && Seal(old_version),
              "write and seal obsolete pre-ELF version tag");
        Check(!backend::android17::os::detail::ReadHandoff(old_version, &decoded, &error) &&
                  error.find("unsupported handoff version") != std::string::npos,
              "v2, v3 and v4 are rejected explicitly without a legacy execution fallback");
        close(old_version);
    }
    auto invalid = expected;
    invalid.start_seq = 0;
    Check(backend::android17::os::detail::CreateHandoff(invalid, &error) == -1, "do not encode guessed zero sequence");
    invalid = expected;
    invalid.binder_keepalive_fds.clear();
    Check(backend::android17::os::detail::CreateHandoff(invalid, &error) == -1, "release record requires old Binder keepalive");
    invalid = expected;
    invalid.binder_keepalive_fds.push_back(invalid.binder_keepalive_fds[0]);
    Check(backend::android17::os::detail::CreateHandoff(invalid, &error) == -1, "reject duplicate keepalive FDs");
    invalid = expected;
    invalid.build_id.assign(256, 'x');
    Check(backend::android17::os::detail::CreateHandoff(invalid, &error) == -1, "reject oversized build fingerprint");
    invalid = expected;
    invalid.framework_transactions[0] = 0;
    Check(backend::android17::os::detail::CreateHandoff(invalid, &error) == -1, "reject missing framework transaction code");
    invalid = expected;
    invalid.framework_transactions[1] = invalid.framework_transactions[0];
    Check(backend::android17::os::detail::CreateHandoff(invalid, &error) == -1, "reject ambiguous framework transaction codes");
    invalid = expected;
    invalid.framework_layouts = {};
    Check(backend::android17::os::detail::CreateHandoff(invalid, &error) == -1, "v5 requires both native ELF reader images");
    invalid = expected;
    invalid.framework_layouts.configuration.capture_count = 0;
    Check(backend::android17::os::detail::CreateHandoff(invalid, &error) == -1, "handoff requires a bounds-producing configuration reader");
}

void TestHandoffIdentity() {
    // ParseLaunchArgs consumes inherited code descriptors. Isolate each case
    // in a child and leave through _exit, as a replacement image would: the
    // fixture's pre-exec C++ owners must not destruct those same raw fds again.
    for (int scenario = 0; scenario < 4; ++scenario) {
        const pid_t child = fork();
        Check(child >= 0, "fork isolated inherited-descriptor identity test");
        if (child < 0) continue;
        if (child == 0) {
            int pipe_fds[2];
            if (pipe(pipe_fds) != 0) _exit(120);
            auto state = ExampleState(pipe_fds[1]);
            if (scenario == 1) ++state.pid;
            std::string error;
            const int handoff = scenario == 3 ? MutableHandoff(state) : backend::android17::os::detail::CreateHandoff(state, &error);
            if (handoff < 0) _exit(121);
            if (scenario == 2) close(pipe_fds[1]);
            backend::android17::os::detail::LaunchOptions options;
            const bool parsed = Parse({"native", "--handoff-fd=" + std::to_string(handoff)}, &options, &error);
            if (scenario == 0) {
                if (!parsed || options.mode != backend::android17::os::detail::LaunchMode::Handoff || options.handoff_fd != handoff)
                    _exit(122);
                for (const auto* program : {&options.state.framework_layouts.application_info,
                                           &options.state.framework_layouts.configuration}) {
                    const int descriptor = backend::android17::os::detail::NativeParcelFileDescriptor(*program);
                    if (descriptor < 0 || (fcntl(descriptor, F_GETFD) & FD_CLOEXEC) == 0) _exit(123);
                }
            } else if (parsed) {
                _exit(124);
            }
            _exit(0);
        }
        int status = 0;
        pid_t waited;
        do { waited = waitpid(child, &status, 0); } while (waited < 0 && errno == EINTR);
        const std::array descriptions{
            "matching identity adopts inherited libraries and restores close-on-exec",
            "reject transfer into a different PID",
            "reject a keepalive descriptor lost during handoff",
            "reject an unsealed launch record before adopting library descriptors"};
        Check(waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0, descriptions[scenario]);
    }
}

int HandoffChild(int argc, char** argv) {
    backend::android17::os::detail::LaunchOptions options;
    std::string error;
    if (!backend::android17::os::detail::ParseLaunchArgs(argc, argv, &options, &error)) {
        std::fprintf(stderr, "exec handoff child: %s\n", error.c_str());
        return 101;
    }
    if (options.mode != backend::android17::os::detail::LaunchMode::Handoff || options.state.binder_keepalive_fds.size() != 1) {
        return 102;
    }
    if (options.state.framework_transactions != ExampleState().framework_transactions) return 108;
    if (!backend::android17::os::detail::InstallFrameworkProtocol(options.state.framework_transactions, &error)) return 109;
    if (backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::ActivityManagerAttachApplication) !=
        ExampleState().framework_transactions[0]) return 110;
    if (!SameLayouts(options.state.framework_layouts, ExampleState().framework_layouts)) return 111;
    if (!backend::android17::os::detail::InstallNativeParcelLayouts(options.state.framework_layouts, &error)) return 112;
    const auto* installed = backend::android17::os::detail::GetNativeParcelLayouts();
    if (!installed || !SameLayouts({installed->application_info.program(), installed->configuration.program()},
                                  ExampleState().framework_layouts)) return 113;
    // These callback addresses are created by the replacement image. The
    // inherited native functions contain only offsets into this function table.
    const auto callback = +[](backend::android17::os::detail::NativeParcelFrame* frame, uint32_t destination, uint32_t flags) -> int32_t {
        ++*static_cast<int*>(frame->reader);
        frame->values[destination] = {flags, -1, backend::android17::os::detail::kNativeValueInitialized};
        return 0;
    };
    backend::android17::os::detail::NativeParcelApi api;
    api.reads.fill(callback);
    std::array<backend::android17::os::detail::NativeParcelValue, 2> values;
    int calls = 0;
    backend::android17::os::detail::NativeParcelFrame frame{values.data(), &calls, 2, 0, 65536, 0};
    if (installed->application_info.entry()(nullptr, &frame, &api) != 0 || calls != 3) return 114;
    if (installed->configuration.entry()(nullptr, &frame, &api) != 0 || calls != 6) return 115;
    close(options.handoff_fd);
    // A pipe stands in for the inherited Linux descriptor here. This checks
    // exec/FD mechanics; it does not claim to exercise Android's Binder driver.
    const char result = 'K';
    return write(options.state.binder_keepalive_fds[0], &result, 1) == 1 ? 0 : 103;
}

void TestRealExec() {
    int pipe_fds[2];
    if (pipe(pipe_fds) != 0) {
        Check(false, "create real exec fixture pipe");
        return;
    }
    const pid_t child = fork();
    if (child == -1) {
        Check(false, "fork real exec test process");
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        return;
    }
    if (child == 0) {
        close(pipe_fds[0]);
        if (fcntl(pipe_fds[1], F_SETFD, FD_CLOEXEC) != 0) _exit(104);
        const int keepalive = fcntl(pipe_fds[1], F_DUPFD, 3);
        if (keepalive < 0) _exit(105);
        std::string error;
        const auto state = ExampleState(keepalive);
        const int handoff = backend::android17::os::detail::CreateHandoff(state, &error);
        if (handoff < 0) _exit(106);
        std::string argument = "--handoff-fd=" + std::to_string(handoff);
        execl("/proc/self/exe", "bootstrap_state_test", argument.c_str(), nullptr);
        _exit(107);
    }
    close(pipe_fds[1]);
    pollfd input{pipe_fds[0], POLLIN, 0};
    int ready;
    do {
        ready = poll(&input, 1, 5000);
    } while (ready < 0 && errno == EINTR);
    char marker = 0;
    const bool received = ready > 0 && read(pipe_fds[0], &marker, 1) == 1 && marker == 'K';
    Check(received, "state, same PID, and non-CLOEXEC duplicate survive a real exec");
    if (ready <= 0) kill(child, SIGKILL);
    close(pipe_fds[0]);
    int status = 0;
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    Check(waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0,
          "real exec child validates handoff and exits successfully");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 2 && std::strncmp(argv[1], "--handoff-fd=", 13) == 0) {
        return HandoffChild(argc, argv);
    }
    TestWrapperParsing();
    TestPidReport();
    TestRecord();
    TestHandoffIdentity();
    TestRealExec();
    std::printf("bootstrap_state_test: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
