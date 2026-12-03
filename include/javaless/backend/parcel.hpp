#pragma once

#include <javaless/core/parcel_semantics.hpp>
#include <javaless/core/ref.hpp>

#include <concepts>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace jl::backend {

template<class Owner>
concept Parcel = std::is_nothrow_default_constructible_v<Owner> &&
    std::is_nothrow_move_constructible_v<Owner> && std::is_nothrow_move_assignable_v<Owner> &&
    std::is_nothrow_destructible_v<Owner> && !std::is_copy_constructible_v<Owner> &&
    (!enable_resource_ref<Owner> || ResourceReferenceOwner<Owner>) &&
    requires(std::span<const std::uint8_t> bytes) {
        typename Owner::Domain;
        requires (!semantic::is_frontend_domain<typename Owner::Domain>);
        { Owner::create() } noexcept -> std::same_as<std::expected<Owner, semantic::ParcelError<typename Owner::Domain>>>;
        { Owner::from_bytes(bytes) } noexcept -> std::same_as<std::expected<Owner, semantic::ParcelError<typename Owner::Domain>>>;
    };

template<class Reader, class Owner>
concept ParcelReader = Parcel<Owner> &&
    std::is_nothrow_constructible_v<Reader, ref<const Owner>> &&
    std::is_nothrow_destructible_v<Reader> &&
    requires(Reader& reader, const Reader& constant, std::int32_t position, std::size_t maximum) {
        typename Reader::Domain;
        requires std::same_as<typename Reader::Domain, typename Owner::Domain>;
        { constant.position() } noexcept -> std::same_as<std::int32_t>;
        { constant.size() } noexcept -> std::same_as<std::int32_t>;
        { reader.set_position(position) } noexcept -> std::same_as<std::expected<void, semantic::ParcelError<typename Owner::Domain>>>;
        { reader.skip_bytes(std::int64_t{}) } noexcept -> std::same_as<std::expected<void, semantic::ParcelError<typename Owner::Domain>>>;
        { reader.read_i32() } noexcept -> std::same_as<std::expected<std::int32_t, semantic::ParcelError<typename Owner::Domain>>>;
        { reader.read_i64() } noexcept -> std::same_as<std::expected<std::int64_t, semantic::ParcelError<typename Owner::Domain>>>;
        { reader.read_bool() } noexcept -> std::same_as<std::expected<bool, semantic::ParcelError<typename Owner::Domain>>>;
        { reader.read_float() } noexcept -> std::same_as<std::expected<float, semantic::ParcelError<typename Owner::Domain>>>;
        { reader.read_double() } noexcept -> std::same_as<std::expected<double, semantic::ParcelError<typename Owner::Domain>>>;
        { reader.read_string(maximum) } noexcept -> std::same_as<std::expected<std::optional<std::string>, semantic::ParcelError<typename Owner::Domain>>>;
    };

template<class Writer, class Owner>
concept ParcelWriter = Parcel<Owner> &&
    std::is_nothrow_constructible_v<Writer, ref<const Owner>> &&
    std::is_nothrow_destructible_v<Writer> &&
    requires(Writer& writer, const Writer& constant, std::int32_t position,
             std::optional<std::string_view> text, std::size_t maximum) {
        typename Writer::Domain;
        requires std::same_as<typename Writer::Domain, typename Owner::Domain>;
        { constant.position() } noexcept -> std::same_as<std::int32_t>;
        { constant.size() } noexcept -> std::same_as<std::int32_t>;
        { writer.set_position(position) } noexcept -> std::same_as<std::expected<void, semantic::ParcelError<typename Owner::Domain>>>;
        { writer.write_i32(position) } noexcept -> std::same_as<std::expected<void, semantic::ParcelError<typename Owner::Domain>>>;
        { writer.write_i64(std::int64_t{}) } noexcept -> std::same_as<std::expected<void, semantic::ParcelError<typename Owner::Domain>>>;
        { writer.write_bool(bool{}) } noexcept -> std::same_as<std::expected<void, semantic::ParcelError<typename Owner::Domain>>>;
        { writer.write_float(float{}) } noexcept -> std::same_as<std::expected<void, semantic::ParcelError<typename Owner::Domain>>>;
        { writer.write_double(double{}) } noexcept -> std::same_as<std::expected<void, semantic::ParcelError<typename Owner::Domain>>>;
        { writer.write_string(text, maximum) } noexcept -> std::same_as<std::expected<void, semantic::ParcelError<typename Owner::Domain>>>;
    };

template<class Provider>
concept ParcelProvider = requires {
    typename Provider::Parcel;
    requires Parcel<typename Provider::Parcel>;
    requires ParcelReader<typename Provider::Parcel::Reader, typename Provider::Parcel>;
    requires ParcelWriter<typename Provider::Parcel::Writer, typename Provider::Parcel>;
};

} // namespace jl::backend
