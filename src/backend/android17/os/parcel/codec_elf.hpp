#pragma once

#include "backend/android17/os/parcel/codec_module.hpp"

namespace backend::android17::os::detail {

// Validate the deliberately narrow ELF format emitted by the codec linker
// before dlopen can execute relocations or initialization code. This contains
// no LLVM dependency and runs again on the inherited artifact after exec.
// The supported format is little-endian ELF64, GNU hash and explicit-addend
// relocations; other ELF extensions require an intentional policy update.
[[nodiscard]] std::expected<void, CodecModuleError> validate_codec_elf(
    const CodecArtifact& artifact) noexcept;

} // namespace backend::android17::os::detail
