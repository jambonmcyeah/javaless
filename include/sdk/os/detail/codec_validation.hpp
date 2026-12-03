#pragma once

#ifndef NDEBUG

#include <backend/contracts/os/codec_module.hpp>

#include <cstddef>
#include <expected>

namespace sdk::os::detail {

using Artifact = backend::contracts::os::CodecModule::Artifact;

// Debug frontend policy over portable bytes. The caller supplies the native
// page size through its selected ModuleLoader; this code has no OS dependency.
[[nodiscard]] std::expected<void, Artifact::Error> validate_codec_artifact(
    const Artifact& artifact, std::size_t page_size) noexcept;
[[nodiscard]] std::expected<void, Artifact::Error> validate_codec_elf(
    const Artifact& artifact, std::size_t page_size) noexcept;

} // namespace sdk::os::detail

#endif // !NDEBUG
