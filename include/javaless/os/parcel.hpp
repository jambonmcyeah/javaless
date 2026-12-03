#pragma once

#include <javaless/backend/backend.hpp>
#include <javaless/backend/parcel_codec.hpp>
#include <javaless/backend/selected.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace jl::os {

template<backend::Backend T = DefaultBackend>
    requires backend::ParcelProvider<T>
using ParcelError = typename T::Parcel::Error;
template<backend::Backend T = DefaultBackend>
    requires backend::ParcelProvider<T>
using ParcelErrorCode = typename ParcelError<T>::Code;

// The public view follows Java Parcel's shared mutable cursor. Each operation
// obtains a fresh bounded backend view, so writes between reads are permitted.
// Copying the view preserves identity only; callers serialize access and keep
// the parcel's owner alive for every operation.
template<backend::Backend T = DefaultBackend>
    requires backend::ParcelProvider<T>
class [[clang::trivial_abi]] Parcel final {
    using Implementation = typename T::Parcel;
    using Reader = typename Implementation::Reader;
    using Writer = typename Implementation::Writer;
    template<class V> using Result = std::expected<V, ParcelError<T>>;

public:
    constexpr Parcel() noexcept = default;
    [[nodiscard]] static Result<owned<Parcel>> obtain() noexcept {
        auto owner = Implementation::create();
        if (!owner) return std::unexpected(std::move(owner.error()));
        return owned<Parcel>::adopt(Parcel{owner->detach()});
    }
    [[nodiscard]] static Result<owned<Parcel>> from_bytes(std::span<const std::uint8_t> bytes) noexcept {
        auto owner = Implementation::from_bytes(bytes);
        if (!owner) return std::unexpected(std::move(owner.error()));
        return owned<Parcel>::adopt(Parcel{owner->detach()});
    }

    [[clang::always_inline]] void release() noexcept { view_.release(); }

