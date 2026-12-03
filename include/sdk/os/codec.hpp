#pragma once

#include <backend/contracts/os/codec.hpp>
#include <backend/selected.hpp>
#include <sdk/os/parcel.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

namespace sdk::os {

// The frontend owns configuration policy; the selected component owns its
// exact status and error values, native call context and decoded resources.
template<backend::contracts::os::Codec::Provider T = backend::DefaultBackend>
class Codec final {
    using Native = typename T::Codec;

public:
    struct Configuration final {
        // All retained call-owned storage: decoded bytes/terminators, view
        // descriptors and ABI resource wrappers. Temporary native conversions
        // and container capacity are separate; counts bound their growth.
        std::size_t max_total_bytes = 16 * 1024 * 1024;
        std::size_t max_string_bytes = 1024 * 1024;
        std::size_t max_array_elements = 65536;
        std::size_t max_allocations = 4096;
        std::size_t max_resources = 256;
        std::uint32_t max_depth = 64;
        std::uint32_t max_steps = 65536;
    };

    // This view borrows one context. Its owner owns decoded resources, while
    // the supplied Parcel remains independently owned and must stay alive.
    // Serialize access to that Parcel's cursor and to the context. Reset,
    // failure and owner destruction invalidate all decoded views and resources.
    class [[clang::trivial_abi]] Call final {
    public:
        constexpr Call() noexcept = default;

        [[nodiscard]] static std::expected<core::owned<Call>, typename Native::Error> create(
            Parcel<T> parcel, Configuration configuration = {}) noexcept {
            constexpr auto maximum = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
            if (configuration.max_total_bytes == 0 || configuration.max_total_bytes > maximum ||
                configuration.max_string_bytes > configuration.max_total_bytes ||
                configuration.max_array_elements > maximum || configuration.max_depth == 0 ||
                configuration.max_steps == 0 || configuration.max_depth > configuration.max_steps) {
                return std::unexpected(typename Native::Error{
                    Native::Status::invalid_argument(), "create codec call"});
            }
            const typename Native::Limits limits{
                configuration.max_total_bytes, configuration.max_string_bytes,
                configuration.max_array_elements, configuration.max_allocations,
                configuration.max_resources, configuration.max_depth, configuration.max_steps};
            auto owner = Native::Call::create(parcel.view_, limits);
            if (!owner) return std::unexpected(std::move(owner.error()));
            return core::owned<Call>::adopt(Call{owner->detach()});
        }

