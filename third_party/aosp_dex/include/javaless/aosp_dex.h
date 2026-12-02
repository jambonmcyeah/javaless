#pragma once

#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "dex/dex_file.h"

namespace javaless::aosp_dex {

using DexFiles = std::vector<std::unique_ptr<const art::DexFile>>;

// Opens every logical DEX in one standard DEX container, including version 041.
// ART verifies the file structure and checksum before any file is returned.
// Each returned file keeps the supplied immutable byte owner alive. This does
// not verify instruction widths or Java method semantics; callers must perform
// the bounded instruction walk before using ART's unchecked operand accessors.
[[nodiscard]] std::expected<DexFiles, std::string> open_memory(
    std::shared_ptr<const std::vector<std::uint8_t>> bytes,
    std::string_view location);

}  // namespace javaless::aosp_dex
