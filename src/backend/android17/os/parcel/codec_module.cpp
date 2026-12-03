#include "backend/android17/os/parcel/codec_module.hpp"

#include "backend/android17/os/parcel/codec_elf.hpp"
#include "backend/android17/os/parcel/codec_symbols.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <limits>
#include <linux/memfd.h>
#include <memory>
#include <optional>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <utility>

#if defined(__ANDROID__)
#include <android/dlext.h>
#endif

namespace backend::android17::os::detail {
namespace {

constexpr std::uint32_t artifact_magic = UINT32_C(0x43443137);
constexpr std::uint32_t artifact_version = 1;
constexpr std::size_t max_symbol_bytes = 1024;
constexpr int immutable_seals = F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL;

[[nodiscard]] std::unexpected<CodecModuleError> invalid(std::string message) noexcept {
    return std::unexpected(CodecModuleError{CodecModuleErrorCode::invalid_artifact(), "codec artifact", std::move(message)});
}

[[nodiscard]] std::unexpected<CodecModuleError> system_error(std::string operation) noexcept {
    const int code = errno;
    return std::unexpected(CodecModuleError{CodecModuleErrorCode::system_failure(),
        std::move(operation), std::strerror(code), code});
}

[[nodiscard]] bool identifier(std::string_view value) noexcept {
    return !value.empty() && value.size() <= max_symbol_bytes &&
        std::ranges::all_of(value, [](char c) noexcept {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '_';
        });
}

[[nodiscard]] std::uint16_t process_machine() noexcept {
#if defined(__aarch64__)
    return EM_AARCH64;
#elif defined(__x86_64__)
    return EM_X86_64;
#else
    return EM_NONE;
#endif
}

class Descriptor final {
public:
    explicit Descriptor(int value = -1) noexcept : value_(value) {}
    ~Descriptor() noexcept { if (value_ >= 0) (void)::close(value_); }
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;
    Descriptor(Descriptor&& other) noexcept : value_(std::exchange(other.value_, -1)) {}
    [[nodiscard]] int get() const noexcept { return value_; }
    [[nodiscard]] int detach() noexcept { return std::exchange(value_, -1); }
private:
    int value_;
};

class Library final {
public:
    explicit Library(void* value = nullptr) noexcept : value_(value) {}
    ~Library() noexcept { if (value_) (void)::dlclose(value_); }
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;
    [[nodiscard]] void* get() const noexcept { return value_; }
    [[nodiscard]] void* detach() noexcept { return std::exchange(value_, nullptr); }
private:
    void* value_;
};

[[nodiscard]] std::expected<void, CodecModuleError> validate_file(
    const CodecArtifact& artifact, int descriptor) noexcept {
    const int seals = ::fcntl(descriptor, F_GET_SEALS);
    if (seals < 0 || (seals & immutable_seals) != immutable_seals)
        return invalid("loading requires the original immutable sealed memfd");
    struct stat status {};
    if (::fstat(descriptor, &status) != 0) return system_error("stat codec memfd");
    if (!S_ISREG(status.st_mode) || status.st_size < 0 ||
        static_cast<std::uint64_t>(status.st_size) != artifact.image.size())
        return invalid("sealed file size differs from the compiled artifact");
    std::array<std::uint8_t, 16384> buffer{};
    std::size_t position = 0;
    while (position < artifact.image.size()) {
        const auto remaining = std::min(buffer.size(), artifact.image.size() - position);
        const auto count = ::pread(descriptor, buffer.data(), remaining, static_cast<off_t>(position));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) return system_error("read codec memfd");
        if (count == 0 || std::memcmp(buffer.data(), artifact.image.data() + position,
                                     static_cast<std::size_t>(count)) != 0)
            return invalid("sealed file differs from the compiled artifact");
        position += static_cast<std::size_t>(count);
    }
    return {};
}

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value) noexcept {
    for (unsigned shift = 0; shift < 32; shift += 8) out.push_back(static_cast<std::uint8_t>(value >> shift));
}

