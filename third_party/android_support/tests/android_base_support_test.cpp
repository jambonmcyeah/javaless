#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/parsebool.h>
#include <android-base/properties.h>
#include <android-base/stringprintf.h>
#include <android-base/strings.h>
#include <android-base/threads.h>
#include <android-base/unique_fd.h>

#include <array>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>

#include <fcntl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

int checks = 0;
int failures = 0;

void check(bool condition, const char* description) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", description);
    }
}

void test_strings() noexcept {
    check(android::base::StringPrintf("%s:%d", "binder", 37) == "binder:37",
          "selected StringPrintf implementation");
    std::string_view driver = "/dev/binder";
    check(android::base::ConsumePrefix(&driver, "/dev/") && driver == "binder",
          "Binder driver prefix removal");
    check(!android::base::ConsumePrefix(&driver, "/dev/") && driver == "binder",
          "missing prefix leaves string view unchanged");
    check(android::base::Trim(" \t boot-id\n") == "boot-id", "ashmem boot-id trimming");
    check(android::base::ParseBool("true") == android::base::ParseBoolResult::kTrue,
          "boolean property value parsing");
    check(android::base::ParseBool("not-a-boolean") == android::base::ParseBoolResult::kError,
          "invalid boolean value rejected");
}

void test_file_ownership() noexcept {
    std::array<int, 2> descriptors{};
    const int pipe_result = ::pipe(descriptors.data());
    check(pipe_result == 0, "create test pipe");
    if (pipe_result != 0) {
        return;
    }
    android::base::unique_fd input(descriptors[0]);
    android::base::unique_fd output(descriptors[1]);
    const int original = output.get();
    auto transferred = std::move(output);
    check(output.get() == -1 && transferred.get() == original, "unique_fd transfers ownership");
    const std::string data = "owned Binder bytes";
    check(android::base::WriteFully(transferred, data.data(), data.size()), "complete pipe write");
    transferred.reset();
    errno = 0;
    check(::fcntl(original, F_GETFD) == -1 && errno == EBADF, "reset closes owned descriptor");
    std::string result(data.size(), '\0');
    check(android::base::ReadFully(input, result.data(), result.size()) && result == data,
          "complete pipe read");
    char extra = '\0';
    check(!android::base::ReadFully(input, &extra, 1), "short read is reported");
    const int released = input.release();
    check(input.get() == -1 && ::fcntl(released, F_GETFD) != -1, "release transfers descriptor");
    android::base::unique_fd reclaimed(released);

    android::base::unique_fd reopened(::open("/proc/self/status", O_RDONLY | O_CLOEXEC));
    check(reopened.ok(), "open proc status");
    std::string status;
    check(android::base::ReadFdToString(reopened, &status) && status.find("Name:") != std::string::npos,
          "selected file reader reads real proc data");
    std::string target;
    check(android::base::Readlink("/proc/self/exe", &target) && !target.empty(),
          "selected readlink follows real executable link");
}

void test_host_properties() noexcept {
#if !defined(__BIONIC__)
    const auto key = android::base::StringPrintf("javaless.base.test.%d", ::getpid());
    check(android::base::GetProperty(key, "missing") == "missing", "missing host property default");
    check(android::base::SetProperty(key, "true"), "upstream host property assignment");
    check(android::base::GetBoolProperty(key, false), "upstream host boolean property");
    check(android::base::SetProperty(key, "37"), "replace mutable host property");
    check(android::base::GetIntProperty(key, -1, 0, 40) == 37, "bounded host integer property");
    check(android::base::GetIntProperty(key, -1, 0, 10) == -1,
          "out-of-range host property falls back");
#endif
}

void test_fatal_logging() noexcept {
    std::array<int, 2> descriptors{};
    const int pipe_result = ::pipe(descriptors.data());
    check(pipe_result == 0, "create diagnostic pipe");
    if (pipe_result != 0) {
        return;
    }
    android::base::unique_fd input(descriptors[0]);
    android::base::unique_fd output(descriptors[1]);
    const pid_t child = ::fork();
    check(child >= 0, "fork fatal-check probe");
    if (child == 0) {
        input.reset();
        const rlimit no_core{0, 0};
        (void)::setrlimit(RLIMIT_CORE, &no_core);
        if (::dup2(output.get(), STDERR_FILENO) == -1) {
            ::_exit(126);
        }
        output.reset();
        android::base::SetMinimumLogSeverity(android::base::FATAL);
        LOG(INFO) << "must be suppressed";
        CHECK(false) << "retained fatal check";
        ::_exit(125);
    }
    output.reset();
    if (child < 0) {
        return;
    }
    std::string diagnostic;
    check(android::base::ReadFdToString(input, &diagnostic), "collect fatal diagnostic");
    int status = 0;
    check(::waitpid(child, &status, 0) == child && WIFSIGNALED(status) &&
              WTERMSIG(status) == SIGABRT,
          "fatal CHECK still aborts");
#if !defined(__ANDROID__)
    check(diagnostic.find("retained fatal check") != std::string::npos,
          "fatal diagnostic reaches stderr");
#endif
    check(diagnostic.find("must be suppressed") == std::string::npos,
          "minimum severity suppresses nonfatal output");
}

}  // namespace

int main() noexcept {
    test_strings();
    test_file_ownership();
    test_host_properties();
    check(android::base::GetThreadId() > 0, "real native thread ID");
    test_fatal_logging();
    std::printf("Shared Android support: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
