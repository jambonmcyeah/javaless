#pragma once

#include <backend/contracts/os/codec_parcel.hpp>
#include <backend/contracts/value_types.hpp>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace backend::contracts::os::Codec {

template<class T>
concept Status = ClosedCode<T> && requires(const T& code) {
    { T::ok() } noexcept -> std::same_as<T>;
    { T::invalid_argument() } noexcept -> std::same_as<T>;
    { T::parcel_error() } noexcept -> std::same_as<T>;
    { T::limit_exceeded() } noexcept -> std::same_as<T>;
    { T::invalid_value() } noexcept -> std::same_as<T>;
    { T::unsupported() } noexcept -> std::same_as<T>;
    { T::invalid_abi() } noexcept -> std::same_as<T>;
    { T::remote_exception() } noexcept -> std::same_as<T>;
    { T::resource_exhausted() } noexcept -> std::same_as<T>;
    { code.diagnostic_code() } noexcept -> std::same_as<std::int32_t>;
};

// The component specification is docs/CODEC.md. Error and Status are canonical
// names in C; the Parcel owns its own exact transport error. This backend error
// contains wire/native facts only. Operation names and source context belong
// to the frontend diagnostic that retains this complete error as its cause.
template<class E, class P, class S>
concept Error = CodecParcel<P> && Status<S> &&
    std::is_nothrow_copy_constructible_v<E> && std::is_nothrow_move_constructible_v<E> &&
    std::is_nothrow_copy_assignable_v<E> && std::is_nothrow_move_assignable_v<E> &&
    std::is_nothrow_destructible_v<E> &&
    requires(E& error, S status, std::int32_t position, std::int32_t native_status) {
        { E{status, position, native_status} } noexcept -> std::same_as<E>;
        { error.code } -> std::same_as<S&>;
        { error.position } -> std::same_as<std::int32_t&>;
        { error.parcel_error } -> std::same_as<std::optional<typename P::Error>&>;
        { error.exception_code } -> std::same_as<std::int32_t&>;
        { error.service_specific_error } -> std::same_as<std::int32_t&>;
        { error.native_status } -> std::same_as<std::int32_t&>;
    };

