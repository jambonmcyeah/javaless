#pragma once

#include <backend/contracts/os/parcel.hpp>
#include <backend/contracts/value_types.hpp>
#include <core/owned.hpp>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>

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

template<class T>
concept Error = std::is_nothrow_copy_constructible_v<T> &&
    std::is_nothrow_move_constructible_v<T> &&
    std::is_nothrow_copy_assignable_v<T> &&
    std::is_nothrow_move_assignable_v<T> &&
    std::is_nothrow_destructible_v<T> &&
    requires(T& error, const T& diagnostic, decltype(T::code) status, std::string_view operation) {
    requires Status<decltype(T::code)>;
    { T{status, operation} } noexcept -> std::same_as<T>;
    { error.code } -> std::same_as<decltype(T::code)&>;
    { diagnostic.operation() } noexcept -> std::same_as<std::string_view>;
    { diagnostic.operation_truncated() } noexcept -> std::same_as<bool>;
    { error.source_location } -> std::same_as<std::uint32_t&>;
    { error.position } -> std::same_as<std::int32_t&>;
    { error.parcel_error } -> std::same_as<std::optional<core::semantic::ParcelError>&>;
    { error.exception_code } -> std::same_as<std::int32_t&>;
    { error.service_specific_error } -> std::same_as<std::int32_t&>;
    { error.native_status } -> std::same_as<std::int32_t&>;
};

// Explicit resource bounds passed to the native component. The frontend owns
// their defaults and configuration validation; these fields carry quantities.
template<class T>
concept Limits = requires(T& limits) {
    { T{std::size_t{}, std::size_t{}, std::size_t{}, std::size_t{},
        std::size_t{}, std::uint32_t{}, std::uint32_t{}} } noexcept -> std::same_as<T>;
    { limits.max_total_bytes } -> std::same_as<std::size_t&>;
    { limits.max_string_bytes } -> std::same_as<std::size_t&>;
    { limits.max_array_elements } -> std::same_as<std::size_t&>;
    { limits.max_allocations } -> std::same_as<std::size_t&>;
    { limits.max_resources } -> std::same_as<std::size_t&>;
    { limits.max_depth } -> std::same_as<std::uint32_t&>;
    { limits.max_steps } -> std::same_as<std::uint32_t&>;
};

template<class T>
concept Binder = core::Reference<T> && requires(const T& binder) {
    { binder.valid() } noexcept -> std::same_as<bool>;
};

