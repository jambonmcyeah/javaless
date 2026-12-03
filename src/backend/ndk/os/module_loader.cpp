#include <backend/ndk/os/module_loader.hpp>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <limits>
#include <linux/memfd.h>
#include <string>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <utility>

#if defined(__ANDROID__)
#include <android/dlext.h>
#endif

namespace backend::ndk::os {
namespace {

constexpr int immutable_seals = F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL;

[[nodiscard]] std::unexpected<ModuleLoader::Error> system_error(std::string_view operation) noexcept {
    const int code = errno;
    return std::unexpected(ModuleLoader::Error{ModuleLoader::Status::system_failure(),
        operation, std::strerror(code), code});
}

[[nodiscard]] std::unexpected<ModuleLoader::Error> invalid_descriptor(std::string_view operation) noexcept {
    return std::unexpected(ModuleLoader::Error{ModuleLoader::Status::invalid_descriptor(),
        operation, "No open module descriptor", EBADF});
}

} // namespace

ModuleLoader::Error::Error(Status status, std::string_view operation_name,
        std::string_view diagnostic, int native) noexcept : code(status), system_code(native) {
    operation_size_ = std::min(operation_name.size(), operation_.size());
    message_size_ = std::min(diagnostic.size(), message_.size());
    std::copy_n(operation_name.begin(), operation_size_, operation_.begin());
    std::copy_n(diagnostic.begin(), message_size_, message_.begin());
}

std::expected<core::owned<ModuleLoader::File>, ModuleLoader::Error>
ModuleLoader::File::adopt(int descriptor) noexcept {
    if (descriptor < 0) return invalid_descriptor("adopt module descriptor");
    if (::fcntl(descriptor, F_GETFD) < 0) return system_error("adopt module descriptor");
    return core::owned<File>::adopt(File(descriptor));
}

std::expected<core::owned<ModuleLoader::File>, ModuleLoader::Error>
ModuleLoader::File::duplicate(int descriptor) noexcept {
    const int copy = ::fcntl(descriptor, F_DUPFD_CLOEXEC, 0);
    if (copy < 0) return system_error("duplicate module descriptor");
    return core::owned<File>::adopt(File(copy));
}

std::expected<core::owned<ModuleLoader::File>, ModuleLoader::Error>
ModuleLoader::File::create() noexcept {
    const int descriptor = static_cast<int>(::syscall(SYS_memfd_create, "codec", MFD_CLOEXEC | MFD_ALLOW_SEALING));
    if (descriptor < 0) return system_error("create module descriptor");
    return core::owned<File>::adopt(File(descriptor));
}

std::expected<void, ModuleLoader::Error> ModuleLoader::File::inherit(bool enabled) const noexcept {
    const int flags = ::fcntl(descriptor_, F_GETFD);
    if (flags < 0 || ::fcntl(descriptor_, F_SETFD, enabled ? flags & ~FD_CLOEXEC : flags | FD_CLOEXEC) < 0)
        return system_error("set module descriptor inheritance");
    return {};
}

std::expected<bool, ModuleLoader::Error> ModuleLoader::File::immutable() const noexcept {
    const int seals = ::fcntl(descriptor_, F_GET_SEALS);
    if (seals < 0) return system_error("read module descriptor seals");
    return (seals & immutable_seals) == immutable_seals;
}

std::expected<std::size_t, ModuleLoader::Error> ModuleLoader::File::size() const noexcept {
    struct stat status{};
    if (::fstat(descriptor_, &status) != 0) return system_error("stat module descriptor");
    if (status.st_size < 0 || static_cast<std::uint64_t>(status.st_size) > std::numeric_limits<std::size_t>::max()) {
        return std::unexpected(Error{Status::system_failure(), "stat module descriptor",
            "Native file length is not representable", EOVERFLOW});
    }
    return static_cast<std::size_t>(status.st_size);
}

std::expected<std::size_t, ModuleLoader::Error> ModuleLoader::File::read(
        std::size_t offset, std::span<std::uint8_t> output) const noexcept {
    if (offset > static_cast<std::size_t>(std::numeric_limits<off_t>::max())) {
        return std::unexpected(Error{Status::system_failure(), "read module descriptor",
            "Native file offset is not representable", EOVERFLOW});
    }
    ssize_t count;
    do { count = ::pread(descriptor_, output.data(), output.size(), static_cast<off_t>(offset)); }
    while (count < 0 && errno == EINTR);
    if (count < 0) return system_error("read module descriptor");
    return static_cast<std::size_t>(count);
}

std::expected<std::size_t, ModuleLoader::Error> ModuleLoader::File::write(
        std::size_t offset, std::span<const std::uint8_t> bytes) const noexcept {
    if (offset > static_cast<std::size_t>(std::numeric_limits<off_t>::max())) {
        return std::unexpected(Error{Status::system_failure(), "write module descriptor",
            "Native file offset is not representable", EOVERFLOW});
    }
    ssize_t count;
    do { count = ::pwrite(descriptor_, bytes.data(), bytes.size(), static_cast<off_t>(offset)); }
    while (count < 0 && errno == EINTR);
    if (count < 0) return system_error("write module descriptor");
    if (count == 0 && !bytes.empty()) {
        return std::unexpected(Error{Status::system_failure(), "write module descriptor",
            "Native write made no progress", EIO});
    }
    return static_cast<std::size_t>(count);
}

std::expected<void, ModuleLoader::Error> ModuleLoader::File::seal() const noexcept {
    if (::fcntl(descriptor_, F_ADD_SEALS, immutable_seals) < 0) return system_error("seal module descriptor");
    return {};
}

void ModuleLoader::File::release() noexcept {
    const int descriptor = std::exchange(descriptor_, -1);
    if (descriptor >= 0) (void)::close(descriptor);
}

std::expected<core::owned<ModuleLoader::Library>, ModuleLoader::Error>
ModuleLoader::Library::open(core::owned<File> file, std::string_view name) noexcept {
    if (file.get().descriptor() < 0) return invalid_descriptor("load module");
    if (name.find('\0') != std::string_view::npos) {
        return std::unexpected(Error{Status::loader_failure(), "load module", "Native library name contains NUL"});
    }
    (void)::dlerror();
#if defined(__ANDROID__)
    const std::string terminated(name);
    android_dlextinfo extension{};
    extension.flags = ANDROID_DLEXT_USE_LIBRARY_FD;
    extension.library_fd = file.get().descriptor();
    void* library = ::android_dlopen_ext(terminated.c_str(), RTLD_NOW | RTLD_LOCAL, &extension);
#else
    // Host oracle only. Android always loads the inherited descriptor directly;
    // it never reopens /proc/self/fd or reconstructs executable bytes.
    const std::string path = "/proc/self/fd/" + std::to_string(file.get().descriptor());
    void* library = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
    if (!library) {
        const char* reason = ::dlerror();
        return std::unexpected(Error{Status::loader_failure(), "load module",
            reason ? reason : "Platform loader returned no diagnostic"});
    }
    return core::owned<Library>::adopt(Library{library, file.detach()});
}

std::expected<void*, ModuleLoader::Error> ModuleLoader::Library::symbol(std::string_view name) const noexcept {
    if (!library_ || name.find('\0') != std::string_view::npos) {
        return std::unexpected(Error{Status::missing_symbol(), name, "No library or invalid symbol name"});
    }
    const std::string terminated(name);
    (void)::dlerror();
    void* address = ::dlsym(library_, terminated.c_str());
    const char* reason = ::dlerror();
    if (reason || !address) {
        return std::unexpected(Error{Status::missing_symbol(), name, reason ? reason : "Entrypoint is null"});
    }
    return address;
}

void ModuleLoader::Library::release() noexcept {
    if (void* library = std::exchange(library_, nullptr)) (void)::dlclose(library);
    file_.release();
}

bool ModuleLoader::is_process_machine(std::uint16_t machine) noexcept {
#if defined(__aarch64__)
    return machine == EM_AARCH64;
#elif defined(__x86_64__)
    return machine == EM_X86_64;
#else
    (void)machine;
    return false;
#endif
}

std::expected<std::size_t, ModuleLoader::Error> ModuleLoader::page_size() noexcept {
    const long size = ::sysconf(_SC_PAGESIZE);
    if (size <= 0) return system_error("query native page size");
    return static_cast<std::size_t>(size);
}

} // namespace backend::ndk::os
