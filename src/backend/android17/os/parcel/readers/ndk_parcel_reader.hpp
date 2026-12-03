#pragma once

#include "backend/android17/os/parcel/parcel_wire.hpp"

#include <android/binder_parcel.h>

#include <cstdint>
#include <string>

namespace backend::android17::os::detail {

// Borrows a live NDK Parcel for one synchronous reader invocation. The caller
// retains its ownership and must not concurrently mutate its contents/cursor.
// Capture the initial bound: AParcel_setDataPosition alone is not a bounds check.
class NdkParcelReader final : public parcel_wire::Reader {
public:
    explicit NdkParcelReader(const AParcel* parcel);

    [[nodiscard]] const AParcel* parcel() const noexcept { return parcel_; }
    [[nodiscard]] int32_t position() const override;
    [[nodiscard]] int32_t size() const override { return size_; }
    int32_t i32() override;
    int64_t i64() override;
    void skipBytes(int64_t count) override;
    void field(const std::string& name) override;
    [[noreturn]] void fail(const std::string& message) const override;
    void captureRect(const parcel_wire::Rect&) override;

    [[nodiscard]] bool has_bounds() const noexcept { return has_bounds_; }
    [[nodiscard]] const parcel_wire::Rect& bounds() const noexcept { return bounds_; }

private:
    void check(binder_status_t status, const char* operation) const;

    const AParcel* parcel_;
    int32_t size_;
    std::string field_;
    int32_t field_start_ = 0;
    bool has_bounds_ = false;
    parcel_wire::Rect bounds_{};
};

}  // namespace backend::android17::os::detail