void put_text(std::vector<std::uint8_t>& out, std::string_view text) noexcept {
    put_u32(out, static_cast<std::uint32_t>(text.size()));
    out.insert(out.end(), text.begin(), text.end());
}

class Cursor final {
public:
    explicit Cursor(std::span<const std::uint8_t> bytes) noexcept : bytes_(bytes) {}
    [[nodiscard]] std::optional<std::uint32_t> u32() noexcept {
        if (bytes_.size() < sizeof(std::uint32_t)) return std::nullopt;
        std::uint32_t result = 0;
        for (unsigned i = 0; i < sizeof(result); ++i) result |= std::uint32_t{bytes_[i]} << (i * 8);
        bytes_ = bytes_.subspan(sizeof(result));
        return result;
    }
    [[nodiscard]] bool text(std::string& out, std::size_t maximum) noexcept {
        auto size = u32();
        if (!size || *size > maximum || *size > bytes_.size()) return false;
        out.assign(reinterpret_cast<const char*>(bytes_.data()), *size);
        bytes_ = bytes_.subspan(*size);
        return true;
    }
    [[nodiscard]] std::span<const std::uint8_t> remaining() const noexcept { return bytes_; }
private:
    std::span<const std::uint8_t> bytes_;
};

} // namespace

struct CodecModule::State {
    struct Entry {
        std::string name;
        void* address;
    };
    int descriptor = -1;
    void* library = nullptr;
    std::string schema;
    std::vector<Entry> entries;
    ~State() noexcept {
        if (library) (void)::dlclose(library);
        if (descriptor >= 0) (void)::close(descriptor);
    }
};

std::expected<void, CodecModuleError> validate_codec_artifact(const CodecArtifact& artifact) noexcept {
    if (artifact.abi_version != JAVALESS_CODEC_ABI_VERSION)
        return std::unexpected(CodecModuleError{CodecModuleErrorCode::invalid_abi(), "codec artifact", "ABI version differs"});
    if (artifact.schema_id.size() != 64 || !std::ranges::all_of(artifact.schema_id, [](char c) noexcept {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        })) return invalid("schema identity must be a complete lowercase SHA-256 digest");
    if (artifact.elf_machine != EM_X86_64 && artifact.elf_machine != EM_AARCH64)
        return invalid("unsupported ELF architecture");
    if (!artifact.module_name.starts_with("libjavaless_parcel_") || !artifact.module_name.ends_with(".so") ||
        artifact.module_name.size() > 128 || artifact.module_name.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyz0123456789_.") != std::string::npos)
        return invalid("invalid generated module name");
    if (artifact.operations.empty() || artifact.operations.size() > max_codec_operations)
        return invalid("invalid operation count");
    for (std::size_t i = 0; i < artifact.operations.size(); ++i) {
        const auto& name = artifact.operations[i];
        if (!identifier(name) || !name.starts_with("javaless_codec_v1_") || name == codec_identity_symbol ||
            std::ranges::find(codec_bridge_symbols, name) != codec_bridge_symbols.end() ||
            std::find(artifact.operations.begin(), artifact.operations.begin() + i, name) != artifact.operations.begin() + i)
            return invalid("invalid, duplicate, or reserved operation symbol");
    }
    return validate_codec_elf(artifact);
}

std::expected<std::vector<std::uint8_t>, CodecModuleError> encode_codec_artifact(const CodecArtifact& artifact) noexcept {
    auto valid = validate_codec_artifact(artifact);
    if (!valid) return std::unexpected(valid.error());
    std::vector<std::uint8_t> out;
    put_u32(out, artifact_magic);
    put_u32(out, artifact_version);
    put_u32(out, artifact.abi_version);
    put_u32(out, artifact.elf_machine);
    put_text(out, artifact.schema_id);
    put_text(out, artifact.module_name);
    put_u32(out, static_cast<std::uint32_t>(artifact.operations.size()));
    for (const auto& name : artifact.operations) put_text(out, name);
    put_u32(out, static_cast<std::uint32_t>(artifact.image.size()));
    out.insert(out.end(), artifact.image.begin(), artifact.image.end());
    if (out.size() > max_codec_artifact_bytes) return invalid("encoded artifact exceeds its bound");
    return out;
}

std::expected<CodecArtifact, CodecModuleError> decode_codec_artifact(std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.size() > max_codec_artifact_bytes) return invalid("encoded artifact exceeds its bound");
    Cursor input(bytes);
    auto magic = input.u32();
    auto version = input.u32();
    auto abi = input.u32();
    auto machine = input.u32();
    if (!magic || !version || !abi || !machine || *magic != artifact_magic || *version != artifact_version ||
        *machine > std::numeric_limits<std::uint16_t>::max()) return invalid("invalid artifact header");
    CodecArtifact artifact;
    artifact.abi_version = *abi;
    artifact.elf_machine = static_cast<std::uint16_t>(*machine);
    if (!input.text(artifact.schema_id, 64) || !input.text(artifact.module_name, 128))
        return invalid("invalid artifact identity strings");
    auto count = input.u32();
    if (!count || *count == 0 || *count > max_codec_operations) return invalid("invalid operation count");
    artifact.operations.resize(*count);
    for (auto& name : artifact.operations) if (!input.text(name, max_symbol_bytes)) return invalid("invalid operation name");
    auto image_size = input.u32();
    if (!image_size || *image_size != input.remaining().size() || *image_size > max_codec_image_bytes)
        return invalid("truncated, oversized, or trailing ELF bytes");
    artifact.image.assign(input.remaining().begin(), input.remaining().end());
    auto valid = validate_codec_artifact(artifact);
    if (!valid) return std::unexpected(valid.error());
    return artifact;
}

