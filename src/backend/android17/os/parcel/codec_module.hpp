#pragma once

#include <backend/android17/os/codec_abi.h>
#include <core/owned.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace backend::android17::os::detail {

inline constexpr std::size_t max_codec_image_bytes = 2 * 1024 * 1024;
inline constexpr std::size_t max_codec_artifact_bytes = 4 * 1024 * 1024;

// Only values and the complete validated ELF cross exec. Neither the schema's
// bootstrap objects nor any function pointer is serialized.
struct CodecArtifact {
    std::uint32_t abi_version = JAVALESS_CODEC_ABI_VERSION;
    std::uint16_t elf_machine = 0;
    std::string schema_id;
    std::string module_name;
    std::vector<std::string> operations;
    std::vector<std::uint8_t> image;
};

class [[clang::trivial_abi]] CodecModuleErrorCode final {
public:
    [[nodiscard]] static constexpr CodecModuleErrorCode invalid_artifact() noexcept { return CodecModuleErrorCode{Kind::invalid_artifact}; }
    [[nodiscard]] static constexpr CodecModuleErrorCode invalid_abi() noexcept { return CodecModuleErrorCode{Kind::invalid_abi}; }
    [[nodiscard]] static constexpr CodecModuleErrorCode system_failure() noexcept { return CodecModuleErrorCode{Kind::system_failure}; }
    [[nodiscard]] static constexpr CodecModuleErrorCode loader_failure() noexcept { return CodecModuleErrorCode{Kind::loader_failure}; }
    [[nodiscard]] static constexpr CodecModuleErrorCode missing_symbol() noexcept { return CodecModuleErrorCode{Kind::missing_symbol}; }
    friend constexpr bool operator==(CodecModuleErrorCode, CodecModuleErrorCode) noexcept = default;

private:
    enum class Kind { invalid_artifact, invalid_abi, system_failure, loader_failure, missing_symbol };
    explicit constexpr CodecModuleErrorCode(Kind value) noexcept : value_(value) {}
    Kind value_;
};

struct CodecModuleError {
    CodecModuleErrorCode code;
    std::string operation;
    std::string message;
    int system_code = 0;
};

class [[clang::trivial_abi]] CodecFile final {
public:
    constexpr CodecFile() noexcept = default;
    // Both factories validate immutable seals and exact artifact bytes first.
    // adopt transfers the supplied descriptor only on success; duplicate
    // preserves the caller's ownership and returns an independent CLOEXEC FD.
    [[nodiscard]] static std::expected<core::owned<CodecFile>, CodecModuleError> adopt(
        const CodecArtifact&, int descriptor) noexcept;
    [[nodiscard]] static std::expected<core::owned<CodecFile>, CodecModuleError> duplicate(
        const CodecArtifact&, int descriptor) noexcept;
    [[nodiscard]] constexpr int descriptor() const noexcept { return descriptor_; }
    [[nodiscard]] std::expected<void, CodecModuleError> inherit(bool enabled) const noexcept;
    void release() noexcept;

private:
    friend std::expected<core::owned<CodecFile>, CodecModuleError> seal_codec_artifact(const CodecArtifact&) noexcept;
    explicit constexpr CodecFile(int descriptor) noexcept : descriptor_(descriptor) {}
    int descriptor_ = -1;
};

[[nodiscard]] std::expected<void, CodecModuleError> validate_codec_artifact(const CodecArtifact&) noexcept;
[[nodiscard]] std::expected<void, CodecModuleError> validate_codec_descriptor(
    const CodecArtifact&, int descriptor) noexcept;
[[nodiscard]] std::expected<std::vector<std::uint8_t>, CodecModuleError> encode_codec_artifact(const CodecArtifact&) noexcept;
[[nodiscard]] std::expected<CodecArtifact, CodecModuleError> decode_codec_artifact(std::span<const std::uint8_t>) noexcept;

// Bootstrap creates the immutable descriptor. Loading after exec requires that
// inherited descriptor and compares it with the validated artifact; the loader
// never reconstructs executable bytes in a new file.
[[nodiscard]] std::expected<core::owned<CodecFile>, CodecModuleError> seal_codec_artifact(const CodecArtifact&) noexcept;

class [[clang::trivial_abi]] CodecModule final {
public:
    constexpr CodecModule() noexcept = default;
    [[nodiscard]] static std::expected<core::owned<CodecModule>, CodecModuleError> load(
        const CodecArtifact&, int inherited_descriptor, std::string_view expected_schema_id) noexcept;
    // The generated wrapper supplies its static schema identity at load and
    // binds each exact operation name to its generated function type once.
    // Artifact ordering cannot change which function receives a typed cast.
    // Entries and schema views expire when the module owner is released.
    [[nodiscard]] void* entry(std::string_view exact_symbol) const noexcept;
    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] std::string_view schema_id() const noexcept;
    void release() noexcept;

private:
    struct State;
    explicit constexpr CodecModule(State* state) noexcept : state_(state) {}
    State* state_ = nullptr;
};

static_assert(core::Reference<CodecFile> && core::Reference<CodecModule>);

} // namespace backend::android17::os::detail
