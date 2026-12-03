#include "backend/android17/os/handoff/bootstrap_state.hpp"
#include "native_parcel_fixture.h"

#include <array>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <elf.h>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <linux/memfd.h>
#include <poll.h>
#include <span>
#include <string>
#include <string_view>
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

namespace codec = backend::android17::os::detail;
constexpr int fixture_keepalive = 1023;
constexpr std::size_t keepalive_fd_offset = 40;
constexpr std::size_t application_fd_offset = 496;
constexpr std::size_t configuration_fd_offset = 500;
constexpr std::size_t codec_size_offset = 504;
constexpr std::size_t codec_fd_offset = 508;
constexpr std::string_view codec_schema = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
constexpr std::int32_t codec_fixture_value = 42;

int failures = 0;
int checks = 0;

void check(bool condition, const char* message) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", message);
    }
}

backend::android17::os::detail::BootstrapState example_state(int keepalive = fixture_keepalive) noexcept {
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
    state.rect_codec.schema_id = codec_schema;
    state.rect_codec.module_name = "libjavaless_parcel_fixture.so";
    state.rect_codec.operations = {"javaless_codec_v1_fixture_first", "javaless_codec_v1_fixture_second"};
#if defined(__aarch64__)
    state.rect_codec.elf_machine = EM_AARCH64;
#else
    state.rect_codec.elf_machine = EM_X86_64;
#endif
    const auto path = std::filesystem::path(EXECAPP_NATIVE_FIXTURE_DIR) / state.rect_codec.module_name;
    std::ifstream stream(path, std::ios::binary);
    state.rect_codec.image.assign(std::istreambuf_iterator<char>(stream), {});
    auto file = codec::seal_codec_artifact(state.rect_codec);
    if (!file) {
        std::fprintf(stderr, "typed handoff fixture: %s\n", file.error().message.c_str());
        std::terminate();
    }
    state.rect_codec_file = std::move(*file);
    return state;
}

bool same_codec(const codec::CodecArtifact& left, const codec::CodecArtifact& right) noexcept {
    return left.abi_version == right.abi_version && left.elf_machine == right.elf_machine &&
        left.schema_id == right.schema_id && left.module_name == right.module_name &&
        left.operations == right.operations && left.image == right.image;
}

bool same_layouts(const backend::android17::os::detail::NativeParcelLayouts& left, const backend::android17::os::detail::NativeParcelLayouts& right) noexcept {
    std::vector<uint8_t> left_bytes, right_bytes;
    std::string error;
    return backend::android17::os::detail::EncodeNativeParcelLayouts(left, &left_bytes, &error) &&
           backend::android17::os::detail::EncodeNativeParcelLayouts(right, &right_bytes, &error) && left_bytes == right_bytes;
}

bool seal(int fd) noexcept {
    return fcntl(fd, F_ADD_SEALS, F_SEAL_SEAL | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE) == 0;
}

bool parse(std::vector<std::string> arguments, backend::android17::os::detail::LaunchOptions* options,
           std::string* error) noexcept {
    std::vector<char*> argv;
    for (std::string& arg : arguments) argv.push_back(arg.data());
    argv.push_back(nullptr);
    return backend::android17::os::detail::ParseLaunchArgs(static_cast<int>(arguments.size()), argv.data(), options, error);
}

std::vector<std::string> wrapped_args() noexcept {
    return {"libnative_app.so", "--wrapped", "/system/bin/app_process64",
            "-Xcompiler-option", "--generate-mini-debug-info", "/system/bin",
            "--application", "--nice-name=dev.execapp.poc",
            "com.android.internal.os.WrapperInit", "17", "37",
            "android.app.ActivityThread", "seq=1234567890123", "--use-deliqueue=true"};
}

