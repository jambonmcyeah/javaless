#pragma once

#include <backend/contracts/os/codec_module.hpp>

#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace sdk::os {

// These operations decode the bounded interchange format in every build. They
// never parse ELF or load native code. Semantic and ELF validation is a separate
// debug-only part of CodecFile/CodecModule, before native loading.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, backend::contracts::os::CodecModule::Artifact::Error>
encode_codec_artifact(const backend::contracts::os::CodecModule::Artifact& artifact) noexcept;

[[nodiscard]] std::expected<backend::contracts::os::CodecModule::Artifact,
    backend::contracts::os::CodecModule::Artifact::Error>
decode_codec_artifact(std::span<const std::uint8_t> bytes) noexcept;

} // namespace sdk::os
