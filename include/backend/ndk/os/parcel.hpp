#pragma once

#include <backend/contracts/os/codec_parcel.hpp>
#include <core/owned.hpp>

#include <android/binder_parcel.h>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace backend::ndk::os {

namespace detail {
template<class T>
concept ParcelScalar = std::same_as<T, std::int32_t> || std::same_as<T, std::int64_t> ||
    std::same_as<T, bool> || std::same_as<T, float> || std::same_as<T, double>;

template<class T>
concept ParcelArrayElement = std::same_as<T, std::int8_t> || std::same_as<T, std::int32_t> ||
    std::same_as<T, std::int64_t> || std::same_as<T, float> || std::same_as<T, double>;
} // namespace detail

class ParcelReader;
class ParcelWriter;
inline constexpr std::size_t default_max_parcel_string_bytes = 1024 * 1024;
inline constexpr std::size_t default_max_parcel_array_elements = 4096;

// A non-owning view of one public NDK AParcel. Factories return an explicit
// owner; copying the view preserves identity without retaining or deleting it.
class [[clang::trivial_abi]] Parcel final {
public:
    // These diagnostics belong to this concrete Parcel component. Generic
    // consumers retain this exact Error type through the portable contract.
    class [[clang::trivial_abi]] ErrorCode final {
    public:
        [[nodiscard]] static constexpr ErrorCode null_parcel() noexcept { return ErrorCode(Value::null_parcel); }
        [[nodiscard]] static constexpr ErrorCode invalid_argument() noexcept { return ErrorCode(Value::invalid_argument); }
        [[nodiscard]] static constexpr ErrorCode out_of_bounds() noexcept { return ErrorCode(Value::out_of_bounds); }
        [[nodiscard]] static constexpr ErrorCode data_changed() noexcept { return ErrorCode(Value::data_changed); }
        [[nodiscard]] static constexpr ErrorCode invalid_data() noexcept { return ErrorCode(Value::invalid_data); }
        [[nodiscard]] static constexpr ErrorCode allocation_limit() noexcept { return ErrorCode(Value::allocation_limit); }
        [[nodiscard]] static constexpr ErrorCode native_failure() noexcept { return ErrorCode(Value::native_failure); }
        [[clang::always_inline]] friend inline constexpr bool operator==(ErrorCode, ErrorCode) noexcept = default;

    private:
        enum class Value { null_parcel, invalid_argument, out_of_bounds, data_changed, invalid_data, allocation_limit, native_failure };
        explicit constexpr ErrorCode(Value value) noexcept : value_(value) {}
        Value value_;
    };

    struct Error {
        ErrorCode code;
        std::int32_t native_status;
        std::int32_t position;
        const char* detail; // Implementation-owned static text; outlives every copied error.

        [[nodiscard]] [[clang::always_inline]] inline std::string_view message() const noexcept {
            return detail ? detail : "";
        }
    };

    class [[clang::trivial_abi]] Binder final {
    public:
        constexpr Binder() noexcept = default;
        [[nodiscard, clang::always_inline]] static Binder borrow(AIBinder* binder) noexcept {
            return Binder{binder};
        }
        [[nodiscard, clang::always_inline]] bool valid() const noexcept { return binder_ != nullptr; }
        [[nodiscard, clang::always_inline]] AIBinder* native_handle() const noexcept { return binder_; }
        void release() noexcept;
    private:
        explicit Binder(AIBinder* binder) noexcept : binder_(binder) {}
        AIBinder* binder_ = nullptr;
    };

    class [[clang::trivial_abi]] FileDescriptor final {
    public:
        constexpr FileDescriptor() noexcept = default;
        [[nodiscard, clang::always_inline]] bool valid() const noexcept { return descriptor_ >= 0; }
        [[nodiscard, clang::always_inline]] std::int32_t descriptor() const noexcept { return descriptor_; }
        void release() noexcept;
    private:
        friend class Parcel;
        explicit FileDescriptor(std::int32_t descriptor) noexcept : descriptor_(descriptor) {}
        std::int32_t descriptor_ = -1;
    };

    struct StatusHeader final {
        bool ok;
        std::int32_t exception_code;
        std::int32_t service_specific_error;
        std::int32_t native_status;
    };

    constexpr Parcel() noexcept = default;

    // Borrows an existing native Parcel without acquiring ownership. The
    // caller keeps it alive and serializes access to its shared mutable cursor;
    // destroying or copying this view never deletes or retains the Parcel.
    [[nodiscard, clang::always_inline]] static Parcel borrow(AParcel* parcel) noexcept {
        return Parcel{parcel};
    }

