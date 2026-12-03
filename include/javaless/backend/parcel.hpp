#pragma once

#include <javaless/backend/value_types.hpp>
#include <javaless/core/parcel_semantics.hpp>
#include <javaless/core/owned.hpp>

#include <concepts>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace jl::backend {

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

template<class Value>
concept ParcelError = requires(const Value& error) {
    typename Value::Code;
    requires ParcelErrorCode<typename Value::Code>;
    { error.code } -> std::same_as<const typename Value::Code&>;
    { error.native_status } -> std::same_as<const std::int32_t&>;
    { error.position } -> std::same_as<const std::int32_t&>;
    { error.detail } -> std::same_as<const char* const&>;
    { error.message() } noexcept -> std::same_as<std::string_view>;
};

template<class View>
concept Parcel = Reference<View> &&
    requires(std::span<const std::uint8_t> bytes) {
        typename View::Error;
        requires ParcelError<typename View::Error>;
        { View::create() } noexcept -> std::same_as<std::expected<owned<View>, typename View::Error>>;
        { View::from_bytes(bytes) } noexcept -> std::same_as<std::expected<owned<View>, typename View::Error>>;
    };

template<class Reader, class View>
concept ParcelReader = Parcel<View> &&
    std::is_nothrow_constructible_v<Reader, View> &&
    std::is_nothrow_destructible_v<Reader> &&
    requires(Reader& reader, const Reader& constant, std::int32_t position, std::size_t maximum) {
        typename Reader::Error;
        requires std::same_as<typename Reader::Error, typename View::Error>;
        { constant.position() } noexcept -> std::same_as<std::int32_t>;
        { constant.size() } noexcept -> std::same_as<std::int32_t>;
        { reader.set_position(position) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { reader.skip_bytes(std::int64_t{}) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { reader.read_i32() } noexcept -> std::same_as<std::expected<std::int32_t, typename View::Error>>;
        { reader.read_i64() } noexcept -> std::same_as<std::expected<std::int64_t, typename View::Error>>;
        { reader.read_bool() } noexcept -> std::same_as<std::expected<bool, typename View::Error>>;
        { reader.read_float() } noexcept -> std::same_as<std::expected<float, typename View::Error>>;
        { reader.read_double() } noexcept -> std::same_as<std::expected<double, typename View::Error>>;
        { reader.read_string(maximum) } noexcept -> std::same_as<std::expected<std::optional<std::string>, typename View::Error>>;
    };

template<class Writer, class View>
concept ParcelWriter = Parcel<View> &&
    std::is_nothrow_constructible_v<Writer, View> &&
    std::is_nothrow_destructible_v<Writer> &&
    requires(Writer& writer, const Writer& constant, std::int32_t position,
             std::optional<std::string_view> text, std::size_t maximum) {
        typename Writer::Error;
        requires std::same_as<typename Writer::Error, typename View::Error>;
        { constant.position() } noexcept -> std::same_as<std::int32_t>;
        { constant.size() } noexcept -> std::same_as<std::int32_t>;
        { writer.set_position(position) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { writer.write_i32(position) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { writer.write_i64(std::int64_t{}) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { writer.write_bool(bool{}) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { writer.write_float(float{}) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { writer.write_double(double{}) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
        { writer.write_string(text, maximum) } noexcept -> std::same_as<std::expected<void, typename View::Error>>;
    };

template<class Provider>
concept ParcelProvider = requires {
    typename Provider::Parcel;
    requires Parcel<typename Provider::Parcel>;
    requires ParcelReader<typename Provider::Parcel::Reader, typename Provider::Parcel>;
    requires ParcelWriter<typename Provider::Parcel::Writer, typename Provider::Parcel>;
};

} // namespace jl::backend
