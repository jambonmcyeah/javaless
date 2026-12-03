#pragma once

#include <javaless/backend/parcel.hpp>

#include <concepts>
#include <expected>
#include <type_traits>

namespace jl::backend {

// A codec exports the actual value and error types crossing its boundary. Its
// error may be a variant of transport and format-specific failures; it need not
// have the ordinary scalar Parcel error's representation or constructors.
template<class Codec, class RequestedValue>
concept ParcelCodec = std::is_object_v<RequestedValue> &&
    !std::is_array_v<RequestedValue> && !std::is_const_v<RequestedValue> &&
    !std::is_volatile_v<RequestedValue> && requires {
        typename Codec::Value;
        typename Codec::Error;
        requires std::same_as<typename Codec::Value, RequestedValue>;
        sizeof(typename Codec::Value);
        sizeof(typename Codec::Error);
        requires std::is_nothrow_destructible_v<typename Codec::Value>;
        requires std::is_class_v<typename Codec::Error>;
        requires !std::is_const_v<typename Codec::Error>;
        requires !std::is_volatile_v<typename Codec::Error>;
        requires std::is_nothrow_destructible_v<typename Codec::Error>;
    };

// Optional provider association. Providers that only supply ordinary Parcel
// operations do not need this alias or any placeholder codec declaration.
template<class Provider, class Value>
using ParcelCodecFor = typename Provider::template ParcelCodec<Value>;

template<class Provider, class Value>
concept ParcelReadable = ParcelProvider<Provider> && requires {
    typename ParcelCodecFor<Provider, Value>;
    requires ParcelCodec<ParcelCodecFor<Provider, Value>, Value>;
} && requires(typename Provider::Parcel::Reader& reader) {
    { ParcelCodecFor<Provider, Value>::read(reader) } noexcept ->
        std::same_as<std::expected<Value, typename ParcelCodecFor<Provider, Value>::Error>>;
};

template<class Provider, class Value>
concept ParcelWritable = ParcelProvider<Provider> && requires {
    typename ParcelCodecFor<Provider, Value>;
    requires ParcelCodec<ParcelCodecFor<Provider, Value>, Value>;
} && requires(typename Provider::Parcel::Writer& writer, const Value& value) {
    { ParcelCodecFor<Provider, Value>::write(writer, value) } noexcept ->
        std::same_as<std::expected<void, typename ParcelCodecFor<Provider, Value>::Error>>;
};

} // namespace jl::backend
