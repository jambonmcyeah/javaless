#pragma once

#include <javaless/backend/backend.hpp>
#include <javaless/backend/selected.hpp>

namespace jl::os {

template<backend::Backend T = DefaultBackend>
    requires backend::ParcelProvider<T>
using ParcelErrorCode = semantic::ParcelErrorCode<semantic::FrontendDomain<T>>;
template<backend::Backend T = DefaultBackend>
    requires backend::ParcelProvider<T>
using ParcelError = semantic::ParcelError<semantic::FrontendDomain<T>>;

// The public owner follows Java Parcel's shared mutable cursor. Each operation
// obtains a fresh bounded backend view, so writes between reads are permitted.
// Const ownership does not freeze the parcel's data; callers serialize access.
template<backend::Backend T = DefaultBackend>
    requires backend::ParcelProvider<T>
class [[clang::trivial_abi]] Parcel final {
    using Owner = typename T::Parcel;
    using Reader = typename Owner::Reader;
    using Writer = typename Owner::Writer;
    using Domain = semantic::FrontendDomain<T>;
    template<class V> using Result = std::expected<V, ParcelError<T>>;

public:
    inline static constexpr bool enable_resource_ref = ResourceReferenceOwner<Owner>;

    Parcel() noexcept = default;
    ~Parcel() noexcept = default;
    Parcel(const Parcel&) noexcept = delete;
    Parcel& operator=(const Parcel&) noexcept = delete;
    Parcel(Parcel&&) noexcept = default;
    Parcel& operator=(Parcel&&) noexcept = default;
    explicit Parcel(borrowed<Parcel> source) noexcept requires ResourceReferenceOwner<Owner>
        : owner_(source(&Parcel::owner_)) {}

    [[nodiscard]] static Result<Parcel> obtain() noexcept {
        auto owner = Owner::create();
        if (!owner) return std::unexpected(semantic::map_parcel_error<Domain>(owner.error()));
        return Parcel{std::move(*owner)};
    }
    [[nodiscard]] static Result<Parcel> from_bytes(std::span<const std::uint8_t> bytes) noexcept {
        auto owner = Owner::from_bytes(bytes);
        if (!owner) return std::unexpected(semantic::map_parcel_error<Domain>(owner.error()));
        return Parcel{std::move(*owner)};
    }

    [[nodiscard]] [[clang::always_inline]] inline std::int32_t data_position() const noexcept { return reader().position(); }
    [[nodiscard]] [[clang::always_inline]] inline std::int32_t data_size() const noexcept { return reader().size(); }
    [[nodiscard]] [[clang::always_inline]] inline Result<void> set_data_position(std::int32_t position) const noexcept {
        return semantic::map_parcel_result<Domain>(writer().set_position(position));
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<void> skip_bytes(std::int64_t bytes) const noexcept {
        return semantic::map_parcel_result<Domain>(reader().skip_bytes(bytes));
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<std::int32_t> read_int() const noexcept {
        return semantic::map_parcel_result<Domain>(reader().read_i32());
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<std::int64_t> read_long() const noexcept {
        return semantic::map_parcel_result<Domain>(reader().read_i64());
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<bool> read_boolean() const noexcept {
        return semantic::map_parcel_result<Domain>(reader().read_bool());
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<float> read_float() const noexcept {
        return semantic::map_parcel_result<Domain>(reader().read_float());
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<double> read_double() const noexcept {
        return semantic::map_parcel_result<Domain>(reader().read_double());
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<std::optional<std::string>> read_string(
        std::size_t maximum_bytes = 1024 * 1024) const noexcept {
        return semantic::map_parcel_result<Domain>(reader().read_string(maximum_bytes));
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<void> write_int(std::int32_t value) const noexcept {
        return semantic::map_parcel_result<Domain>(writer().write_i32(value));
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<void> write_long(std::int64_t value) const noexcept {
        return semantic::map_parcel_result<Domain>(writer().write_i64(value));
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<void> write_boolean(bool value) const noexcept {
        return semantic::map_parcel_result<Domain>(writer().write_bool(value));
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<void> write_float(float value) const noexcept {
        return semantic::map_parcel_result<Domain>(writer().write_float(value));
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<void> write_double(double value) const noexcept {
        return semantic::map_parcel_result<Domain>(writer().write_double(value));
    }
    [[nodiscard]] [[clang::always_inline]] inline Result<void> write_string(
        std::optional<std::string_view> value, std::size_t maximum_bytes = 1024 * 1024) const noexcept {
        return semantic::map_parcel_result<Domain>(writer().write_string(value, maximum_bytes));
    }

private:
    explicit Parcel(Owner owner) noexcept : owner_(std::move(owner)) {}
    [[nodiscard]] [[clang::always_inline]] inline Reader reader() const noexcept { return Reader{ref<const Owner>{owner_}}; }
    [[nodiscard]] [[clang::always_inline]] inline Writer writer() const noexcept { return Writer{ref<const Owner>{owner_}}; }
    Owner owner_;
};

} // namespace jl::os