std::expected<core::owned<CodecFile>, CodecModuleError> seal_codec_artifact(const CodecArtifact& artifact) noexcept {
    auto valid = validate_codec_artifact(artifact);
    if (!valid) return std::unexpected(valid.error());
    Descriptor file(static_cast<int>(::syscall(SYS_memfd_create, "javaless-codec", MFD_CLOEXEC | MFD_ALLOW_SEALING)));
    if (file.get() < 0) return system_error("create codec memfd");
    std::size_t offset = 0;
    while (offset < artifact.image.size()) {
        const auto count = ::pwrite(file.get(), artifact.image.data() + offset,
                                   artifact.image.size() - offset, static_cast<off_t>(offset));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) return system_error("write codec memfd");
        if (count == 0) return invalid("writing codec memfd made no progress");
        offset += static_cast<std::size_t>(count);
    }
    if (::fcntl(file.get(), F_ADD_SEALS, immutable_seals) < 0) return system_error("seal codec memfd");
    return core::owned<CodecFile>::adopt(CodecFile{file.detach()});
}

std::expected<void, CodecModuleError> CodecFile::inherit(bool enabled) const noexcept {
    const int flags = ::fcntl(descriptor_, F_GETFD);
    if (flags < 0 || ::fcntl(descriptor_, F_SETFD, enabled ? flags & ~FD_CLOEXEC : flags | FD_CLOEXEC) < 0)
        return system_error("set codec memfd inheritance");
    return {};
}

std::expected<void, CodecModuleError> validate_codec_descriptor(
    const CodecArtifact& artifact, int descriptor) noexcept {
    auto valid = validate_codec_artifact(artifact);
    if (!valid) return std::unexpected(std::move(valid.error()));
    return validate_file(artifact, descriptor);
}

std::expected<core::owned<CodecFile>, CodecModuleError> CodecFile::adopt(
    const CodecArtifact& artifact, int descriptor) noexcept {
    auto valid = validate_codec_descriptor(artifact, descriptor);
    if (!valid) return std::unexpected(std::move(valid.error()));
    return core::owned<CodecFile>::adopt(CodecFile{descriptor});
}

std::expected<core::owned<CodecFile>, CodecModuleError> CodecFile::duplicate(
    const CodecArtifact& artifact, int descriptor) noexcept {
    Descriptor copy(::fcntl(descriptor, F_DUPFD_CLOEXEC, 0));
    if (copy.get() < 0) return system_error("duplicate codec memfd");
    auto valid = validate_codec_descriptor(artifact, copy.get());
    if (!valid) return std::unexpected(std::move(valid.error()));
    return core::owned<CodecFile>::adopt(CodecFile{copy.detach()});
}