// Stateless backend operations consume the supplied Parcel and explicit bounds.
// They return temporary owned data/resources; no call context, resource arena,
// sticky failure, configuration default or step/depth policy lives here.
template<class C, class P>
concept Component = CodecParcel<P> && requires {
    typename C::Status;
    typename C::Error;
    requires Error<typename C::Error, P, typename C::Status>;
} && requires(P parcel, std::size_t maximum,
        std::optional<std::string_view> text,
        std::optional<std::span<const std::int8_t>> bytes,
        std::optional<std::span<const std::int32_t>> ints,
        std::optional<std::span<const std::int64_t>> longs,
        std::optional<std::span<const float>> floats,
        std::optional<std::span<const double>> doubles,
        std::optional<std::span<const std::optional<std::string_view>>> strings,
        typename P::Binder binder) {
    { C::read_i8(parcel) } noexcept ->
        std::same_as<std::expected<std::int8_t, typename C::Error>>;
    { C::write_i8(parcel, std::int8_t{}) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::read_u16(parcel) } noexcept ->
        std::same_as<std::expected<std::uint16_t, typename C::Error>>;
    { C::write_u16(parcel, std::uint16_t{}) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::read_i32(parcel) } noexcept ->
        std::same_as<std::expected<std::int32_t, typename C::Error>>;
    { C::write_i32(parcel, std::int32_t{}) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::read_i64(parcel) } noexcept ->
        std::same_as<std::expected<std::int64_t, typename C::Error>>;
    { C::write_i64(parcel, std::int64_t{}) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::read_bool(parcel) } noexcept ->
        std::same_as<std::expected<bool, typename C::Error>>;
    { C::write_bool(parcel, bool{}) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::read_f32(parcel) } noexcept ->
        std::same_as<std::expected<float, typename C::Error>>;
    { C::write_f32(parcel, float{}) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::read_f64(parcel) } noexcept ->
        std::same_as<std::expected<double, typename C::Error>>;
    { C::write_f64(parcel, double{}) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::read_string(parcel, maximum) } noexcept ->
        std::same_as<std::expected<std::optional<std::string>, typename C::Error>>;
    { C::write_string(parcel, text, maximum) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::read_string8(parcel, maximum) } noexcept ->
        std::same_as<std::expected<std::optional<std::string>, typename C::Error>>;
    { C::write_string8(parcel, text, maximum) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::read_i8_array(parcel, maximum) } noexcept ->
        std::same_as<std::expected<std::optional<std::vector<std::int8_t>>, typename C::Error>>;
    { C::write_i8_array(parcel, bytes, maximum) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::read_i32_array(parcel, maximum) } noexcept ->
        std::same_as<std::expected<std::optional<std::vector<std::int32_t>>, typename C::Error>>;
    { C::write_i32_array(parcel, ints, maximum) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::read_i64_array(parcel, maximum) } noexcept ->
        std::same_as<std::expected<std::optional<std::vector<std::int64_t>>, typename C::Error>>;
    { C::write_i64_array(parcel, longs, maximum) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::read_f32_array(parcel, maximum) } noexcept ->
        std::same_as<std::expected<std::optional<std::vector<float>>, typename C::Error>>;
    { C::write_f32_array(parcel, floats, maximum) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::read_f64_array(parcel, maximum) } noexcept ->
        std::same_as<std::expected<std::optional<std::vector<double>>, typename C::Error>>;
    { C::write_f64_array(parcel, doubles, maximum) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::read_string_array(parcel, maximum, maximum, maximum) } noexcept ->
        std::same_as<std::expected<std::optional<std::vector<std::optional<std::string>>>, typename C::Error>>;
    { C::write_string_array(parcel, strings, maximum, maximum, maximum) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::read_binder(parcel) } noexcept ->
        std::same_as<std::expected<core::owned<typename P::Binder>, typename C::Error>>;
    { C::write_binder(parcel, binder) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::read_parcel_fd(parcel) } noexcept ->
        std::same_as<std::expected<core::owned<typename P::FileDescriptor>, typename C::Error>>;
    { C::write_parcel_fd(parcel, std::int32_t{}) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::read_status(parcel) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::write_status(parcel) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
    { C::position(parcel) } noexcept ->
        std::same_as<std::expected<std::int32_t, typename C::Error>>;
    { C::remaining(parcel) } noexcept ->
        std::same_as<std::expected<std::int32_t, typename C::Error>>;
    { C::seek(parcel, std::int32_t{}) } noexcept ->
        std::same_as<std::expected<void, typename C::Error>>;
};

template<class T>
concept Provider = ParcelProvider<T> && requires {
    typename T::Codec;
    requires Component<typename T::Codec, typename T::Parcel>;
};

template<class T>
concept Payload = std::is_object_v<T> && !std::is_volatile_v<T> &&
    std::is_standard_layout_v<std::remove_cv_t<T>> &&
    std::is_trivially_copyable_v<std::remove_cv_t<T>>;

// Generated wrappers only propagate the declared result error. They do not
// inspect native or frontend diagnostic fields, so they do not discover a
// provider through an error's private representation. The exact same class
// error type must be returned by result(operation) and invoke(entry, value,
// operation), and moving/copying it across the wrapper cannot throw.
template<class T>
concept InvocationResult = requires {
    typename T::error_type;
    requires std::same_as<T, std::expected<void, typename T::error_type>>;
    requires std::is_class_v<typename T::error_type>;
    requires std::is_nothrow_copy_constructible_v<typename T::error_type>;
    requires std::is_nothrow_move_constructible_v<typename T::error_type>;
    requires std::is_nothrow_destructible_v<typename T::error_type>;
};

template<class View, class Entry, class Value>
concept Invocation = core::Reference<View> && Payload<Value> &&
    requires(const View& call, Entry entry, Value& value, std::string_view operation) {
        { call.result(operation) } noexcept -> InvocationResult;
        { call.invoke(entry, value, operation) } noexcept -> std::same_as<decltype(call.result(operation))>;
    };

template<class Entry, class View, class Value>
concept Operation = Invocation<View, Entry, Value>;

} // namespace backend::contracts::os::Codec