void test_wrapper_parsing() noexcept {
    backend::android17::os::detail::LaunchOptions options;
    std::string error;
    check(parse(wrapped_args(), &options, &error), "parse actual WrapperInit command shape");
    check(options.mode == backend::android17::os::detail::LaunchMode::Wrapped, "recognize wrapper launch mode");
    check(options.wrapper_pid_fd == 17, "read wrapper PID pipe FD");
    check(options.wrapper_target_sdk == 37, "read wrapper target SDK");
    check(options.state.start_seq == 1234567890123LL, "preserve 64-bit start sequence");
    check(options.state.pid == getpid() && static_cast<uid_t>(options.state.uid) == getuid(),
          "wrapper captures current process identity");
    check(options.state.binder_keepalive_fds.empty(), "pre-attach wrapper has no old Binder connection");

    auto args = wrapped_args();
    args[9] = "0";
    check(parse(args, &options, &error) && options.wrapper_pid_fd == 0,
          "accept WrapperInit no-PID-pipe sentinel");
    for (const char* bad_seq : {"seq=", "seq=0", "seq=-1", "seq=+1", "seq=12junk",
                               "seq=9223372036854775808", "seq=99999999999999999999999999999999"}) {
        args = wrapped_args();
        args[12] = bad_seq;
        check(!parse(args, &options, &error), "reject invalid start sequence");
    }
    args = wrapped_args();
    args[12] = "seq=9223372036854775807";
    check(parse(args, &options, &error) && options.state.start_seq == INT64_MAX,
          "accept maximum positive Java long sequence");
    args = wrapped_args();
    args.push_back("seq=42");
    check(!parse(args, &options, &error), "reject ambiguous duplicate sequence");
    args = wrapped_args();
    args[12] = "startSeq=42";
    check(!parse(args, &options, &error), "do not invent a missing framework sequence");
    args = wrapped_args();
    args[9] = "-3";
    check(!parse(args, &options, &error), "reject negative wrapper PID FD");
    args = wrapped_args();
    args[10] = "0";
    check(!parse(args, &options, &error), "reject zero wrapper target SDK");
    args = wrapped_args();
    args[11] = "not.an.ActivityThread";
    check(!parse(args, &options, &error), "reject unsupported wrapper entry point");
    args = wrapped_args();
    args.push_back("com.android.internal.os.WrapperInit");
    check(!parse(args, &options, &error), "reject duplicate wrapper marker");
    check(!parse({"native"}, &options, &error), "reject absent bootstrap arguments");
    check(!parse({"native", "--start-seq=1"}, &options, &error), "reject unrecognized manual launch");
    check(!parse({"native", "--handoff-fd=-1"}, &options, &error), "reject negative handoff descriptor");
    check(!parse({"native", "--handoff-fd=12", "extra"}, &options, &error),
          "reject surplus handoff arguments");
}

void test_pid_report() noexcept {
    int pipe_fds[2];
    if (pipe(pipe_fds) != 0) {
        check(false, "create PID-report test pipe");
        return;
    }
    std::string error;
    check(backend::android17::os::detail::ReportWrappedPid(pipe_fds[1], static_cast<pid_t>(0x01020304), &error),
          "report wrapper PID");
    std::array<uint8_t, 5> bytes{};
    check(read(pipe_fds[0], bytes.data(), bytes.size()) == 4, "PID report is exactly four bytes");
    check(bytes[0] == 1 && bytes[1] == 2 && bytes[2] == 3 && bytes[3] == 4,
          "PID report matches Java DataOutputStream big-endian encoding");
    check(fcntl(pipe_fds[1], F_GETFD) == -1 && errno == EBADF,
          "PID-report helper closes its owned write FD");
    close(pipe_fds[0]);
    check(backend::android17::os::detail::ReportWrappedPid(0, getpid(), &error), "PID pipe zero is a no-op");
    check(!backend::android17::os::detail::ReportWrappedPid(-1, getpid(), &error), "reject negative PID-report FD");
}

int mutable_handoff(const backend::android17::os::detail::BootstrapState& state) noexcept {
    const int fd = static_cast<int>(syscall(SYS_memfd_create, "handoff-negative-test", MFD_ALLOW_SEALING));
    if (fd < 0) return -1;
    std::string error;
    if (!backend::android17::os::detail::WriteHandoff(fd, state, &error)) {
        close(fd);
        return -1;
    }
    return fd;
}

