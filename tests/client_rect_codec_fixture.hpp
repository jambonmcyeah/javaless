#pragma once

#include "backend/android17/os/parcel/codec_module.hpp"

#include <cstddef>
#include <expected>
#include <string_view>

namespace tests {

// ClientTransaction's existing fake Parcel/Binder transport is a separate host
// ABI. This fixture executes the actual generated Rect ELF over that transport;
// production uses rect_codec.cpp and CodecCall, covered by native codec tests.
[[nodiscard]] std::expected<void, backend::android17::os::detail::CodecModuleError>
install_client_rect_codec_fixture(std::string_view artifact_path) noexcept;
[[nodiscard]] std::size_t client_rect_codec_calls() noexcept;

} // namespace tests
