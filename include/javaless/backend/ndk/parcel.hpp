#pragma once

#include <javaless/backend/parcel.hpp>
#include <javaless/core/ref.hpp>

#include <android/binder_parcel.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace jl::backend::ndk {

class ParcelReader;
class ParcelWriter;
struct ParcelDomain {};
using ParcelErrorCode = semantic::ParcelErrorCode<ParcelDomain>;
using ParcelError = semantic::ParcelError<ParcelDomain>;

template<class T>
using ParcelResult = std::expected<T, ParcelError>;

inline constexpr std::size_t default_max_parcel_string_bytes = 1024 * 1024;

// Owns exactly one public NDK AParcel. Unexpected dependency/allocation
// exceptions terminate at the noexcept boundary; reported failures stay typed.
class [[clang::trivial_abi]] Parcel final {
public:
    using Domain = ParcelDomain;
    using Reader = ParcelReader;
    using Writer = ParcelWriter;
    inline static constexpr bool enable_resource_ref = true;
    explicit Parcel(borrowed<Parcel> source) noexcept : parcel_(source(&Parcel::parcel_)) {}
    Parcel() noexcept = default;
    ~Parcel() noexcept;
    Parcel(const Parcel&) = delete;
    Parcel& operator=(const Parcel&) = delete;
    Parcel(Parcel&& other) noexcept;
    Parcel& operator=(Parcel&& other) noexcept;

    [[nodiscard]] static ParcelResult<Parcel> create() noexcept;
    // Object-free, in-memory Parcel bytes only. Rejects unaligned lengths:
    // AParcel_unmarshal would otherwise silently append alignment padding.
    [[nodiscard]] static ParcelResult<Parcel> from_bytes(std::span<const std::uint8_t> bytes) noexcept;
    [[nodiscard]] [[clang::always_inline]] inline AParcel* native_handle() const noexcept { return parcel_; }
    [[nodiscard]] AParcel* release() noexcept;

private:
    explicit Parcel(AParcel* parcel) noexcept : parcel_(parcel) {}
    AParcel* parcel_ = nullptr;
};

static_assert(sizeof(Parcel) == sizeof(AParcel*));

} // namespace jl::backend::ndk

namespace jl {
static_assert(ResourceReferenceOwner<backend::ndk::Parcel>);
static_assert(sizeof(ref<backend::ndk::Parcel>) == sizeof(AParcel*));
} // namespace jl

namespace jl::backend::ndk {

// Borrows the parcel and its mutable cursor. Lifetime and exclusive cursor/data
// access belong to the caller. The initial read limit never grows; changing the
// parcel's size invalidates this view. Construct a new view after any writes.
class ParcelReader final {
public:
    using Domain = ParcelDomain;
    explicit ParcelReader(const AParcel* parcel) noexcept;
    explicit ParcelReader(ref<const Parcel> parcel) noexcept : ParcelReader(parcel->native_handle()) {}
    [[nodiscard]] [[clang::always_inline]] inline const AParcel* native_handle() const noexcept { return parcel_; }
    [[nodiscard]] std::int32_t position() const noexcept;
    [[nodiscard]] [[clang::always_inline]] inline std::int32_t size() const noexcept { return limit_; }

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
};

// Borrows an AParcel without owning it. Writes may grow it, but seeking may only
// revisit [0, size()]. Follow NDK's same-sequence restriction when overwriting;
// never overwrite Binder or file-descriptor objects through this interface.
class ParcelWriter final {
public:
    using Domain = ParcelDomain;
    explicit ParcelWriter(AParcel* parcel) noexcept : parcel_(parcel) {}
    explicit ParcelWriter(ref<const Parcel> parcel) noexcept : ParcelWriter(parcel->native_handle()) {}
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
