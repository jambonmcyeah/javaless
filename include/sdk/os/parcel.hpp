#pragma once

#include <backend/contracts/backend.hpp>
#include <backend/contracts/os/parcel_codec.hpp>
#include <backend/selected.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sdk::os {

template<backend::contracts::os::Codec::Provider T>
class Codec;

// The public view follows Java Parcel's shared mutable cursor. The selected
// component implements the entire read/write API on one borrowed identity.
// Copying the view preserves identity only; callers serialize access and keep
// the parcel's owner alive for every operation.
template<backend::contracts::os::ParcelProvider T = backend::DefaultBackend>
class [[clang::trivial_abi]] Parcel final {
    using Implementation = typename T::Parcel;

public:
    constexpr Parcel() noexcept = default;

    // Borrows the selected backend's existing view without acquiring ownership.
    // Its owner must outlive every copy of this view, and the caller serializes
    // access to the shared Parcel cursor. Ordinary view destruction is inert.
    [[nodiscard, clang::always_inline]] static Parcel borrow(Implementation view) noexcept {
        return Parcel{view};
    }

    [[nodiscard]] static std::expected<core::owned<Parcel>, typename T::Parcel::Error> obtain() noexcept {
        auto owner = Implementation::create();
        if (!owner) return std::unexpected(std::move(owner.error()));
        return core::owned<Parcel>::adopt(Parcel{owner->detach()});
    }
    [[nodiscard]] static std::expected<core::owned<Parcel>, typename T::Parcel::Error> from_bytes(std::span<const std::uint8_t> bytes) noexcept {
        auto owner = Implementation::from_bytes(bytes);
        if (!owner) return std::unexpected(std::move(owner.error()));
        return core::owned<Parcel>::adopt(Parcel{owner->detach()});
    }

    [[clang::always_inline]] void release() noexcept { view_.release(); }

