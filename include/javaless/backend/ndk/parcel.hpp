#pragma once

#include <javaless/backend/parcel.hpp>
#include <javaless/core/owned.hpp>

#include <android/binder_parcel.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace jl::backend::ndk {

class ParcelReader;
class ParcelWriter;
using ParcelErrorCode = semantic::ParcelErrorCode;
using ParcelError = semantic::ParcelError<>;

template<class T>
using ParcelResult = std::expected<T, ParcelError>;

inline constexpr std::size_t default_max_parcel_string_bytes = 1024 * 1024;

// A non-owning view of one public NDK AParcel. Factories return an explicit
// owner; copying the view preserves identity without retaining or deleting it.
class [[clang::trivial_abi]] Parcel final {
public:
    using Error = ParcelError;
    using Reader = ParcelReader;
    using Writer = ParcelWriter;
    constexpr Parcel() noexcept = default;

    [[nodiscard]] static ParcelResult<owned<Parcel>> create() noexcept;
    // Object-free, in-memory Parcel bytes only. Rejects unaligned lengths:
    // AParcel_unmarshal would otherwise silently append alignment padding.
    [[nodiscard]] static ParcelResult<owned<Parcel>> from_bytes(std::span<const std::uint8_t> bytes) noexcept;
    [[nodiscard]] [[clang::always_inline]] inline AParcel* native_handle() const noexcept { return parcel_; }
    [[clang::always_inline]] void release() noexcept {
        if (auto* previous = std::exchange(parcel_, nullptr)) AParcel_delete(previous);
    }

private:
    explicit Parcel(AParcel* parcel) noexcept : parcel_(parcel) {}
    AParcel* parcel_ = nullptr;
};

static_assert(Reference<Parcel>);
static_assert(sizeof(Parcel) == sizeof(AParcel*));
static_assert(sizeof(owned<Parcel>) == sizeof(AParcel*));
static_assert(!std::is_copy_constructible_v<owned<Parcel>>);

// Borrows the parcel and its mutable cursor. Lifetime and exclusive cursor/data
// access belong to the caller. The initial read limit never grows; changing the
// parcel's size invalidates this view. Construct a new view after any writes.
class ParcelReader final {
public:
    using Error = ParcelError;
    explicit ParcelReader(const AParcel* parcel) noexcept;
    explicit ParcelReader(Parcel parcel) noexcept : ParcelReader(parcel.native_handle()) {}
    [[nodiscard]] [[clang::always_inline]] inline const AParcel* native_handle() const noexcept { return parcel_; }
    [[nodiscard]] std::int32_t position() const noexcept;
    [[nodiscard]] [[clang::always_inline]] inline std::int32_t size() const noexcept { return limit_; }

    // Shares the native cursor, with a tighter upper read bound. This is not an
    // independent cursor or a lower-bound slice; seeking still uses absolute
    // positions. Native-size invalidation remains tied to the original parcel.
    [[nodiscard]] ParcelResult<ParcelReader> bounded(std::int32_t end_position) const noexcept;

    [[nodiscard]] ParcelResult<void> set_position(std::int32_t position) noexcept;
    [[nodiscard]] ParcelResult<void> skip_bytes(std::int64_t bytes) noexcept;
    [[nodiscard]] ParcelResult<std::int32_t> read_i32() noexcept;
    [[nodiscard]] ParcelResult<std::int64_t> read_i64() noexcept;
    [[nodiscard]] ParcelResult<bool> read_bool() noexcept;
    [[nodiscard]] ParcelResult<float> read_float() noexcept;
    [[nodiscard]] ParcelResult<double> read_double() noexcept;
    // UTF-8 result, converted by the public NDK API. max_bytes excludes NUL.
    // Strings require a two-byte-aligned cursor; malformed non-null strings
    // cannot become successful null results through NDK's allocator callback.
    [[nodiscard]] ParcelResult<std::optional<std::string>> read_string(
        std::size_t max_bytes = default_max_parcel_string_bytes) noexcept;

private:
    [[nodiscard]] ParcelResult<std::int32_t> require_bytes(std::int64_t bytes) const noexcept;
    template<class T, auto Read>
    [[nodiscard]] ParcelResult<T> read_value(std::int32_t bytes) noexcept;

    const AParcel* parcel_;
    std::int32_t limit_;
    std::int32_t original_size_;
};

// Borrows an AParcel without owning it. Writes may grow it, but seeking may only
// revisit [0, size()]. Follow NDK's same-sequence restriction when overwriting;
// never overwrite Binder or file-descriptor objects through this interface.
class ParcelWriter final {
public:
    using Error = ParcelError;
    explicit ParcelWriter(AParcel* parcel) noexcept : parcel_(parcel) {}
    explicit ParcelWriter(Parcel parcel) noexcept : ParcelWriter(parcel.native_handle()) {}
    [[nodiscard]] [[clang::always_inline]] inline AParcel* native_handle() const noexcept { return parcel_; }
    [[nodiscard]] std::int32_t position() const noexcept;
    [[nodiscard]] std::int32_t size() const noexcept;
    [[nodiscard]] ParcelResult<void> set_position(std::int32_t position) noexcept;
    [[nodiscard]] ParcelResult<void> write_i32(std::int32_t value) noexcept;
    [[nodiscard]] ParcelResult<void> write_i64(std::int64_t value) noexcept;
    [[nodiscard]] ParcelResult<void> write_bool(bool value) noexcept;
    [[nodiscard]] ParcelResult<void> write_float(float value) noexcept;
    [[nodiscard]] ParcelResult<void> write_double(double value) noexcept;
    // max_bytes excludes NUL. A bounded temporary copy provides the C string
    // required by NDK; UTF-8/UTF-16 wire conversion remains with the platform.
    [[nodiscard]] ParcelResult<void> write_string(std::optional<std::string_view> value,
        std::size_t max_bytes = default_max_parcel_string_bytes) noexcept;

private:
    [[nodiscard]] ParcelResult<std::int32_t> require_space(std::int64_t bytes) const noexcept;
    template<class T, auto Write>
    [[nodiscard]] ParcelResult<void> write_value(T value, std::int32_t bytes) noexcept;

    AParcel* parcel_;
};

static_assert(backend::Parcel<Parcel>);
static_assert(backend::ParcelReader<ParcelReader, Parcel>);
static_assert(backend::ParcelWriter<ParcelWriter, Parcel>);

} // namespace jl::backend::ndk
