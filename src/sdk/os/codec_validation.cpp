#include <sdk/os/detail/codec_validation.hpp>

#ifndef NDEBUG

#include <backend/contracts/os/codec_symbols.hpp>
#include <sdk/os/codec_abi.h>

#include "codec_elf_format.hpp"

#include <algorithm>
#include <string_view>

namespace sdk::os::detail {

std::expected<void, Artifact::Error> validate_codec_artifact(
        const Artifact& artifact, std::size_t page_size) noexcept {
    namespace contract = backend::contracts::os::CodecModule;
    const auto invalid = [](std::string_view message) noexcept {
        return std::unexpected(Artifact::Error{Artifact::Code::invalid_artifact(), "codec artifact", message});
    };
    if (artifact.abi_version != CODEC_ABI_VERSION)
        return std::unexpected(Artifact::Error{Artifact::Code::invalid_abi(), "codec artifact", "ABI version differs"});
    if (artifact.schema_id.size() != 64 || !std::ranges::all_of(artifact.schema_id, [](char c) noexcept {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        })) return invalid("Schema identity must be a complete lowercase SHA-256 digest");
    if (artifact.elf_machine != elf::em_x86_64 && artifact.elf_machine != elf::em_aarch64)
        return invalid("Unsupported ELF architecture");
    if (!artifact.module_name.starts_with("libcodec_") || !artifact.module_name.ends_with(".so") ||
        artifact.module_name.size() > 128 || artifact.module_name.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyz0123456789_.") != std::string::npos)
        return invalid("Invalid generated module name");
    if (artifact.operations.empty() || artifact.operations.size() > Artifact::max_operations)
        return invalid("Invalid operation count");
    for (std::size_t index = 0; index < artifact.operations.size(); ++index) {
        const auto& name = artifact.operations[index];
        if (!name.starts_with("codec_v1_") || name.size() > 1024 ||
            !std::ranges::all_of(name, [](char c) noexcept {
                return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '_';
            }) || name == contract::identity_symbol ||
            std::ranges::find(contract::bridge_symbols, name) != contract::bridge_symbols.end() ||
            std::find(artifact.operations.begin(), artifact.operations.begin() + index, name) !=
                artifact.operations.begin() + index)
            return invalid("Invalid, duplicate, or reserved operation symbol");
    }
    return validate_codec_elf(artifact, page_size);
}

} // namespace sdk::os::detail

#endif // !NDEBUG