        [[nodiscard, clang::always_inline]] bool valid() const noexcept { return view_.valid(); }
        [[clang::always_inline]] void release() noexcept { view_.release(); }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> reset() const noexcept {
            return view_.reset();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> result(
            std::string_view operation) const noexcept {
            return view_.result(operation);
        }

        [[nodiscard, clang::always_inline]] typename Native::Limits limits() const noexcept { return view_.limits(); }
        [[clang::always_inline]] void location(std::uint32_t value) const noexcept { view_.location(value); }
        [[nodiscard, clang::always_inline]] std::expected<std::int8_t, typename Native::Error> read_i8() const noexcept {
            return view_.read_i8();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> write_i8(std::int8_t value) const noexcept {
            return view_.write_i8(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<std::uint16_t, typename Native::Error> read_u16() const noexcept {
            return view_.read_u16();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> write_u16(std::uint16_t value) const noexcept {
            return view_.write_u16(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<std::int32_t, typename Native::Error> read_i32() const noexcept {
            return view_.read_i32();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> write_i32(std::int32_t value) const noexcept {
            return view_.write_i32(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<std::int64_t, typename Native::Error> read_i64() const noexcept {
            return view_.read_i64();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> write_i64(std::int64_t value) const noexcept {
            return view_.write_i64(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<bool, typename Native::Error> read_bool() const noexcept {
            return view_.read_bool();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> write_bool(bool value) const noexcept {
            return view_.write_bool(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<float, typename Native::Error> read_f32() const noexcept {
            return view_.read_f32();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> write_f32(float value) const noexcept {
            return view_.write_f32(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<double, typename Native::Error> read_f64() const noexcept {
            return view_.read_f64();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> write_f64(double value) const noexcept {
            return view_.write_f64(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<std::optional<std::string_view>, typename Native::Error> read_string() const noexcept {
            return view_.read_string();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> write_string(std::optional<std::string_view> value) const noexcept {
            return view_.write_string(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<std::optional<std::string_view>, typename Native::Error> read_string8() const noexcept {
            return view_.read_string8();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> write_string8(std::optional<std::string_view> value) const noexcept {
            return view_.write_string8(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<std::optional<std::string_view>, typename Native::Error> copy_string(std::optional<std::string_view> value) const noexcept {
            return view_.copy_string(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<std::optional<std::span<const std::int8_t>>, typename Native::Error> read_i8_array() const noexcept {
            return view_.read_i8_array();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> write_i8_array(std::optional<std::span<const std::int8_t>> value) const noexcept {
            return view_.write_i8_array(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<std::optional<std::span<const std::int32_t>>, typename Native::Error> read_i32_array() const noexcept {
            return view_.read_i32_array();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> write_i32_array(std::optional<std::span<const std::int32_t>> value) const noexcept {
            return view_.write_i32_array(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<std::optional<std::span<const std::int64_t>>, typename Native::Error> read_i64_array() const noexcept {
            return view_.read_i64_array();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> write_i64_array(std::optional<std::span<const std::int64_t>> value) const noexcept {
            return view_.write_i64_array(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<std::optional<std::span<const float>>, typename Native::Error> read_f32_array() const noexcept {
            return view_.read_f32_array();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> write_f32_array(std::optional<std::span<const float>> value) const noexcept {
            return view_.write_f32_array(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<std::optional<std::span<const double>>, typename Native::Error> read_f64_array() const noexcept {
            return view_.read_f64_array();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> write_f64_array(std::optional<std::span<const double>> value) const noexcept {
            return view_.write_f64_array(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<std::optional<std::span<const std::optional<std::string_view>>>, typename Native::Error> read_string_array() const noexcept {
            return view_.read_string_array();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> write_string_array(std::optional<std::span<const std::optional<std::string_view>>> value) const noexcept {
            return view_.write_string_array(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<typename Native::Binder, typename Native::Error> read_binder() const noexcept {
            return view_.read_binder();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> write_binder(typename Native::Binder value) const noexcept {
            return view_.write_binder(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<std::int32_t, typename Native::Error> read_parcel_fd() const noexcept {
            return view_.read_parcel_fd();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> write_parcel_fd(std::int32_t value) const noexcept {
            return view_.write_parcel_fd(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> read_status() const noexcept {
            return view_.read_status();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> write_status() const noexcept {
            return view_.write_status();
        }
        [[nodiscard, clang::always_inline]] std::expected<std::int32_t, typename Native::Error> position() const noexcept {
            return view_.position();
        }
        [[nodiscard, clang::always_inline]] std::expected<std::int32_t, typename Native::Error> remaining() const noexcept {
            return view_.remaining();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> seek(std::int32_t value) const noexcept {
            return view_.seek(value);
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> enter() const noexcept {
            return view_.enter();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> leave() const noexcept {
            return view_.leave();
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> step() const noexcept {
            return view_.step();
        }
        [[nodiscard, clang::always_inline]] std::expected<void*, typename Native::Error> allocate(std::uint64_t count, std::uint64_t size, std::uint32_t alignment) const noexcept {
            return view_.allocate(count, size, alignment);
        }
        [[nodiscard, clang::always_inline]] std::expected<void*, typename Native::Error> retain(std::size_t bytes, std::uint32_t alignment) const noexcept {
            return view_.retain(bytes, alignment);
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> check_count(std::int32_t count, std::uint32_t size) const noexcept {
            return view_.check_count(count, size);
        }
        [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> fail(typename Native::Status status, std::uint32_t location, std::int32_t native_detail) const noexcept {
            return view_.fail(status, location, native_detail);
        }

    private:
        explicit Call(typename Native::Call view) noexcept : view_(view) {}
        typename Native::Call view_;
    };
};

} // namespace sdk::os