std::array<int, 3> code_descriptors(const codec::BootstrapState& state) noexcept {
    return {codec::NativeParcelFileDescriptor(state.framework_layouts.application_info),
            codec::NativeParcelFileDescriptor(state.framework_layouts.configuration),
            state.rect_codec_file->descriptor()};
}

bool patch_word(int descriptor, std::size_t offset, std::uint32_t value) noexcept {
    std::array<std::uint8_t, sizeof(value)> bytes{};
    constexpr unsigned byte_bits = 8;
    for (std::size_t index = 0; index < bytes.size(); ++index)
        bytes[index] = static_cast<std::uint8_t>(value >> (index * byte_bits));
    return pwrite(descriptor, bytes.data(), bytes.size(), static_cast<off_t>(offset)) == static_cast<ssize_t>(bytes.size());
}

int raw_code_file(std::span<const std::uint8_t> image, int seals) noexcept {
    const int descriptor = static_cast<int>(syscall(SYS_memfd_create, "handoff-code-negative", MFD_CLOEXEC | MFD_ALLOW_SEALING));
    if (descriptor < 0) return -1;
    std::size_t offset = 0;
    while (offset < image.size()) {
        const auto count = write(descriptor, image.data() + offset, image.size() - offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) { close(descriptor); return -1; }
        offset += static_cast<std::size_t>(count);
    }
    if (seals && fcntl(descriptor, F_ADD_SEALS, seals) != 0) { close(descriptor); return -1; }
    return descriptor;
}

void test_codec_descriptor_failures() noexcept {
    const auto expected = example_state();
    const auto original = code_descriptors(expected);
    auto output = example_state();
    output.start_seq = 91;
    const auto old_output = code_descriptors(output);
    const auto rejected = [&](int descriptor, const char* message) noexcept {
        std::string error;
        check(seal(descriptor), "seal malformed handoff before adoption validation");
        check(!codec::ReadHandoff(descriptor, &output, &error, codec::NativeParcelFileOwnership::adopt), message);
        check(output.start_seq == 91 && code_descriptors(output) == old_output,
              "failure preserves the previously owned bootstrap state");
        for (const int source : original)
            check(fcntl(source, F_GETFD) >= 0, "failed adoption leaves every inherited code descriptor open");
        for (const int source : old_output)
            check(fcntl(source, F_GETFD) >= 0, "failed read preserves every destination code descriptor");
    };
    const std::array alias_cases{
        std::pair{codec_fd_offset, original[0]}, std::pair{codec_fd_offset, original[1]},
        std::pair{application_fd_offset, original[2]}, std::pair{configuration_fd_offset, original[2]},
        std::pair{codec_fd_offset, expected.binder_keepalive_fds.front()},
        std::pair{codec_fd_offset, -1},
    };
    for (const auto [offset, replacement] : alias_cases) {
        const int descriptor = mutable_handoff(expected);
        check(descriptor >= 0, "create descriptor-alias handoff fixture");
        if (descriptor < 0) continue;
        check(patch_word(descriptor, offset, static_cast<std::uint32_t>(replacement)), "patch one encoded code descriptor");
        rejected(descriptor, "aliased or out-of-range code descriptor is rejected before any ownership transfer");
        close(descriptor);
    }
    {
        const int descriptor = mutable_handoff(expected);
        check(descriptor >= 0, "create self-alias handoff fixture");
        if (descriptor >= 0) {
            check(patch_word(descriptor, codec_fd_offset, static_cast<std::uint32_t>(descriptor)), "alias codec to handoff record");
            rejected(descriptor, "codec descriptor cannot alias the handoff record");
            close(descriptor);
        }
    }
    constexpr int immutable = F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL;
    for (const int seals : {0, F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL, immutable}) {
        auto image = expected.rect_codec.image;
        if (seals == immutable) image.back() ^= 1;
        const int replacement = raw_code_file(image, seals);
        check(replacement >= 0, "create invalid codec backing-file fixture");
        if (replacement < 0) continue;
        const int descriptor = mutable_handoff(expected);
        check(descriptor >= 0, "create backing-file handoff fixture");
        if (descriptor >= 0) {
            check(patch_word(descriptor, codec_fd_offset, static_cast<std::uint32_t>(replacement)), "select invalid codec backing file");
            rejected(descriptor, "unsealed, partially sealed or changed codec bytes are rejected before adopting legacy readers");
            check(fcntl(replacement, F_GETFD) >= 0, "rejected replacement remains owned by the caller");
            close(descriptor);
        }
        close(replacement);
    }
    for (const auto offset : {application_fd_offset, configuration_fd_offset}) {
        const auto& image = offset == application_fd_offset ? expected.framework_layouts.application_info.code :
            expected.framework_layouts.configuration.code;
        const int replacement = raw_code_file(image, 0);
        check(replacement >= 0, "create invalid legacy backing-file fixture");
        if (replacement < 0) continue;
        const int descriptor = mutable_handoff(expected);
        check(descriptor >= 0, "create legacy backing-file handoff fixture");
        if (descriptor >= 0) {
            check(patch_word(descriptor, offset, static_cast<std::uint32_t>(replacement)), "select unsealed legacy file");
            rejected(descriptor, "every legacy descriptor is verified before adopting the typed codec descriptor");
            close(descriptor);
        }
        close(replacement);
    }
    std::vector<std::uint8_t> layouts;
    std::string error;
    check(codec::EncodeNativeParcelLayouts(expected.framework_layouts, &layouts, &error), "locate the separate typed artifact payload");
    for (const auto offset : {codec::kHandoffSize + layouts.size(), codec::kHandoffSize + layouts.size() + sizeof(std::uint32_t)}) {
        const int descriptor = mutable_handoff(expected);
        check(descriptor >= 0, "create typed-payload corruption fixture");
        if (descriptor < 0) continue;
        check(patch_word(descriptor, offset, UINT32_MAX), "corrupt typed artifact framing");
        rejected(descriptor, "typed artifact magic/version is checked separately from legacy layouts");
        close(descriptor);
    }
    {
        const int descriptor = mutable_handoff(expected);
        check(descriptor >= 0, "create missing typed-payload fixture");
        if (descriptor >= 0) {
            check(patch_word(descriptor, codec_size_offset, 0), "remove typed artifact size");
            rejected(descriptor, "v6 requires a nonempty typed artifact with exact payload size");
            close(descriptor);
        }
    }
}

