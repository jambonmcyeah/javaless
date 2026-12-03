#pragma once

#include <backend/contracts/os/parcel.hpp>

#include <concepts>
#include <expected>
#include <type_traits>

namespace backend::contracts::os {

template<class Value>
concept ParcelValue = std::is_object_v<Value> && !std::is_array_v<Value> &&
    !std::is_const_v<Value> && !std::is_volatile_v<Value> && requires { sizeof(Value); } &&
    std::is_nothrow_destructible_v<Value>;

template<class Provider>
concept BundleProvider = ParcelProvider<Provider> && requires {
    typename Provider::Bundle;
    requires ParcelValue<typename Provider::Bundle>;
};

// A codec exports the actual error type crossing its boundary. Its
// error may be a variant of transport and format-specific failures; it need not
// have the ordinary scalar Parcel error's representation or constructors.
// The requested value is already supplied by the provider association and
// checked against the read/write results; no duplicate Value alias is needed.
template<class Codec>
concept ParcelCodec = requires {
        typename Codec::Error;
        sizeof(typename Codec::Error);
        requires std::is_class_v<typename Codec::Error>;
        requires !std::is_const_v<typename Codec::Error>;
        requires !std::is_volatile_v<typename Codec::Error>;
        requires std::is_nothrow_destructible_v<typename Codec::Error>;
    };

// Optional provider association. Providers that only supply ordinary Parcel
// operations do not need this alias or any placeholder codec declaration.
template<ParcelProvider Provider, ParcelValue Value>
using ParcelCodecFor = typename Provider::template ParcelCodec<Value>;

// Value comes first so callers can spell template<ParcelReadable<Provider> Value>.
template<class Value, class Provider>
concept ParcelReadable = ParcelProvider<Provider> && ParcelValue<Value> && requires {
    typename ParcelCodecFor<Provider, Value>;
    requires ParcelCodec<ParcelCodecFor<Provider, Value>>;
} && requires(typename Provider::Parcel& parcel) {
    { ParcelCodecFor<Provider, Value>::read(parcel) } noexcept ->
        std::same_as<std::expected<Value, typename ParcelCodecFor<Provider, Value>::Error>>;
};

template<class Value, class Provider>
concept ParcelWritable = ParcelProvider<Provider> && ParcelValue<Value> && requires {
    typename ParcelCodecFor<Provider, Value>;
    requires ParcelCodec<ParcelCodecFor<Provider, Value>>;
} && requires(typename Provider::Parcel& parcel, const Value& value) {
    { ParcelCodecFor<Provider, Value>::write(parcel, value) } noexcept ->
        std::same_as<std::expected<void, typename ParcelCodecFor<Provider, Value>::Error>>;
};

} // namespace backend::contracts::os
