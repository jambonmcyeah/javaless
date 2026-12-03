#include <sdk/os/codec_artifact.hpp>

#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace sdk::os {
namespace {

using Artifact = backend::contracts::os::CodecModule::Artifact;

// This is the serialized artifact version, independent of Android versions.
constexpr std::uint32_t artifact_magic = UINT32_C(0x434F4443);
constexpr std::uint32_t artifact_version = 1;
constexpr std::size_t max_symbol_bytes = 1024;

[[nodiscard]] std::unexpected<Artifact::Error> invalid(std::string_view message) noexcept {
    return std::unexpected(Artifact::Error{Artifact::Code::invalid_artifact(), "codec artifact format", message});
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
        const auto size = u32();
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

std::expected<std::vector<std::uint8_t>, Artifact::Error>
encode_codec_artifact(const Artifact& artifact) noexcept {
    if (artifact.schema_id.size() > 64 || artifact.module_name.size() > 128 ||
        artifact.operations.size() > Artifact::max_operations || artifact.image.size() > Artifact::max_image_bytes)
        return invalid("Artifact fields exceed the bounded interchange format");
    std::size_t encoded_size = 8 * sizeof(std::uint32_t) + artifact.schema_id.size() +
        artifact.module_name.size() + artifact.image.size();
    for (const auto& operation : artifact.operations) {
        if (operation.size() > max_symbol_bytes) return invalid("Operation name exceeds the format bound");
        encoded_size += sizeof(std::uint32_t) + operation.size();
    }
    // All additions above are bounded by fixed format limits, before allocation.
    if (encoded_size > Artifact::max_encoded_bytes) return invalid("Encoded artifact exceeds its bound");
    std::vector<std::uint8_t> out;
    out.reserve(encoded_size);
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
    return out;
}

std::expected<Artifact, Artifact::Error> decode_codec_artifact(std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.size() > Artifact::max_encoded_bytes) return invalid("Encoded artifact exceeds its bound");
    Cursor input(bytes);
    const auto magic = input.u32();
    const auto version = input.u32();
    const auto abi = input.u32();
    const auto machine = input.u32();
    if (!magic || !version || !abi || !machine || *magic != artifact_magic || *version != artifact_version ||
        *machine > std::numeric_limits<std::uint16_t>::max()) return invalid("Invalid artifact header");
    Artifact artifact;
    artifact.abi_version = *abi;
    artifact.elf_machine = static_cast<std::uint16_t>(*machine);
    if (!input.text(artifact.schema_id, 64) || !input.text(artifact.module_name, 128))
        return invalid("Truncated or oversized identity strings");
    const auto count = input.u32();
    if (!count || *count > Artifact::max_operations) return invalid("Invalid operation count");
    artifact.operations.resize(*count);
    for (auto& name : artifact.operations) {
        if (!input.text(name, max_symbol_bytes)) return invalid("Truncated or oversized operation name");
    }
    const auto image_size = input.u32();
    if (!image_size || *image_size != input.remaining().size() || *image_size > Artifact::max_image_bytes)
        return invalid("Truncated, oversized, or trailing ELF bytes");
    artifact.image.assign(input.remaining().begin(), input.remaining().end());
    return artifact;
}

} // namespace sdk::os