void test_record() noexcept {
    const auto expected = example_state();
    std::string error;
    const int fd = backend::android17::os::detail::CreateHandoff(expected, &error);
    check(fd >= 0, "create sealed handoff memfd");
    if (fd < 0) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return;
    }
    struct stat status {};
    std::vector<uint8_t> payload;
    check(backend::android17::os::detail::EncodeNativeParcelLayouts(expected.framework_layouts, &payload, &error),
          "encode expected handoff programs");
    const auto encoded_codec = codec::encode_codec_artifact(expected.rect_codec);
    check(encoded_codec.has_value(), "encode expected typed codec artifact");
    if (!encoded_codec) { close(fd); return; }
    check(fstat(fd, &status) == 0 &&
              status.st_size == static_cast<off_t>(backend::android17::os::detail::kHandoffSize + payload.size() + encoded_codec->size()),
          "v6 handoff has a fixed header, legacy layouts and complete typed codec artifact");
    check((fcntl(fd, F_GETFD) & FD_CLOEXEC) == 0, "handoff survives exec");
    check((fcntl(fd, F_GET_SEALS) & F_SEAL_WRITE) != 0, "handoff is sealed against writes");
    check(lseek(fd, 177, SEEK_SET) == 177, "move handoff seek position");
    backend::android17::os::detail::BootstrapState decoded;
    check(backend::android17::os::detail::ReadHandoff(fd, &decoded, &error), "read sealed handoff independent of seek offset");
    check(decoded.pid == expected.pid && decoded.uid == expected.uid &&
              decoded.start_seq == expected.start_seq &&
              decoded.binder_keepalive_fds == expected.binder_keepalive_fds &&
              decoded.build_id == expected.build_id &&
              decoded.framework_transactions == expected.framework_transactions &&
              same_layouts(decoded.framework_layouts, expected.framework_layouts) &&
              same_codec(decoded.rect_codec, expected.rect_codec),
          "handoff preserves all fields");
    check(decoded.rect_codec_file->descriptor() != expected.rect_codec_file->descriptor() &&
              (fcntl(decoded.rect_codec_file->descriptor(), F_GETFD) & FD_CLOEXEC) != 0 &&
              codec::validate_codec_descriptor(decoded.rect_codec, decoded.rect_codec_file->descriptor()).has_value(),
          "default handoff decoding owns a validated close-on-exec duplicate of the typed codec file");
    uint8_t byte = 0xff;
    check(pwrite(fd, &byte, 1, 0) == -1 && errno == EPERM, "kernel rejects sealed handoff mutation");
    check(ftruncate(fd, 0) == -1 && errno == EPERM, "kernel rejects sealed handoff truncation");
    close(fd);

    // Malformed inputs test actual wire boundaries, not only the encoder.
    for (off_t corrupt_offset : {off_t{0}, off_t{8}, off_t{12}, off_t{35}, off_t{39},
                                 off_t{360}, off_t{364}, off_t{368}, off_t{372}, off_t{376},
                                 off_t{380}, off_t{387}, off_t{499}, off_t{503}, off_t{507}, off_t{511}, off_t{512}, off_t{520},
                                 off_t{528}}) {
        const int corrupt_fd = mutable_handoff(expected);
        check(corrupt_fd >= 0, "create corrupt-record fixture");
        if (corrupt_fd < 0) continue;
        check(pwrite(corrupt_fd, &byte, 1, corrupt_offset) == 1, "mutate one wire byte");
        check(seal(corrupt_fd), "seal corrupt fixture before decoder validation");
        decoded.start_seq = 91;
        check(!backend::android17::os::detail::ReadHandoff(corrupt_fd, &decoded, &error),
              "reject corrupt magic, version, size, count, length, or reserved fields");
        check(decoded.start_seq == 91, "invalid record does not publish partial bootstrap state");
        close(corrupt_fd);
    }
    for (const off_t length : {static_cast<off_t>(backend::android17::os::detail::kHandoffSize - 1),
                               static_cast<off_t>(backend::android17::os::detail::kHandoffSize),
                               status.st_size - 1, status.st_size + 1,
                               static_cast<off_t>(backend::android17::os::detail::kMaxHandoffSize + 1)}) {
        const int size_fd = mutable_handoff(expected);
        check(size_fd >= 0, "create record-size fixture");
        if (size_fd < 0) continue;
        check(ftruncate(size_fd, length) == 0, "change record to an invalid exact size");
        check(seal(size_fd), "seal resized record");
        check(!backend::android17::os::detail::ReadHandoff(size_fd, &decoded, &error),
              "reject absent/truncated payload, trailing bytes, and oversized record");
        close(size_fd);
    }
    for (uint8_t version : {uint8_t{2}, uint8_t{3}, uint8_t{4}, uint8_t{5}}) {
        const int old_version = mutable_handoff(expected);
        check(old_version >= 0, "create old-version record fixture");
        if (old_version < 0) continue;
        check(pwrite(old_version, &version, 1, 8) == 1 && seal(old_version),
              "write and seal obsolete pre-ELF version tag");
        check(!backend::android17::os::detail::ReadHandoff(old_version, &decoded, &error) &&
                  error.find("unsupported handoff version") != std::string::npos,
              "pre-typed v2 through v5 handoffs are rejected explicitly");
        close(old_version);
    }
    auto invalid = example_state();
    invalid.start_seq = 0;
    check(backend::android17::os::detail::CreateHandoff(invalid, &error) == -1, "do not encode guessed zero sequence");
    invalid = example_state();
    invalid.binder_keepalive_fds.clear();
    check(backend::android17::os::detail::CreateHandoff(invalid, &error) == -1, "release record requires old Binder keepalive");
    invalid = example_state();
    invalid.binder_keepalive_fds.push_back(invalid.binder_keepalive_fds[0]);
    check(backend::android17::os::detail::CreateHandoff(invalid, &error) == -1, "reject duplicate keepalive FDs");
    invalid = example_state();
    invalid.build_id.assign(256, 'x');
    check(backend::android17::os::detail::CreateHandoff(invalid, &error) == -1, "reject oversized build fingerprint");
    invalid = example_state();
    invalid.framework_transactions[0] = 0;
    check(backend::android17::os::detail::CreateHandoff(invalid, &error) == -1, "reject missing framework transaction code");
    invalid = example_state();
    invalid.framework_transactions[1] = invalid.framework_transactions[0];
    check(backend::android17::os::detail::CreateHandoff(invalid, &error) == -1, "reject ambiguous framework transaction codes");
    invalid = example_state();
    invalid.framework_layouts = {};
    check(backend::android17::os::detail::CreateHandoff(invalid, &error) == -1, "v6 requires both legacy native ELF reader images");
    invalid = example_state();
    invalid.framework_layouts.configuration.capture_count = 0;
    check(backend::android17::os::detail::CreateHandoff(invalid, &error) == -1, "handoff requires a bounds-producing configuration reader");
    invalid = example_state();
    invalid.rect_codec = {};
    check(codec::CreateHandoff(invalid, &error) == -1, "handoff requires the generated typed codec artifact");
    invalid = example_state();
    invalid.rect_codec_file.reset();
    check(codec::CreateHandoff(invalid, &error) == -1, "handoff requires the original sealed typed codec descriptor");
    invalid = example_state();
    invalid.rect_codec.schema_id[0] = 'b';
    check(codec::CreateHandoff(invalid, &error) == -1, "typed artifact identity must match its read-only ELF identity");
}

