#pragma once

#include <backend/contracts/os/parcel.hpp>

#include <concepts>
#include <cstdint>
#include <expected>
#include <type_traits>

namespace backend::contracts::os {

// Codec transport extends the ordinary Parcel seam with acquired resources
// and decoded native status headers. The selected Parcel owns these canonical
// types. A scalar-only Parcel need not supply this extension.
template<class T>
concept ParcelBinder = core::Reference<T> && requires(const T& value) {
    { value.valid() } noexcept -> std::same_as<bool>;
};

// descriptor() is the process-local numeric file descriptor carried by the
// stable C ABI; -1 is its nullable sentinel. The owner closes a nonnegative
// descriptor. Merely reading/copying this view never duplicates or closes it.
template<class T>
concept ParcelFileDescriptor = core::Reference<T> && requires(const T& value) {
    { value.valid() } noexcept -> std::same_as<bool>;
    { value.descriptor() } noexcept -> std::same_as<std::int32_t>;
};

// These integers are preserved native diagnostics, not a frontend enum or a
// portable classification of remote exceptions. No native status object escapes.
template<class T>
concept ParcelStatusHeader = std::is_nothrow_copy_constructible_v<T> &&
    std::is_nothrow_move_constructible_v<T> && std::is_nothrow_destructible_v<T> &&
    requires(const T& value) {
        { value.ok } -> std::same_as<const bool&>;
        { value.exception_code } -> std::same_as<const std::int32_t&>;
        { value.service_specific_error } -> std::same_as<const std::int32_t&>;
        { value.native_status } -> std::same_as<const std::int32_t&>;
    };

template<class P>
concept CodecParcel = Parcel<P> && requires {
    typename P::Binder;
    typename P::FileDescriptor;
    typename P::StatusHeader;
    requires ParcelBinder<typename P::Binder>;
    requires ParcelFileDescriptor<typename P::FileDescriptor>;
    requires ParcelStatusHeader<typename P::StatusHeader>;
} && requires(const P& parcel, typename P::Binder binder, std::int32_t descriptor, const char* detail) {
    // Common wire preflight can describe a local transport bound failure using
    // the selected component's code. Zero native_status means no native call.
    { typename P::Error{P::ErrorCode::out_of_bounds(), std::int32_t{}, std::int32_t{}, detail} } noexcept ->
        std::same_as<typename P::Error>;
    { parcel.read_binder() } noexcept ->
        std::same_as<std::expected<core::owned<typename P::Binder>, typename P::Error>>;
    { parcel.write_binder(binder) } noexcept -> std::same_as<std::expected<void, typename P::Error>>;
    { parcel.read_file_descriptor() } noexcept ->
        std::same_as<std::expected<core::owned<typename P::FileDescriptor>, typename P::Error>>;
    { parcel.write_file_descriptor(descriptor) } noexcept -> std::same_as<std::expected<void, typename P::Error>>;
    { parcel.read_status_header() } noexcept -> std::same_as<std::expected<typename P::StatusHeader, typename P::Error>>;
    { parcel.write_no_exception() } noexcept -> std::same_as<std::expected<void, typename P::Error>>;
};

} // namespace backend::contracts::os