    // One borrowed identity exposes the whole read/write contract. The checked
    // cursor helpers below remain implementation tools for bounded decoders;
    // providers and frontend codecs select this Parcel type only.
    [[nodiscard, clang::always_inline]] inline std::int32_t position() const noexcept;
    [[nodiscard, clang::always_inline]] inline std::int32_t size() const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> set_position(std::int32_t position) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> skip_bytes(std::int64_t bytes) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<std::int32_t, Parcel::Error> read_i32() const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> write_i32(std::int32_t value) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<std::int64_t, Parcel::Error> read_i64() const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> write_i64(std::int64_t value) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<bool, Parcel::Error> read_bool() const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> write_bool(bool value) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<float, Parcel::Error> read_float() const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> write_float(float value) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<double, Parcel::Error> read_double() const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> write_double(double value) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::string>, Parcel::Error> read_string(std::size_t max_bytes = default_max_parcel_string_bytes) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> write_string(std::optional<std::string_view> value, std::size_t max_bytes = default_max_parcel_string_bytes) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::vector<std::int32_t>>, Parcel::Error> read_i32_array(std::size_t max_elements = default_max_parcel_array_elements) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> write_i32_array(std::optional<std::span<const std::int32_t>> value, std::size_t max_elements = default_max_parcel_array_elements) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::vector<std::int64_t>>, Parcel::Error> read_i64_array(std::size_t max_elements = default_max_parcel_array_elements) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> write_i64_array(std::optional<std::span<const std::int64_t>> value, std::size_t max_elements = default_max_parcel_array_elements) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::vector<float>>, Parcel::Error> read_float_array(std::size_t max_elements = default_max_parcel_array_elements) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> write_float_array(std::optional<std::span<const float>> value, std::size_t max_elements = default_max_parcel_array_elements) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::vector<double>>, Parcel::Error> read_double_array(std::size_t max_elements = default_max_parcel_array_elements) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> write_double_array(std::optional<std::span<const double>> value, std::size_t max_elements = default_max_parcel_array_elements) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::vector<std::int8_t>>, Parcel::Error> read_byte_array(std::size_t max_elements = default_max_parcel_array_elements) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> write_byte_array(std::optional<std::span<const std::int8_t>> value, std::size_t max_elements = default_max_parcel_array_elements) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::vector<std::optional<std::string>>>, Parcel::Error> read_string_array(std::size_t max_elements = default_max_parcel_array_elements, std::size_t max_string_bytes = default_max_parcel_string_bytes, std::size_t max_total_bytes = default_max_parcel_string_bytes) const noexcept;
    [[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> write_string_array(std::optional<std::span<const std::optional<std::string_view>>> value, std::size_t max_elements = default_max_parcel_array_elements, std::size_t max_string_bytes = default_max_parcel_string_bytes, std::size_t max_total_bytes = default_max_parcel_string_bytes) const noexcept;

    [[nodiscard]] static std::expected<core::owned<Parcel>, Parcel::Error> create() noexcept;
    // Object-free, in-memory Parcel bytes only. Rejects unaligned lengths:
    // AParcel_unmarshal would otherwise silently append alignment padding.
    [[nodiscard]] static std::expected<core::owned<Parcel>, Parcel::Error> from_bytes(std::span<const std::uint8_t> bytes) noexcept;
    [[nodiscard]] std::expected<core::owned<Binder>, Error> read_binder() const noexcept;
    [[nodiscard]] std::expected<void, Error> write_binder(Binder binder) const noexcept;
    [[nodiscard]] std::expected<core::owned<FileDescriptor>, Error> read_file_descriptor() const noexcept;
    [[nodiscard]] std::expected<void, Error> write_file_descriptor(std::int32_t descriptor) const noexcept;
    [[nodiscard]] std::expected<StatusHeader, Error> read_status_header() const noexcept;
    [[nodiscard]] std::expected<void, Error> write_no_exception() const noexcept;
    [[nodiscard]] [[clang::always_inline]] inline AParcel* native_handle() const noexcept { return parcel_; }
    [[clang::always_inline]] void release() noexcept {
        if (auto* previous = std::exchange(parcel_, nullptr)) AParcel_delete(previous);
    }

private:
    explicit Parcel(AParcel* parcel) noexcept : parcel_(parcel) {}
    AParcel* parcel_ = nullptr;
};

static_assert(core::Reference<Parcel>);
static_assert(sizeof(Parcel) == sizeof(AParcel*));
static_assert(sizeof(core::owned<Parcel>) == sizeof(AParcel*));
static_assert(!std::is_copy_constructible_v<core::owned<Parcel>>);

// Borrows the parcel and its mutable cursor. Lifetime and exclusive cursor/data
// access belong to the caller. The initial read limit never grows; changing the
// parcel's size invalidates this view. Construct a new view after any writes.
class ParcelReader final {
public:
    explicit ParcelReader(const AParcel* parcel) noexcept;
    explicit ParcelReader(Parcel parcel) noexcept : ParcelReader(parcel.native_handle()) {}
    [[nodiscard]] [[clang::always_inline]] inline const AParcel* native_handle() const noexcept { return parcel_; }
    [[nodiscard]] std::int32_t position() const noexcept;
    [[nodiscard]] [[clang::always_inline]] inline std::int32_t size() const noexcept { return limit_; }

    // Shares the native cursor, with a tighter upper read bound. This is not an
    // independent cursor or a lower-bound slice; seeking still uses absolute
    // positions. Native-size invalidation remains tied to the original parcel.
    [[nodiscard]] std::expected<ParcelReader, Parcel::Error> bounded(std::int32_t end_position) const noexcept;

    [[nodiscard]] std::expected<void, Parcel::Error> set_position(std::int32_t position) noexcept;
    [[nodiscard]] std::expected<void, Parcel::Error> skip_bytes(std::int64_t bytes) noexcept;
    [[nodiscard]] std::expected<std::int32_t, Parcel::Error> read_i32() noexcept;
    [[nodiscard]] std::expected<std::int64_t, Parcel::Error> read_i64() noexcept;
    [[nodiscard]] std::expected<bool, Parcel::Error> read_bool() noexcept;
    [[nodiscard]] std::expected<float, Parcel::Error> read_float() noexcept;
    [[nodiscard]] std::expected<double, Parcel::Error> read_double() noexcept;
    // UTF-8 result, converted by the public NDK API. max_bytes excludes NUL.
    // Strings require a two-byte-aligned cursor; malformed non-null strings
    // cannot become successful null results through NDK's allocator callback.
    [[nodiscard]] std::expected<std::optional<std::string>, Parcel::Error> read_string(
        std::size_t max_bytes = default_max_parcel_string_bytes) noexcept;
    [[nodiscard]] std::expected<std::optional<std::vector<std::int32_t>>, Parcel::Error> read_i32_array(
        std::size_t max_elements = default_max_parcel_array_elements) noexcept;
    [[nodiscard]] std::expected<std::optional<std::vector<std::int64_t>>, Parcel::Error> read_i64_array(
        std::size_t max_elements = default_max_parcel_array_elements) noexcept;
    [[nodiscard]] std::expected<std::optional<std::vector<float>>, Parcel::Error> read_float_array(
        std::size_t max_elements = default_max_parcel_array_elements) noexcept;
    [[nodiscard]] std::expected<std::optional<std::vector<double>>, Parcel::Error> read_double_array(
        std::size_t max_elements = default_max_parcel_array_elements) noexcept;
    [[nodiscard]] std::expected<std::optional<std::vector<std::int8_t>>, Parcel::Error> read_byte_array(
        std::size_t max_elements = default_max_parcel_array_elements) noexcept;
    // Preserves null arrays, empty arrays, null elements, and empty strings.
    // Both UTF-8 limits exclude NUL; the aggregate limit bounds all elements.
    [[nodiscard]] std::expected<std::optional<std::vector<std::optional<std::string>>>, Parcel::Error> read_string_array(
        std::size_t max_elements = default_max_parcel_array_elements,
        std::size_t max_string_bytes = default_max_parcel_string_bytes,
        std::size_t max_total_bytes = default_max_parcel_string_bytes) noexcept;

private:
    [[nodiscard]] std::expected<std::int32_t, Parcel::Error> require_bytes(std::int64_t bytes) const noexcept;
    template<detail::ParcelScalar T, auto Read>
    [[nodiscard]] std::expected<T, Parcel::Error> read_value(std::int32_t bytes) noexcept;
    [[nodiscard]] std::expected<std::int32_t, Parcel::Error> array_length(
        std::size_t max_elements, std::int32_t minimum_element_bytes) noexcept;
    template<detail::ParcelArrayElement T, auto Read>
    [[nodiscard]] std::expected<std::optional<std::vector<T>>, Parcel::Error> read_array(std::size_t max_elements) noexcept;

    const AParcel* parcel_;
    std::int32_t limit_;
    std::int32_t original_size_;
};

// Borrows an AParcel without owning it. Writes may grow it, but seeking may only
// revisit [0, size()]. Follow NDK's same-sequence restriction when overwriting;
// never overwrite Binder or file-descriptor objects through this interface.
class ParcelWriter final {
public:
    explicit ParcelWriter(AParcel* parcel) noexcept : parcel_(parcel) {}
    explicit ParcelWriter(Parcel parcel) noexcept : ParcelWriter(parcel.native_handle()) {}
    [[nodiscard]] [[clang::always_inline]] inline AParcel* native_handle() const noexcept { return parcel_; }
    [[nodiscard]] std::int32_t position() const noexcept;
    [[nodiscard]] std::int32_t size() const noexcept;
    [[nodiscard]] std::expected<void, Parcel::Error> set_position(std::int32_t position) noexcept;
    [[nodiscard]] std::expected<void, Parcel::Error> write_i32(std::int32_t value) noexcept;
    [[nodiscard]] std::expected<void, Parcel::Error> write_i64(std::int64_t value) noexcept;
    [[nodiscard]] std::expected<void, Parcel::Error> write_bool(bool value) noexcept;
    [[nodiscard]] std::expected<void, Parcel::Error> write_float(float value) noexcept;
    [[nodiscard]] std::expected<void, Parcel::Error> write_double(double value) noexcept;
    // max_bytes excludes NUL. A bounded temporary copy provides the C string
    // required by NDK; UTF-8/UTF-16 wire conversion remains with the platform.
    [[nodiscard]] std::expected<void, Parcel::Error> write_string(std::optional<std::string_view> value,
        std::size_t max_bytes = default_max_parcel_string_bytes) noexcept;
    [[nodiscard]] std::expected<void, Parcel::Error> write_i32_array(std::optional<std::span<const std::int32_t>> value,
        std::size_t max_elements = default_max_parcel_array_elements) noexcept;
    [[nodiscard]] std::expected<void, Parcel::Error> write_i64_array(std::optional<std::span<const std::int64_t>> value,
        std::size_t max_elements = default_max_parcel_array_elements) noexcept;
    [[nodiscard]] std::expected<void, Parcel::Error> write_float_array(std::optional<std::span<const float>> value,
        std::size_t max_elements = default_max_parcel_array_elements) noexcept;
    [[nodiscard]] std::expected<void, Parcel::Error> write_double_array(std::optional<std::span<const double>> value,
        std::size_t max_elements = default_max_parcel_array_elements) noexcept;
    [[nodiscard]] std::expected<void, Parcel::Error> write_byte_array(std::optional<std::span<const std::int8_t>> value,
        std::size_t max_elements = default_max_parcel_array_elements) noexcept;
    [[nodiscard]] std::expected<void, Parcel::Error> write_string_array(
        std::optional<std::span<const std::optional<std::string_view>>> value,
        std::size_t max_elements = default_max_parcel_array_elements,
        std::size_t max_string_bytes = default_max_parcel_string_bytes,
        std::size_t max_total_bytes = default_max_parcel_string_bytes) noexcept;

private:
    [[nodiscard]] std::expected<std::int32_t, Parcel::Error> require_space(std::int64_t bytes) const noexcept;
    template<detail::ParcelScalar T, auto Write>
    [[nodiscard]] std::expected<void, Parcel::Error> write_value(T value, std::int32_t bytes) noexcept;
    template<detail::ParcelArrayElement T, auto Write>
    [[nodiscard]] std::expected<void, Parcel::Error> write_array(std::optional<std::span<const T>> value,
        std::size_t max_elements) noexcept;

    AParcel* parcel_;
};

[[nodiscard, clang::always_inline]] inline std::int32_t Parcel::position() const noexcept {
    return parcel_ ? AParcel_getDataPosition(parcel_) : -1;
}

[[nodiscard, clang::always_inline]] inline std::int32_t Parcel::size() const noexcept {
    return parcel_ ? AParcel_getDataSize(parcel_) : -1;
}

[[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> Parcel::set_position(std::int32_t position) const noexcept {
    return ParcelWriter{*this}.set_position(position);
}

[[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> Parcel::skip_bytes(std::int64_t bytes) const noexcept {
    return ParcelReader{*this}.skip_bytes(bytes);
}

[[nodiscard, clang::always_inline]] inline std::expected<std::int32_t, Parcel::Error> Parcel::read_i32() const noexcept {
    return ParcelReader{*this}.read_i32();
}

[[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> Parcel::write_i32(std::int32_t value) const noexcept {
    return ParcelWriter{*this}.write_i32(value);
}

[[nodiscard, clang::always_inline]] inline std::expected<std::int64_t, Parcel::Error> Parcel::read_i64() const noexcept {
    return ParcelReader{*this}.read_i64();
}

[[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> Parcel::write_i64(std::int64_t value) const noexcept {
    return ParcelWriter{*this}.write_i64(value);
}

[[nodiscard, clang::always_inline]] inline std::expected<bool, Parcel::Error> Parcel::read_bool() const noexcept {
    return ParcelReader{*this}.read_bool();
}

[[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> Parcel::write_bool(bool value) const noexcept {
    return ParcelWriter{*this}.write_bool(value);
}

[[nodiscard, clang::always_inline]] inline std::expected<float, Parcel::Error> Parcel::read_float() const noexcept {
    return ParcelReader{*this}.read_float();
}

[[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> Parcel::write_float(float value) const noexcept {
    return ParcelWriter{*this}.write_float(value);
}

[[nodiscard, clang::always_inline]] inline std::expected<double, Parcel::Error> Parcel::read_double() const noexcept {
    return ParcelReader{*this}.read_double();
}

[[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> Parcel::write_double(double value) const noexcept {
    return ParcelWriter{*this}.write_double(value);
}

[[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::string>, Parcel::Error> Parcel::read_string(std::size_t max_bytes) const noexcept {
    return ParcelReader{*this}.read_string(max_bytes);
}

[[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> Parcel::write_string(std::optional<std::string_view> value, std::size_t max_bytes) const noexcept {
    return ParcelWriter{*this}.write_string(value, max_bytes);
}

[[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::vector<std::int32_t>>, Parcel::Error> Parcel::read_i32_array(std::size_t max_elements) const noexcept {
    return ParcelReader{*this}.read_i32_array(max_elements);
}

[[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> Parcel::write_i32_array(std::optional<std::span<const std::int32_t>> value, std::size_t max_elements) const noexcept {
    return ParcelWriter{*this}.write_i32_array(value, max_elements);
}

[[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::vector<std::int64_t>>, Parcel::Error> Parcel::read_i64_array(std::size_t max_elements) const noexcept {
    return ParcelReader{*this}.read_i64_array(max_elements);
}

[[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> Parcel::write_i64_array(std::optional<std::span<const std::int64_t>> value, std::size_t max_elements) const noexcept {
    return ParcelWriter{*this}.write_i64_array(value, max_elements);
}

[[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::vector<float>>, Parcel::Error> Parcel::read_float_array(std::size_t max_elements) const noexcept {
    return ParcelReader{*this}.read_float_array(max_elements);
}

[[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> Parcel::write_float_array(std::optional<std::span<const float>> value, std::size_t max_elements) const noexcept {
    return ParcelWriter{*this}.write_float_array(value, max_elements);
}

[[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::vector<double>>, Parcel::Error> Parcel::read_double_array(std::size_t max_elements) const noexcept {
    return ParcelReader{*this}.read_double_array(max_elements);
}

[[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> Parcel::write_double_array(std::optional<std::span<const double>> value, std::size_t max_elements) const noexcept {
    return ParcelWriter{*this}.write_double_array(value, max_elements);
}

[[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::vector<std::int8_t>>, Parcel::Error> Parcel::read_byte_array(std::size_t max_elements) const noexcept {
    return ParcelReader{*this}.read_byte_array(max_elements);
}

[[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> Parcel::write_byte_array(std::optional<std::span<const std::int8_t>> value, std::size_t max_elements) const noexcept {
    return ParcelWriter{*this}.write_byte_array(value, max_elements);
}

[[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::vector<std::optional<std::string>>>, Parcel::Error> Parcel::read_string_array(std::size_t max_elements, std::size_t max_string_bytes, std::size_t max_total_bytes) const noexcept {
    return ParcelReader{*this}.read_string_array(max_elements, max_string_bytes, max_total_bytes);
}

[[nodiscard, clang::always_inline]] inline std::expected<void, Parcel::Error> Parcel::write_string_array(std::optional<std::span<const std::optional<std::string_view>>> value, std::size_t max_elements, std::size_t max_string_bytes, std::size_t max_total_bytes) const noexcept {
    return ParcelWriter{*this}.write_string_array(value, max_elements, max_string_bytes, max_total_bytes);
}

static_assert(backend::contracts::os::Parcel<Parcel>);
static_assert(backend::contracts::os::CodecParcel<Parcel>);

} // namespace backend::ndk::os
