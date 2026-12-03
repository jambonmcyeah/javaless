#pragma once

#include <cstddef>

struct AIBinder;

namespace testing::ndk_host {

// Counts only this host shim's AParcel owners. No JNI, driver or Android objects.
[[nodiscard]] std::size_t live_parcels() noexcept;
[[nodiscard]] std::size_t live_binders() noexcept;
[[nodiscard]] AIBinder* create_binder() noexcept;

} // namespace testing::ndk_host