// A call borrows its Parcel and owns decoded values/resources through its
// associated core::owned<Call>. Copies retain identity only. Reset, failure and
// release invalidate decoded views, but never reset or roll back the Parcel.
template<class View, class C>
concept Call = core::Reference<View> && requires(const View& call, std::string_view operation) {
    typename C::Error;
    requires Error<typename C::Error>;
    typename C::Status;
    requires Status<typename C::Status>;
    typename C::Limits;
    requires Limits<typename C::Limits>;
    typename C::Binder;
    requires Binder<typename C::Binder>;
    { call.valid() } noexcept -> std::same_as<bool>;
    { call.reset() } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.result(operation) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.limits() } noexcept -> std::same_as<typename C::Limits>;
    { call.location(std::uint32_t{}) } noexcept -> std::same_as<void>;
    { call.read_i8() } noexcept -> std::same_as<std::expected<std::int8_t, typename C::Error>>;
    { call.write_i8(std::int8_t{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.read_u16() } noexcept -> std::same_as<std::expected<std::uint16_t, typename C::Error>>;
    { call.write_u16(std::uint16_t{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.read_i32() } noexcept -> std::same_as<std::expected<std::int32_t, typename C::Error>>;
    { call.write_i32(std::int32_t{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.read_i64() } noexcept -> std::same_as<std::expected<std::int64_t, typename C::Error>>;
    { call.write_i64(std::int64_t{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.read_bool() } noexcept -> std::same_as<std::expected<bool, typename C::Error>>;
    { call.write_bool(bool{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.read_f32() } noexcept -> std::same_as<std::expected<float, typename C::Error>>;
    { call.write_f32(float{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.read_f64() } noexcept -> std::same_as<std::expected<double, typename C::Error>>;
    { call.write_f64(double{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.read_string() } noexcept -> std::same_as<std::expected<std::optional<std::string_view>, typename C::Error>>;
    { call.write_string(std::optional<std::string_view>{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.read_string8() } noexcept -> std::same_as<std::expected<std::optional<std::string_view>, typename C::Error>>;
    { call.write_string8(std::optional<std::string_view>{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.copy_string(std::optional<std::string_view>{}) } noexcept -> std::same_as<std::expected<std::optional<std::string_view>, typename C::Error>>;
    { call.read_i8_array() } noexcept -> std::same_as<std::expected<std::optional<std::span<const std::int8_t>>, typename C::Error>>;
    { call.write_i8_array(std::optional<std::span<const std::int8_t>>{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.read_i32_array() } noexcept -> std::same_as<std::expected<std::optional<std::span<const std::int32_t>>, typename C::Error>>;
    { call.write_i32_array(std::optional<std::span<const std::int32_t>>{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.read_i64_array() } noexcept -> std::same_as<std::expected<std::optional<std::span<const std::int64_t>>, typename C::Error>>;
    { call.write_i64_array(std::optional<std::span<const std::int64_t>>{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.read_f32_array() } noexcept -> std::same_as<std::expected<std::optional<std::span<const float>>, typename C::Error>>;
    { call.write_f32_array(std::optional<std::span<const float>>{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.read_f64_array() } noexcept -> std::same_as<std::expected<std::optional<std::span<const double>>, typename C::Error>>;
    { call.write_f64_array(std::optional<std::span<const double>>{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.read_string_array() } noexcept -> std::same_as<std::expected<std::optional<std::span<const std::optional<std::string_view>>>, typename C::Error>>;
    { call.write_string_array(std::optional<std::span<const std::optional<std::string_view>>>{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.read_binder() } noexcept -> std::same_as<std::expected<typename C::Binder, typename C::Error>>;
    { call.write_binder(typename C::Binder{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.read_parcel_fd() } noexcept -> std::same_as<std::expected<std::int32_t, typename C::Error>>;
    { call.write_parcel_fd(std::int32_t{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.read_status() } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.write_status() } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.position() } noexcept -> std::same_as<std::expected<std::int32_t, typename C::Error>>;
    { call.remaining() } noexcept -> std::same_as<std::expected<std::int32_t, typename C::Error>>;
    { call.seek(std::int32_t{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.enter() } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.leave() } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.step() } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.allocate(std::uint64_t{}, std::uint64_t{}, std::uint32_t{}) } noexcept -> std::same_as<std::expected<void*, typename C::Error>>;
    { call.retain(std::size_t{}, std::uint32_t{}) } noexcept -> std::same_as<std::expected<void*, typename C::Error>>;
    { call.check_count(std::int32_t{}, std::uint32_t{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { call.fail(C::Status::invalid_value(), std::uint32_t{}, std::int32_t{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
};

template<class C, class ParcelView>
concept Component = os::Parcel<ParcelView> && requires {
    typename C::Status;
    requires Status<typename C::Status>;
    typename C::Error;
    requires Error<typename C::Error>;
    requires std::same_as<decltype(C::Error::code), typename C::Status>;
    typename C::Limits;
    requires Limits<typename C::Limits>;
    typename C::Call;
    requires Call<typename C::Call, C>;
} && requires(ParcelView parcel, typename C::Limits limits) {
    { C::Call::create(parcel, limits) } noexcept ->
        std::same_as<std::expected<core::owned<typename C::Call>, typename C::Error>>;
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

// Generated operations constrain the expression they actually use. Neither the
// native entry signature nor its handle/status representation leaks into this
// portable seam. The entry result must preserve the call's exact error type.
template<class View, class Entry, class Value>
concept Invocation = core::Reference<View> && Payload<Value> &&
    requires(const View& call, Entry entry, Value& value, std::string_view operation) {
        typename decltype(call.result(operation))::error_type;
        requires Error<typename decltype(call.result(operation))::error_type>;
        { call.result(operation) } noexcept -> std::same_as<
            std::expected<void, typename decltype(call.result(operation))::error_type>>;
        { call.invoke(entry, value, operation) } noexcept -> std::same_as<decltype(call.result(operation))>;
    };

template<class Entry, class View, class Value>
concept Operation = Invocation<View, Entry, Value>;

} // namespace backend::contracts::os::Codec
