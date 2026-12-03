#pragma once

#include <javaless/backend/ndk/parcel.hpp>

#include <cstdint>
#include <utility>
#include <vector>

namespace execapp::test {

// Owns the test-only AParcel representation, including intentionally truncated
// byte counts. Production Parcel::from_bytes rejects unaligned input because
// real AParcel_unmarshal pads it; these malformed transport fixtures must not
// acquire that padding. All interpretation uses the shared NDK ParcelReader.
class ParcelFixture final {
public:
    explicit ParcelFixture(std::vector<std::uint8_t> bytes,
                           std::int32_t position = 0) noexcept {
        parcel_.bytes = std::move(bytes);
        parcel_.position = position;
    }

    ParcelFixture(const ParcelFixture&) noexcept = delete;
    ParcelFixture& operator=(const ParcelFixture&) noexcept = delete;
    ParcelFixture(ParcelFixture&&) noexcept = delete;
    ParcelFixture& operator=(ParcelFixture&&) noexcept = delete;

    [[nodiscard]] jl::backend::ndk::ParcelReader reader() const noexcept {
        return jl::backend::ndk::ParcelReader(&parcel_);
    }
    [[nodiscard]] const AParcel* native_handle() const noexcept { return &parcel_; }

private:
    AParcel parcel_;
};

}  // namespace execapp::test