void CodecFile::release() noexcept {
    const int value = std::exchange(descriptor_, -1);
    if (value >= 0) (void)::close(value);
}

std::expected<core::owned<CodecModule>, CodecModuleError> CodecModule::load(
    const CodecArtifact& artifact, int inherited_descriptor, std::string_view expected_schema_id) noexcept {
    if (expected_schema_id != artifact.schema_id)
        return std::unexpected(CodecModuleError{CodecModuleErrorCode::invalid_abi(),
            "codec schema", "artifact differs from the generated wrapper's static schema identity"});
    auto valid = validate_codec_artifact(artifact);
    if (!valid) return std::unexpected(valid.error());
    if (artifact.elf_machine != process_machine()) return invalid("module architecture differs from the current process");
    Descriptor file(::fcntl(inherited_descriptor, F_DUPFD_CLOEXEC, 0));
    if (file.get() < 0) return system_error("retain inherited codec memfd");
    auto checked = validate_file(artifact, file.get());
    if (!checked) return std::unexpected(checked.error());
    (void)::dlerror();
#if defined(__ANDROID__)
    android_dlextinfo extension{};
    extension.flags = ANDROID_DLEXT_USE_LIBRARY_FD;
    extension.library_fd = file.get();
    Library library(::android_dlopen_ext(artifact.module_name.c_str(), RTLD_NOW | RTLD_LOCAL, &extension));
#else
    const std::string path = "/proc/self/fd/" + std::to_string(file.get());
    Library library(::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL));
#endif
    if (!library.get()) {
        const char* reason = ::dlerror();
        return std::unexpected(CodecModuleError{CodecModuleErrorCode::loader_failure(),
            "load sealed codec", reason ? reason : "platform loader returned no diagnostic"});
    }
    (void)::dlerror();
    const void* identity_address = ::dlsym(library.get(), codec_identity_symbol.data());
    if (::dlerror() || !identity_address)
        return std::unexpected(CodecModuleError{CodecModuleErrorCode::missing_symbol(), "codec identity", "missing ABI identity"});
    javaless_codec_identity identity{};
    static_assert(sizeof(identity) == codec_identity_size);
    std::memcpy(&identity, identity_address, sizeof(identity));
    if (identity.abi_version != artifact.abi_version || identity.record_size != sizeof(identity) ||
        std::memcmp(identity.schema_id, artifact.schema_id.data(), sizeof(identity.schema_id)) != 0)
        return std::unexpected(CodecModuleError{CodecModuleErrorCode::invalid_abi(), "codec identity", "generated schema or ABI differs"});
    auto state = std::make_unique<State>();
    state->schema = artifact.schema_id;
    state->entries.reserve(artifact.operations.size());
    for (const auto& operation : artifact.operations) {
        (void)::dlerror();
        void* symbol = ::dlsym(library.get(), operation.c_str());
        const char* reason = ::dlerror();
        if (reason || !symbol)
            return std::unexpected(CodecModuleError{CodecModuleErrorCode::missing_symbol(),
                operation, reason ? reason : "entrypoint is null"});
        state->entries.push_back(State::Entry{operation, symbol});
    }
    state->library = library.detach();
    state->descriptor = file.detach();
    return core::owned<CodecModule>::adopt(CodecModule{state.release()});
}

void* CodecModule::entry(std::string_view exact_symbol) const noexcept {
    if (!state_) return nullptr;
    const auto entry = std::ranges::find(state_->entries, exact_symbol, &State::Entry::name);
    return entry != state_->entries.end() ? entry->address : nullptr;
}
std::size_t CodecModule::size() const noexcept { return state_ ? state_->entries.size() : 0; }
std::string_view CodecModule::schema_id() const noexcept { return state_ ? state_->schema : std::string_view{}; }
void CodecModule::release() noexcept { delete std::exchange(state_, nullptr); }

} // namespace backend::android17::os::detail