void test_handoff_identity() noexcept {
    // ParseLaunchArgs consumes inherited code descriptors. Isolate each case
    // in a child and leave through _exit, as a replacement image would: the
    // fixture's pre-exec C++ owners must not destruct those same raw fds again.
    for (int scenario = 0; scenario < 6; ++scenario) {
        const pid_t child = fork();
        check(child >= 0, "fork isolated inherited-descriptor identity test");
        if (child < 0) continue;
        if (child == 0) {
            int pipe_fds[2];
            if (pipe(pipe_fds) != 0) _exit(120);
            auto state = example_state(pipe_fds[1]);
            const auto original = code_descriptors(state);
            if (scenario == 1) ++state.pid;
            if (scenario == 4) ++state.uid;
            std::string error;
            const int handoff = scenario == 3 || scenario == 5 ? mutable_handoff(state) : backend::android17::os::detail::CreateHandoff(state, &error);
            if (handoff < 0) _exit(121);
            if (scenario == 2) close(pipe_fds[1]);
            if (scenario == 5 && (!patch_word(handoff, keepalive_fd_offset, static_cast<std::uint32_t>(handoff)) || !seal(handoff)))
                _exit(127);
            backend::android17::os::detail::LaunchOptions options;
            const bool parsed = parse({"native", "--handoff-fd=" + std::to_string(handoff)}, &options, &error);
            if (scenario == 0) {
                if (!parsed || options.mode != backend::android17::os::detail::LaunchMode::Handoff || options.handoff_fd != handoff)
                    _exit(122);
                for (const auto* program : {&options.state.framework_layouts.application_info,
                                           &options.state.framework_layouts.configuration}) {
                    const int descriptor = backend::android17::os::detail::NativeParcelFileDescriptor(*program);
                    if (descriptor < 0 || (fcntl(descriptor, F_GETFD) & FD_CLOEXEC) == 0) _exit(123);
                }
                const int codec_descriptor = options.state.rect_codec_file->descriptor();
                if (codec_descriptor < 0 || (fcntl(codec_descriptor, F_GETFD) & FD_CLOEXEC) == 0) _exit(125);
            } else if (parsed) {
                _exit(124);
            } else {
                for (const int descriptor : original)
                    if (fcntl(descriptor, F_GETFD) < 0) _exit(126);
            }
            _exit(0);
        }
        int status = 0;
        pid_t waited;
        do { waited = waitpid(child, &status, 0); } while (waited < 0 && errno == EINTR);
        const std::array descriptions{
            "matching identity adopts all three inherited libraries and restores close-on-exec",
            "reject transfer into a different PID",
            "reject a keepalive descriptor lost during handoff",
            "reject an unsealed launch record before adopting library descriptors",
            "reject transfer into a different UID without consuming code descriptors",
            "reject a Binder keepalive alias of the record before adopting code descriptors"};
        check(waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0, descriptions[scenario]);
    }
}