    [[nodiscard]] [[clang::always_inline]] inline std::int32_t data_position() const noexcept { return view_.position(); }
    [[nodiscard]] [[clang::always_inline]] inline std::int32_t data_size() const noexcept { return view_.size(); }
    [[nodiscard]] [[clang::always_inline]] inline std::expected<void, typename T::Parcel::Error> set_data_position(std::int32_t position) const noexcept {
        return view_.set_position(position);
    }
    [[nodiscard]] [[clang::always_inline]] inline std::expected<void, typename T::Parcel::Error> skip_bytes(std::int64_t bytes) const noexcept {
        return view_.skip_bytes(bytes);
    }
    [[nodiscard]] [[clang::always_inline]] inline std::expected<std::int32_t, typename T::Parcel::Error> read_int() const noexcept {
        return view_.read_i32();
    }
    [[nodiscard]] [[clang::always_inline]] inline std::expected<std::int64_t, typename T::Parcel::Error> read_long() const noexcept {
        return view_.read_i64();
    }
    [[nodiscard]] [[clang::always_inline]] inline std::expected<bool, typename T::Parcel::Error> read_boolean() const noexcept {
        return view_.read_bool();
    }
    [[nodiscard]] [[clang::always_inline]] inline std::expected<float, typename T::Parcel::Error> read_float() const noexcept {
        return view_.read_float();
    }
    [[nodiscard]] [[clang::always_inline]] inline std::expected<double, typename T::Parcel::Error> read_double() const noexcept {
        return view_.read_double();
    }
    [[nodiscard]] [[clang::always_inline]] inline std::expected<std::optional<std::string>, typename T::Parcel::Error> read_string(
        std::size_t maximum_bytes = 1024 * 1024) const noexcept {
        return view_.read_string(maximum_bytes);
    }
    [[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::vector<std::int32_t>>, typename T::Parcel::Error> read_int_array(
        std::size_t maximum_elements = 4096) const noexcept {
        return view_.read_i32_array(maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::vector<std::int64_t>>, typename T::Parcel::Error> read_long_array(
        std::size_t maximum_elements = 4096) const noexcept {
        return view_.read_i64_array(maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::vector<float>>, typename T::Parcel::Error> read_float_array(
        std::size_t maximum_elements = 4096) const noexcept {
        return view_.read_float_array(maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::vector<double>>, typename T::Parcel::Error> read_double_array(
        std::size_t maximum_elements = 4096) const noexcept {
        return view_.read_double_array(maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::vector<std::int8_t>>, typename T::Parcel::Error> read_byte_array(
        std::size_t maximum_elements = 4096) const noexcept {
        return view_.read_byte_array(maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline std::expected<std::optional<std::vector<std::optional<std::string>>>, typename T::Parcel::Error>
    read_string_array(std::size_t maximum_elements = 4096,
        std::size_t maximum_string_bytes = 1024 * 1024,
        std::size_t maximum_total_bytes = 1024 * 1024) const noexcept {
        return view_.read_string_array(maximum_elements, maximum_string_bytes, maximum_total_bytes);
    }
    [[nodiscard]] [[clang::always_inline]] inline std::expected<void, typename T::Parcel::Error> write_int(std::int32_t value) const noexcept {
        return view_.write_i32(value);
    }
    [[nodiscard]] [[clang::always_inline]] inline std::expected<void, typename T::Parcel::Error> write_long(std::int64_t value) const noexcept {
        return view_.write_i64(value);
    }
    [[nodiscard]] [[clang::always_inline]] inline std::expected<void, typename T::Parcel::Error> write_boolean(bool value) const noexcept {
        return view_.write_bool(value);
    }
    [[nodiscard]] [[clang::always_inline]] inline std::expected<void, typename T::Parcel::Error> write_float(float value) const noexcept {
        return view_.write_float(value);
    }
    [[nodiscard]] [[clang::always_inline]] inline std::expected<void, typename T::Parcel::Error> write_double(double value) const noexcept {
        return view_.write_double(value);
    }
    [[nodiscard]] [[clang::always_inline]] inline std::expected<void, typename T::Parcel::Error> write_string(
        std::optional<std::string_view> value, std::size_t maximum_bytes = 1024 * 1024) const noexcept {
        return view_.write_string(value, maximum_bytes);
    }

    [[nodiscard, clang::always_inline]] inline std::expected<void, typename T::Parcel::Error> write_int_array(
        std::optional<std::span<const std::int32_t>> values, std::size_t maximum_elements = 4096) const noexcept {
        return view_.write_i32_array(values, maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline std::expected<void, typename T::Parcel::Error> write_long_array(
        std::optional<std::span<const std::int64_t>> values, std::size_t maximum_elements = 4096) const noexcept {
        return view_.write_i64_array(values, maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline std::expected<void, typename T::Parcel::Error> write_float_array(
        std::optional<std::span<const float>> values, std::size_t maximum_elements = 4096) const noexcept {
        return view_.write_float_array(values, maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline std::expected<void, typename T::Parcel::Error> write_double_array(
        std::optional<std::span<const double>> values, std::size_t maximum_elements = 4096) const noexcept {
        return view_.write_double_array(values, maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline std::expected<void, typename T::Parcel::Error> write_byte_array(
        std::optional<std::span<const std::int8_t>> values, std::size_t maximum_elements = 4096) const noexcept {
        return view_.write_byte_array(values, maximum_elements);
    }
    [[nodiscard, clang::always_inline]] inline std::expected<void, typename T::Parcel::Error> write_string_array(
        std::optional<std::span<const std::optional<std::string_view>>> values,
        std::size_t maximum_elements = 4096, std::size_t maximum_string_bytes = 1024 * 1024,
        std::size_t maximum_total_bytes = 1024 * 1024) const noexcept {
        return view_.write_string_array(values, maximum_elements, maximum_string_bytes, maximum_total_bytes);
    }

    // The provider selects versioned/application codecs. Both operations receive
    // the same Parcel component. The codec owns its framing, bounds and cursor
    // failure policy; it cannot retain a reference to the per-call view.
    template<backend::contracts::os::ParcelReadable<T> Value>
    [[nodiscard, clang::always_inline]] inline auto read() const noexcept {
        auto parcel = view_;
        return backend::contracts::os::ParcelCodecFor<T, Value>::read(parcel);
    }

    template<backend::contracts::os::ParcelWritable<T> Value>
    [[nodiscard, clang::always_inline]] inline auto write(const Value& value) const noexcept {
        auto parcel = view_;
        return backend::contracts::os::ParcelCodecFor<T, Value>::write(parcel, value);
    }

private:
    // Codec's fallible factory borrows this selected view without exposing a
    // native handle or acquiring an additional Parcel ownership obligation.
    template<backend::contracts::os::Codec::Provider> friend class Codec;
    explicit Parcel(Implementation view) noexcept : view_(view) {}
    Implementation view_;
};

} // namespace sdk::os
