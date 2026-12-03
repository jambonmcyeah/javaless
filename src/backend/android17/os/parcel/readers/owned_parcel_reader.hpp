#pragma once

#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string_view>

namespace backend::android17::os::detail {

enum class ParcelReadErrorCode : std::uint8_t {
    sample_too_large,
    missing_owner,
    unexpected_sample_size,
    truncated_scalar,
    truncated_field,
    invalid_string_request,
    missing_string_prefix,
    unaligned_string16,
    inconsistent_string_prefix,
    invalid_string8,
    invalid_string16,
    unexpected_string_cursor,
    native_failure,
};

// Failure data is bounded and allocation-free; message() returns static text.
struct ParcelReadError {
    ParcelReadErrorCode code = ParcelReadErrorCode::native_failure;
    std::int32_t byte_position = 0;
    std::int32_t native_status = 0;

    [[nodiscard]] std::string_view message() const noexcept;
};

template <class Value>
using ParcelReadResult = std::expected<Value, ParcelReadError>;

// Owns an independent object-free marshalled sample through vendored AOSP Parcel.
// This API never accepts a platform Parcel/AParcel, Binder object table or FD.
// Invalid input and native status errors are reported; allocation failures and
// unexpected dependency exceptions terminate at the noexcept boundary.
class OwnedParcelReader final {
public:
    OwnedParcelReader() noexcept;
    ~OwnedParcelReader() noexcept;
    OwnedParcelReader(const OwnedParcelReader&) = delete;
    OwnedParcelReader& operator=(const OwnedParcelReader&) = delete;
    OwnedParcelReader(OwnedParcelReader&&) noexcept;
    OwnedParcelReader& operator=(OwnedParcelReader&&) noexcept;

    [[nodiscard]] static ParcelReadResult<OwnedParcelReader> from_bytes(
        std::span<const std::uint8_t> bytes) noexcept;

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] std::int32_t position() const noexcept;
    [[nodiscard]] std::int32_t size() const noexcept;
    [[nodiscard]] ParcelReadResult<std::int32_t> read_i32() noexcept;
    [[nodiscard]] ParcelReadResult<std::int64_t> read_i64() noexcept;
    [[nodiscard]] ParcelReadResult<void> skip_bytes(std::int64_t count) noexcept;

    // The caller already consumed the non-null length and applied its own unit
    // budget. Recheck that prefix and body before AOSP validates the terminator.
    // No pointer into the Parcel is exposed.
    [[nodiscard]] ParcelReadResult<void> read_string_payload(
        std::uint32_t unit_size, std::int32_t units) noexcept;

private:
    struct Impl;
    [[nodiscard]] ParcelReadError error(ParcelReadErrorCode code,
                                        std::int32_t native_status = 0) const noexcept;
    [[nodiscard]] ParcelReadResult<void> require_bytes(
        std::int64_t count, ParcelReadErrorCode code) const noexcept;

    std::unique_ptr<Impl> impl_;
};

}  // namespace backend::android17::os::detail