    [[nodiscard]] [[clang::always_inline]] inline std::int32_t data_position() const noexcept { return reader().position(); }
    [[nodiscard]] [[clang::always_inline]] inline std::int32_t data_size() const noexcept { return reader().size(); }
    [[nodiscard]] [[clang::always_inline]] inline Result<void> set_data_position(std::int32_t position) const noexcept {
        return writer().set_position(position);
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<void> skip_bytes(std::int64_t bytes) const noexcept {
        return reader().skip_bytes(bytes);
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<std::int32_t> read_int() const noexcept {
        return reader().read_i32();
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<std::int64_t> read_long() const noexcept {
        return reader().read_i64();
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<bool> read_boolean() const noexcept {
        return reader().read_bool();
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<float> read_float() const noexcept {
        return reader().read_float();
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<double> read_double() const noexcept {
        return reader().read_double();
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<std::optional<std::string>> read_string(
        std::size_t maximum_bytes = 1024 * 1024) const noexcept {
        return reader().read_string(maximum_bytes);
    }
    [[nodiscard, clang::always_inline]] inline Result<std::optional<std::vector<std::int32_t>>> read_int_array(
        std::size_t maximum_elements = 4096) const noexcept
        requires backend::ParcelArrayReader<Reader, Implementation> {
        return reader().read_i32_array(maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline Result<std::optional<std::vector<std::int64_t>>> read_long_array(
        std::size_t maximum_elements = 4096) const noexcept
        requires backend::ParcelArrayReader<Reader, Implementation> {
        return reader().read_i64_array(maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline Result<std::optional<std::vector<float>>> read_float_array(
        std::size_t maximum_elements = 4096) const noexcept
        requires backend::ParcelArrayReader<Reader, Implementation> {
        return reader().read_float_array(maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline Result<std::optional<std::vector<double>>> read_double_array(
        std::size_t maximum_elements = 4096) const noexcept
        requires backend::ParcelArrayReader<Reader, Implementation> {
        return reader().read_double_array(maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline Result<std::optional<std::vector<std::int8_t>>> read_byte_array(
        std::size_t maximum_elements = 4096) const noexcept
        requires backend::ParcelArrayReader<Reader, Implementation> {
        return reader().read_byte_array(maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline Result<std::optional<std::vector<std::optional<std::string>>>>
    read_string_array(std::size_t maximum_elements = 4096,
        std::size_t maximum_string_bytes = 1024 * 1024,
        std::size_t maximum_total_bytes = 1024 * 1024) const noexcept
        requires backend::ParcelArrayReader<Reader, Implementation> {
        return reader().read_string_array(maximum_elements, maximum_string_bytes, maximum_total_bytes);
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<void> write_int(std::int32_t value) const noexcept {
        return writer().write_i32(value);
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<void> write_long(std::int64_t value) const noexcept {
        return writer().write_i64(value);
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<void> write_boolean(bool value) const noexcept {
        return writer().write_bool(value);
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<void> write_float(float value) const noexcept {
        return writer().write_float(value);
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<void> write_double(double value) const noexcept {
        return writer().write_double(value);
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<void> write_string(
        std::optional<std::string_view> value, std::size_t maximum_bytes = 1024 * 1024) const noexcept {
        return writer().write_string(value, maximum_bytes);
    }

    [[nodiscard, clang::always_inline]] inline Result<void> write_int_array(
        std::optional<std::span<const std::int32_t>> values, std::size_t maximum_elements = 4096) const noexcept
        requires backend::ParcelArrayWriter<Writer, Implementation> {
        return writer().write_i32_array(values, maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline Result<void> write_long_array(
        std::optional<std::span<const std::int64_t>> values, std::size_t maximum_elements = 4096) const noexcept
        requires backend::ParcelArrayWriter<Writer, Implementation> {
        return writer().write_i64_array(values, maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline Result<void> write_float_array(
        std::optional<std::span<const float>> values, std::size_t maximum_elements = 4096) const noexcept
        requires backend::ParcelArrayWriter<Writer, Implementation> {
        return writer().write_float_array(values, maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline Result<void> write_double_array(
        std::optional<std::span<const double>> values, std::size_t maximum_elements = 4096) const noexcept
        requires backend::ParcelArrayWriter<Writer, Implementation> {
        return writer().write_double_array(values, maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline Result<void> write_byte_array(
        std::optional<std::span<const std::int8_t>> values, std::size_t maximum_elements = 4096) const noexcept
        requires backend::ParcelArrayWriter<Writer, Implementation> {
        return writer().write_byte_array(values, maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline Result<void> write_string_array(
        std::optional<std::span<const std::optional<std::string_view>>> values,
        std::size_t maximum_elements = 4096, std::size_t maximum_string_bytes = 1024 * 1024,
        std::size_t maximum_total_bytes = 1024 * 1024) const noexcept
        requires backend::ParcelArrayWriter<Writer, Implementation> {
        return writer().write_string_array(values, maximum_elements, maximum_string_bytes, maximum_total_bytes);
    }

    // The provider selects versioned/application codecs. One bounded backend
    // view spans the entire call; the codec owns its format, limits, and cursor
    // failure policy. A codec must not retain references to this per-call view
    // or return a value that depends on its lifetime.
    template<class Value>
        requires backend::ParcelReadable<T, Value>
    [[nodiscard, clang::always_inline]] inline auto read() const noexcept {
        auto input = reader();
        return backend::ParcelCodecFor<T, Value>::read(input);
    }

    template<class Value>
        requires backend::ParcelWritable<T, Value>
    [[nodiscard, clang::always_inline]] inline auto write(const Value& value) const noexcept {
        auto output = writer();
        return backend::ParcelCodecFor<T, Value>::write(output, value);
    }

private:
    explicit Parcel(Implementation view) noexcept : view_(view) {}
    [[nodiscard]] [[clang::always_inline]] inline Reader reader() const noexcept { return Reader{view_}; }
    [[nodiscard]] [[clang::always_inline]] inline Writer writer() const noexcept { return Writer{view_}; }
    Implementation view_;
};

} // namespace jl::os
