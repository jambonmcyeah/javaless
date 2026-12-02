#pragma once

#include <javaless/core/build.hpp>

#include <android/binder_parcel.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace javaless::ndk {

enum class ParcelErrorCode {
    null_parcel,
    invalid_argument,
    out_of_bounds,
    data_changed,
    invalid_data,
    allocation_limit,
    native_failure,
};

struct ParcelError {
    ParcelErrorCode code;
    binder_status_t native_status;
    std::int32_t position;
    const char* detail; // Static diagnostic text; no owned allocation.

    [[nodiscard]] std::string_view message() const noexcept { return detail ? detail : ""; }
};

template<class T>
using ParcelResult = std::expected<T, ParcelError>;

inline constexpr std::size_t default_max_parcel_string_bytes = 1024 * 1024;

// Owns exactly one public NDK AParcel. Unexpected dependency/allocation
// exceptions terminate at the noexcept boundary; reported failures stay typed.
class Parcel final {
public:
    Parcel() noexcept = default;
    ~Parcel() noexcept = default;
    Parcel(const Parcel&) = delete;
    Parcel& operator=(const Parcel&) = delete;
    Parcel(Parcel&& other) noexcept = default;
    Parcel& operator=(Parcel&& other) noexcept = default;

    [[nodiscard]] static ParcelResult<Parcel> create() noexcept;
    // Object-free, in-memory Parcel bytes only. Rejects unaligned lengths:
    // AParcel_unmarshal would otherwise silently append alignment padding.
    [[nodiscard]] static ParcelResult<Parcel> from_bytes(std::span<const std::uint8_t> bytes) noexcept;
    [[nodiscard]] AParcel* native_handle() const noexcept { return parcel_.get(); }
    [[nodiscard]] AParcel* release() noexcept { return parcel_.release(); }

private:
    explicit Parcel(AParcel* parcel) noexcept : parcel_(parcel) {}
    std::unique_ptr<AParcel, decltype([](AParcel* parcel) noexcept { AParcel_delete(parcel); })> parcel_;
};

static_assert(sizeof(Parcel) == sizeof(AParcel*));

// Borrows the parcel and its mutable cursor. Lifetime and exclusive cursor/data
// access belong to the caller. The initial read limit never grows; changing the
// parcel's size invalidates this view. Construct a new view after any writes.
class ParcelReader final {
public:
    explicit ParcelReader(const AParcel* parcel) noexcept;
    [[nodiscard]] const AParcel* native_handle() const noexcept { return parcel_; }
    [[nodiscard]] std::int32_t position() const noexcept;
    [[nodiscard]] std::int32_t size() const noexcept { return limit_; }

    [[nodiscard]] ParcelResult<void> set_position(std::int32_t position) noexcept;
    [[nodiscard]] ParcelResult<void> skip_bytes(std::int64_t bytes) noexcept;
    [[nodiscard]] ParcelResult<std::int32_t> read_i32() noexcept;
    [[nodiscard]] ParcelResult<std::int64_t> read_i64() noexcept;
    [[nodiscard]] ParcelResult<bool> read_bool() noexcept;
    [[nodiscard]] ParcelResult<float> read_float() noexcept;
    [[nodiscard]] ParcelResult<double> read_double() noexcept;
    [[nodiscard]] ParcelResult<std::optional<std::string>> read_string(
        std::size_t max_bytes = default_max_parcel_string_bytes) noexcept;

private:
    [[nodiscard]] ParcelResult<std::int32_t> require_bytes(std::int64_t bytes) const noexcept;
    template<class T, auto Read>
    [[nodiscard]] ParcelResult<T> read_value(std::int32_t bytes) noexcept;

    const AParcel* parcel_;
    std::int32_t limit_;
};

// Borrows an AParcel without owning it. Writes may grow it, but seeking may only
// revisit [0, size()]. Follow NDK's same-sequence restriction when overwriting;
// never overwrite Binder or file-descriptor objects through this interface.
class ParcelWriter final {
public:
    explicit ParcelWriter(AParcel* parcel) noexcept : parcel_(parcel) {}
    [[nodiscard]] AParcel* native_handle() const noexcept { return parcel_; }
    [[nodiscard]] std::int32_t position() const noexcept;
    [[nodiscard]] std::int32_t size() const noexcept;
    [[nodiscard]] ParcelResult<void> set_position(std::int32_t position) noexcept;
    [[nodiscard]] ParcelResult<void> write_i32(std::int32_t value) noexcept;
    [[nodiscard]] ParcelResult<void> write_i64(std::int64_t value) noexcept;
    [[nodiscard]] ParcelResult<void> write_bool(bool value) noexcept;
    [[nodiscard]] ParcelResult<void> write_float(float value) noexcept;
    [[nodiscard]] ParcelResult<void> write_double(double value) noexcept;
    [[nodiscard]] ParcelResult<void> write_string(std::optional<std::string_view> value,
        std::size_t max_bytes = default_max_parcel_string_bytes) noexcept;

private:
    [[nodiscard]] ParcelResult<std::int32_t> require_space(std::int64_t bytes) const noexcept;
    template<class T, auto Write>
    [[nodiscard]] ParcelResult<void> write_value(T value, std::int32_t bytes) noexcept;

    AParcel* parcel_;
};

} // namespace javaless::ndk