int handoff_child(int argc, char** argv) noexcept {
    backend::android17::os::detail::LaunchOptions options;
    std::string error;
    if (!backend::android17::os::detail::ParseLaunchArgs(argc, argv, &options, &error)) {
        std::fprintf(stderr, "exec handoff child: %s\n", error.c_str());
        return 101;
    }
    if (options.mode != backend::android17::os::detail::LaunchMode::Handoff || options.state.binder_keepalive_fds.size() != 1) {
        return 102;
    }
    const auto expected = example_state();
    if (options.state.framework_transactions != expected.framework_transactions) return 108;
    if (!backend::android17::os::detail::InstallFrameworkProtocol(options.state.framework_transactions, &error)) return 109;
    if (backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::ActivityManagerAttachApplication) !=
        expected.framework_transactions[0]) return 110;
    if (!same_layouts(options.state.framework_layouts, expected.framework_layouts)) return 111;
    if (!backend::android17::os::detail::InstallNativeParcelLayouts(options.state.framework_layouts, &error)) return 112;
    const auto* installed = backend::android17::os::detail::GetNativeParcelLayouts();
    if (!installed || !same_layouts({installed->application_info.program(), installed->configuration.program()},
                                  expected.framework_layouts)) return 113;
    // These callback addresses are created by the replacement image. The
    // inherited native functions contain only offsets into this function table.
    const auto callback = +[](backend::android17::os::detail::NativeParcelFrame* frame, uint32_t destination, uint32_t flags) noexcept -> int32_t {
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
    if (!same_codec(options.state.rect_codec, expected.rect_codec)) return 116;
    auto module = codec::CodecModule::load(options.state.rect_codec,
        options.state.rect_codec_file->descriptor(), codec_schema);
    if (!module) return 117;
    using Entry = javaless_codec_status (*)(javaless_codec_call*, std::int32_t*) noexcept;
    const auto entry = reinterpret_cast<Entry>((*module)->entry("javaless_codec_v1_fixture_first"));
    std::int32_t value = 0;
    if (!entry || entry(nullptr, &value) != JAVALESS_CODEC_OK || value != codec_fixture_value) return 118;
    close(options.handoff_fd);
    // A pipe stands in for the inherited Linux descriptor here. This checks
    // exec/FD mechanics; it does not claim to exercise Android's Binder driver.
    const char result = 'K';
    return write(options.state.binder_keepalive_fds[0], &result, 1) == 1 ? 0 : 103;
}

void test_real_exec() noexcept {
    int pipe_fds[2];
    if (pipe(pipe_fds) != 0) {
        check(false, "create real exec fixture pipe");
        return;
    }
    const pid_t child = fork();
    if (child == -1) {
        check(false, "fork real exec test process");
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
        const auto state = example_state(keepalive);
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
    check(received, "state, same PID, and non-CLOEXEC duplicate survive a real exec");
    if (ready <= 0) kill(child, SIGKILL);
    close(pipe_fds[0]);
    int status = 0;
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    check(waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0,
          "real exec child validates handoff and exits successfully");
}

}  // namespace

extern "C" javaless_codec_status javaless_codec_v1_read_i32(javaless_codec_call*, std::int32_t* value) noexcept {
    *value = codec_fixture_value;
    return JAVALESS_CODEC_OK;
}

int main(int argc, char** argv) noexcept {
    if (argc >= 2 && std::strncmp(argv[1], "--handoff-fd=", 13) == 0) {
        return handoff_child(argc, argv);
    }
    test_wrapper_parsing();
    test_pid_report();
    test_record();
    test_codec_descriptor_failures();
    test_handoff_identity();
    test_real_exec();
    std::printf("bootstrap_state_test: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
