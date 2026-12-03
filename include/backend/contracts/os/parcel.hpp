#pragma once

#include <backend/contracts/value_types.hpp>
#include <core/owned.hpp>

#include <concepts>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace backend::contracts::os {

template<class Code>
concept ParcelErrorCode = ClosedCode<Code> && requires {
    { Code::null_parcel() } noexcept -> std::same_as<Code>;
    { Code::invalid_argument() } noexcept -> std::same_as<Code>;
    { Code::out_of_bounds() } noexcept -> std::same_as<Code>;
    { Code::data_changed() } noexcept -> std::same_as<Code>;
    { Code::invalid_data() } noexcept -> std::same_as<Code>;
    { Code::allocation_limit() } noexcept -> std::same_as<Code>;
    { Code::native_failure() } noexcept -> std::same_as<Code>;
};

// ErrorCode and Error are canonical names in the selected Parcel component.
// Error is a bounded diagnostic: its detail text is implementation-owned and
// remains valid across nonthrowing copies of the record.
template<class Value, class Code>
concept ParcelError = ParcelErrorCode<Code> &&
    std::is_nothrow_copy_constructible_v<Value> &&
    std::is_nothrow_move_constructible_v<Value> &&
    std::is_nothrow_copy_assignable_v<Value> &&
    std::is_nothrow_move_assignable_v<Value> &&
    std::is_nothrow_destructible_v<Value> && requires(const Value& error) {
    { error.code } -> std::same_as<const Code&>;
    { error.native_status } -> std::same_as<const std::int32_t&>;
    { error.position } -> std::same_as<const std::int32_t&>;
    { error.detail } -> std::same_as<const char* const&>;
    { error.message() } noexcept -> std::same_as<std::string_view>;
};

// One Parcel component owns the shared cursor and provides both read and write
// operations. Providers cannot assemble unrelated reader/writer types or expose
// only one half of the scalar/array contract.
template<class View>
concept Parcel = core::Reference<View> &&
    requires(const View& parcel, std::span<const std::uint8_t> bytes,
             std::int32_t position, std::size_t maximum,
             std::optional<std::string_view> text,
             std::optional<std::span<const std::int32_t>> ints,
             std::optional<std::span<const std::int64_t>> longs,
             std::optional<std::span<const float>> floats,
             std::optional<std::span<const double>> doubles,
             std::optional<std::span<const std::int8_t>> signed_bytes,
             std::optional<std::span<const std::optional<std::string_view>>> strings) {
        typename View::ErrorCode;
        typename View::Error;
        requires ParcelError<typename View::Error, typename View::ErrorCode>;
        { View::create() } noexcept -> std::same_as<std::expected<core::owned<View>, typename View::Error>>;
        { View::from_bytes(bytes) } noexcept -> std::same_as<std::expected<core::owned<View>, typename View::Error>>;
        { parcel.position() } noexcept -> std::same_as<std::int32_t>;
        { parcel.size() } noexcept -> std::same_as<std::int32_t>;
        { parcel.set_position(position) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { parcel.skip_bytes(std::int64_t{}) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { parcel.read_i32() } noexcept -> std::same_as<std::expected<std::int32_t, typename View::Error>>;
        { parcel.read_i64() } noexcept -> std::same_as<std::expected<std::int64_t, typename View::Error>>;
        { parcel.read_bool() } noexcept -> std::same_as<std::expected<bool, typename View::Error>>;
        { parcel.read_float() } noexcept -> std::same_as<std::expected<float, typename View::Error>>;
        { parcel.read_double() } noexcept -> std::same_as<std::expected<double, typename View::Error>>;
        { parcel.read_string(maximum) } noexcept -> std::same_as<std::expected<std::optional<std::string>, typename View::Error>>;
        { parcel.write_i32(position) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { parcel.write_i64(std::int64_t{}) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { parcel.write_bool(bool{}) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { parcel.write_float(float{}) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { parcel.write_double(double{}) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { parcel.write_string(text, maximum) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { parcel.read_i32_array(maximum) } noexcept ->
            std::same_as<std::expected<std::optional<std::vector<std::int32_t>>, typename View::Error>>;
        { parcel.read_i64_array(maximum) } noexcept ->
            std::same_as<std::expected<std::optional<std::vector<std::int64_t>>, typename View::Error>>;
        { parcel.read_float_array(maximum) } noexcept ->
            std::same_as<std::expected<std::optional<std::vector<float>>, typename View::Error>>;
        { parcel.read_double_array(maximum) } noexcept ->
            std::same_as<std::expected<std::optional<std::vector<double>>, typename View::Error>>;
        { parcel.read_byte_array(maximum) } noexcept ->
            std::same_as<std::expected<std::optional<std::vector<std::int8_t>>, typename View::Error>>;
        { parcel.read_string_array(maximum, maximum, maximum) } noexcept ->
            std::same_as<std::expected<std::optional<std::vector<std::optional<std::string>>>, typename View::Error>>;
        { parcel.write_i32_array(ints, maximum) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { parcel.write_i64_array(longs, maximum) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { parcel.write_float_array(floats, maximum) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { parcel.write_double_array(doubles, maximum) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { parcel.write_byte_array(signed_bytes, maximum) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { parcel.write_string_array(strings, maximum, maximum, maximum) } noexcept ->
            std::same_as<std::expected<void, typename View::Error>>;
    };

template<class Provider>
concept ParcelProvider = requires {
    typename Provider::Parcel;
    requires Parcel<typename Provider::Parcel>;
};

} // namespace backend::contracts::os
