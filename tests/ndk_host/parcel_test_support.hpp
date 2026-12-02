#pragma once

#include <cstddef>

namespace javaless::testing::ndk_host {

// Counts only this host shim's AParcel owners. No JNI, driver or Android objects.
[[nodiscard]] std::size_t live_parcels() noexcept;

} // namespace javaless::testing::ndk_host
