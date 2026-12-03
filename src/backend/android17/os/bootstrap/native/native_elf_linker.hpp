#pragma once

#include "backend/android17/os/parcel/native_parcel.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace backend::android17::os::detail {

struct NativeElfImage {
    std::string module_name;
    std::vector<std::uint8_t> bytes;
};

// Both functions belong exclusively to bootstrap/host compiler tests. LLVM's
// ELF reader validates the linked image before any loader may run its code.
// Ordinary LLD errors are returned. Internal fatal errors may terminate the
// bootstrap; LLVM crash recovery stays disabled to preserve ART signal handlers.
[[nodiscard]] std::expected<NativeElfImage, std::string> link_native_parcel_elf(
    std::span<const std::uint8_t> object, NativeParcelArchitecture architecture);

[[nodiscard]] std::expected<void, std::string> validate_native_parcel_elf(
    std::span<const std::uint8_t> image, std::string_view module_name,
    NativeParcelArchitecture architecture);

}  // namespace backend::android17::os::detail
