#pragma once

#include <backend/contracts/os/codec.hpp>

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace backend::common::os {

namespace detail {
template<class T>
concept TransportValue = std::is_void_v<T> || std::movable<T>;
} // namespace detail

// Shared wire mechanics over the selected Parcel, with no NDK or OS dependency.
// The frontend owns call state, retained values, resource lifetimes and policy.
template<contracts::os::CodecParcel P>
struct Codec final {
    class [[clang::trivial_abi]] Status final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr Status ok() noexcept { return Status(0); }
        [[nodiscard, clang::always_inline]] static constexpr Status invalid_argument() noexcept { return Status(-1); }
        [[nodiscard, clang::always_inline]] static constexpr Status parcel_error() noexcept { return Status(-2); }
        [[nodiscard, clang::always_inline]] static constexpr Status limit_exceeded() noexcept { return Status(-3); }
        [[nodiscard, clang::always_inline]] static constexpr Status invalid_value() noexcept { return Status(-4); }
        [[nodiscard, clang::always_inline]] static constexpr Status unsupported() noexcept { return Status(-5); }
        [[nodiscard, clang::always_inline]] static constexpr Status invalid_abi() noexcept { return Status(-6); }
        [[nodiscard, clang::always_inline]] static constexpr Status remote_exception() noexcept { return Status(-7); }
        [[nodiscard, clang::always_inline]] static constexpr Status resource_exhausted() noexcept { return Status(-8); }
        [[nodiscard, clang::always_inline]] constexpr std::int32_t diagnostic_code() const noexcept { return value_; }
        [[clang::always_inline]] friend constexpr bool operator==(Status, Status) noexcept = default;

    private:
        explicit constexpr Status(std::int32_t value) noexcept : value_(value) {}
        std::int32_t value_;
    };


    struct Error final {
        Error(Status status, std::int32_t byte_position = -1, std::int32_t native = 0) noexcept
            : code(status), position(byte_position), native_status(native) {}
        Status code;
        std::int32_t position;
        std::optional<typename P::Error> parcel_error;
        std::int32_t exception_code = 0;
        std::int32_t service_specific_error = 0;
        std::int32_t native_status;
    };

    [[nodiscard]] static std::expected<std::int8_t, Error> read_i8(P parcel) noexcept {
        auto read = read_i32(parcel);
        if (!read) return std::unexpected(std::move(read.error()));
        const auto value = *read;
        if (value < std::numeric_limits<std::int8_t>::min() || value > std::numeric_limits<std::int8_t>::max()) return std::unexpected(Error{Status::invalid_value(), parcel.position()});
        return static_cast<std::int8_t>(value);
    }
    [[nodiscard, clang::always_inline]] static std::expected<void, Error> write_i8(P parcel, std::int8_t value) noexcept {
        return write_i32(parcel, value);
    }
    [[nodiscard]] static std::expected<std::uint16_t, Error> read_u16(P parcel) noexcept {
        auto read = read_i32(parcel);
        if (!read) return std::unexpected(std::move(read.error()));
        const auto value = *read;
        if (value < 0 || value > std::numeric_limits<std::uint16_t>::max()) return std::unexpected(Error{Status::invalid_value(), parcel.position()});
        return static_cast<std::uint16_t>(value);
    }
    [[nodiscard, clang::always_inline]] static std::expected<void, Error> write_u16(P parcel, std::uint16_t value) noexcept {
        return write_i32(parcel, value);
    }
    [[nodiscard, clang::always_inline]] static std::expected<std::int32_t, Error> read_i32(P parcel) noexcept {
        return transport(parcel.read_i32());
    }
    [[nodiscard, clang::always_inline]] static std::expected<void, Error> write_i32(P parcel, std::int32_t value) noexcept {
        return transport(parcel.write_i32(value));
    }
    [[nodiscard, clang::always_inline]] static std::expected<std::int64_t, Error> read_i64(P parcel) noexcept {
        return transport(parcel.read_i64());
    }
    [[nodiscard, clang::always_inline]] static std::expected<void, Error> write_i64(P parcel, std::int64_t value) noexcept {
        return transport(parcel.write_i64(value));
    }
    [[nodiscard, clang::always_inline]] static std::expected<bool, Error> read_bool(P parcel) noexcept {
        return transport(parcel.read_bool());
    }
    [[nodiscard, clang::always_inline]] static std::expected<void, Error> write_bool(P parcel, bool value) noexcept {
        return transport(parcel.write_bool(value));
    }
    [[nodiscard, clang::always_inline]] static std::expected<float, Error> read_f32(P parcel) noexcept {
        return transport(parcel.read_float());
    }
    [[nodiscard, clang::always_inline]] static std::expected<void, Error> write_f32(P parcel, float value) noexcept {
        return transport(parcel.write_float(value));
    }
    [[nodiscard, clang::always_inline]] static std::expected<double, Error> read_f64(P parcel) noexcept {
        return transport(parcel.read_double());
    }
    [[nodiscard, clang::always_inline]] static std::expected<void, Error> write_f64(P parcel, double value) noexcept {
        return transport(parcel.write_double(value));
    }
    [[nodiscard, clang::always_inline]] static std::expected<std::optional<std::string>, Error>
    read_string(P parcel, std::size_t maximum) noexcept { return transport(parcel.read_string(maximum)); }
    [[nodiscard, clang::always_inline]] static std::expected<void, Error> write_string(
        P parcel, std::optional<std::string_view> value, std::size_t maximum) noexcept {
        return transport(parcel.write_string(value, maximum));
    }

    [[nodiscard]] static std::expected<std::optional<std::string>, Error>
    read_string8(P parcel, std::size_t maximum) noexcept {
        auto length = read_i32(parcel);
        if (!length) return std::unexpected(std::move(length.error()));
        if (*length == -1) return std::nullopt;
        if (*length < 0) return std::unexpected(Error{Status::invalid_value(), parcel.position()});
        const auto size = static_cast<std::size_t>(*length);
        if (size > maximum) return std::unexpected(Error{Status::limit_exceeded(), parcel.position()});
        const auto padded = (size + 1 + 3) / 4 * 4;
        const auto available = remaining(parcel);
        if (!available) return std::unexpected(std::move(available.error()));
        if (padded > static_cast<std::size_t>(*available)) {
            // Local wire preflight has no native status to invent. Preserve the
            // selected Parcel's exact out-of-bounds diagnostic and cursor.
            const typename P::Error cause{P::ErrorCode::out_of_bounds(), 0,
                parcel.position(), "String8 payload exceeds Parcel"};
            return std::unexpected(parcel_failure(cause));
        }
        std::string text(size + 1, '\0');
        for (std::size_t offset = 0; offset < padded; offset += 4) {
            auto word = read_i32(parcel);
            if (!word) return std::unexpected(std::move(word.error()));
            const auto bits = static_cast<std::uint32_t>(*word);
            for (std::size_t byte = 0; byte < 4 && offset + byte < text.size(); ++byte)
                text[offset + byte] = static_cast<char>(bits >> (byte * 8));
        }
        if (text.back() != '\0') return std::unexpected(Error{Status::invalid_value(), parcel.position()});
        text.pop_back();
        return text;
    }

    [[nodiscard]] static std::expected<void, Error> write_string8(
        P parcel, std::optional<std::string_view> value, std::size_t maximum) noexcept {
        if (!value) return write_i32(parcel, -1);
        if (value->size() > maximum || value->size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()))
            return std::unexpected(Error{Status::limit_exceeded(), parcel.position()});
        auto count = write_i32(parcel, static_cast<std::int32_t>(value->size()));
        if (!count) return count;
        const auto padded = (value->size() + 1 + 3) / 4 * 4;
        for (std::size_t offset = 0; offset < padded; offset += 4) {
            std::uint32_t word = 0;
            for (std::size_t byte = 0; byte < 4 && offset + byte < value->size(); ++byte)
                word |= static_cast<std::uint32_t>(static_cast<std::uint8_t>((*value)[offset + byte])) << (byte * 8);
            auto written = write_i32(parcel, std::bit_cast<std::int32_t>(word));
            if (!written) return written;
        }
        return {};
    }

    [[nodiscard, clang::always_inline]] static std::expected<std::optional<std::vector<std::int8_t>>, Error>
    read_i8_array(P parcel, std::size_t maximum) noexcept { return transport(parcel.read_byte_array(maximum)); }
    [[nodiscard, clang::always_inline]] static std::expected<void, Error> write_i8_array(
        P parcel, std::optional<std::span<const std::int8_t>> value, std::size_t maximum) noexcept {
        return transport(parcel.write_byte_array(value, maximum));
    }
    [[nodiscard, clang::always_inline]] static std::expected<std::optional<std::vector<std::int32_t>>, Error>
    read_i32_array(P parcel, std::size_t maximum) noexcept { return transport(parcel.read_i32_array(maximum)); }
    [[nodiscard, clang::always_inline]] static std::expected<void, Error> write_i32_array(
        P parcel, std::optional<std::span<const std::int32_t>> value, std::size_t maximum) noexcept {
        return transport(parcel.write_i32_array(value, maximum));
    }
    [[nodiscard, clang::always_inline]] static std::expected<std::optional<std::vector<std::int64_t>>, Error>
    read_i64_array(P parcel, std::size_t maximum) noexcept { return transport(parcel.read_i64_array(maximum)); }
    [[nodiscard, clang::always_inline]] static std::expected<void, Error> write_i64_array(
        P parcel, std::optional<std::span<const std::int64_t>> value, std::size_t maximum) noexcept {
        return transport(parcel.write_i64_array(value, maximum));
    }
    [[nodiscard, clang::always_inline]] static std::expected<std::optional<std::vector<float>>, Error>
    read_f32_array(P parcel, std::size_t maximum) noexcept { return transport(parcel.read_float_array(maximum)); }
    [[nodiscard, clang::always_inline]] static std::expected<void, Error> write_f32_array(
        P parcel, std::optional<std::span<const float>> value, std::size_t maximum) noexcept {
        return transport(parcel.write_float_array(value, maximum));
    }
    [[nodiscard, clang::always_inline]] static std::expected<std::optional<std::vector<double>>, Error>
    read_f64_array(P parcel, std::size_t maximum) noexcept { return transport(parcel.read_double_array(maximum)); }
    [[nodiscard, clang::always_inline]] static std::expected<void, Error> write_f64_array(
        P parcel, std::optional<std::span<const double>> value, std::size_t maximum) noexcept {
        return transport(parcel.write_double_array(value, maximum));
    }
    [[nodiscard, clang::always_inline]] static std::expected<std::optional<std::vector<std::optional<std::string>>>, Error>
    read_string_array(P parcel, std::size_t elements, std::size_t string_bytes, std::size_t total_bytes) noexcept {
        return transport(parcel.read_string_array(elements, string_bytes, total_bytes));
    }
    [[nodiscard, clang::always_inline]] static std::expected<void, Error> write_string_array(P parcel,
        std::optional<std::span<const std::optional<std::string_view>>> value, std::size_t elements,
        std::size_t string_bytes, std::size_t total_bytes) noexcept {
        return transport(parcel.write_string_array(value, elements, string_bytes, total_bytes));
    }
    [[nodiscard, clang::always_inline]] static std::expected<core::owned<typename P::Binder>, Error>
    read_binder(P parcel) noexcept { return transport(parcel.read_binder()); }
    [[nodiscard, clang::always_inline]] static std::expected<void, Error> write_binder(P parcel, typename P::Binder value) noexcept {
        return transport(parcel.write_binder(value));
    }
    [[nodiscard, clang::always_inline]] static std::expected<core::owned<typename P::FileDescriptor>, Error>
    read_parcel_fd(P parcel) noexcept { return transport(parcel.read_file_descriptor()); }
    [[nodiscard, clang::always_inline]] static std::expected<void, Error> write_parcel_fd(P parcel, std::int32_t value) noexcept {
        if (value < -1) return std::unexpected(Error{Status::invalid_argument(), parcel.position()});
        return transport(parcel.write_file_descriptor(value));
    }
    [[nodiscard]] static std::expected<void, Error> read_status(P parcel) noexcept {
        const auto status = transport(parcel.read_status_header());
        if (!status) return std::unexpected(status.error());
        if (status->ok) return {};
        Error error{Status::remote_exception(), parcel.position(), status->native_status};
        error.exception_code = status->exception_code;
        error.service_specific_error = status->service_specific_error;
        return std::unexpected(std::move(error));
    }
    [[nodiscard, clang::always_inline]] static std::expected<void, Error> write_status(P parcel) noexcept {
        return transport(parcel.write_no_exception());
    }
    [[nodiscard]] static std::expected<std::int32_t, Error> position(P parcel) noexcept {
        const auto current = parcel.position();
        if (current < 0 || current > parcel.size()) return std::unexpected(Error{Status::invalid_value(), current});
        return current;
    }
    [[nodiscard]] static std::expected<std::int32_t, Error> remaining(P parcel) noexcept {
        const auto current = position(parcel);
        if (!current) return std::unexpected(current.error());
        return parcel.size() - *current;
    }
    [[nodiscard, clang::always_inline]] static std::expected<void, Error> seek(P parcel, std::int32_t value) noexcept {
        return transport(parcel.set_position(value));
    }

private:
    [[nodiscard]] static Error parcel_failure(const typename P::Error& cause) noexcept {
        Error error{Status::parcel_error(), cause.position, cause.native_status};
        error.parcel_error = cause;
        return error;
    }
    template<detail::TransportValue Value>
    [[nodiscard]] static std::expected<Value, Error> transport(std::expected<Value, typename P::Error> value) noexcept {
        if (!value) return std::unexpected(parcel_failure(value.error()));
        if constexpr (std::is_void_v<Value>) return {};
        else return std::move(*value);
    }
};

} // namespace backend::common::os
