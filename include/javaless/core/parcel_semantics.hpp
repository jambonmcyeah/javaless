#pragma once

#include <javaless/core/build.hpp>
#include <javaless/core/domain.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string_view>
#include <type_traits>
#include <utility>

namespace jl::semantic {

namespace detail { struct ParcelCodeAccess; }

template<class Domain>
class [[clang::trivial_abi]] ParcelErrorCode final {
public:
    [[nodiscard]] static constexpr ParcelErrorCode null_parcel() noexcept { return ParcelErrorCode(Value::null_parcel); }
    [[nodiscard]] static constexpr ParcelErrorCode invalid_argument() noexcept { return ParcelErrorCode(Value::invalid_argument); }
    [[nodiscard]] static constexpr ParcelErrorCode out_of_bounds() noexcept { return ParcelErrorCode(Value::out_of_bounds); }
    [[nodiscard]] static constexpr ParcelErrorCode data_changed() noexcept { return ParcelErrorCode(Value::data_changed); }
    [[nodiscard]] static constexpr ParcelErrorCode invalid_data() noexcept { return ParcelErrorCode(Value::invalid_data); }
    [[nodiscard]] static constexpr ParcelErrorCode allocation_limit() noexcept { return ParcelErrorCode(Value::allocation_limit); }
    [[nodiscard]] static constexpr ParcelErrorCode native_failure() noexcept { return ParcelErrorCode(Value::native_failure); }
    [[clang::always_inline]] friend inline constexpr bool operator==(ParcelErrorCode, ParcelErrorCode) noexcept = default;

private:
    friend struct detail::ParcelCodeAccess;
    enum class Value {
        null_parcel, invalid_argument, out_of_bounds, data_changed,
        invalid_data, allocation_limit, native_failure, count,
    };
    explicit constexpr ParcelErrorCode(Value value) noexcept : value_(value) {}
    Value value_;
};

namespace detail {
struct ParcelCodeAccess final {
    template<class Code>
    [[nodiscard]] [[clang::always_inline]] static inline constexpr auto ordinal(Code code) noexcept {
        return std::to_underlying(code.value_);
    }
    template<class Code>
    [[nodiscard]] static constexpr std::size_t count() noexcept {
        return static_cast<std::size_t>(Code::Value::count);
    }
    template<class To, class From>
    [[nodiscard]] [[clang::always_inline]] static inline constexpr ParcelErrorCode<To> translate(
        ParcelErrorCode<From> code) noexcept {
        return ParcelErrorCode<To>(static_cast<typename ParcelErrorCode<To>::Value>(code.value_));
    }
};
} // namespace detail

template<class Domain>
struct ParcelError {
    ParcelErrorCode<Domain> code;
    std::int32_t native_status;
    std::int32_t position;
    const char* detail; // Implementation-owned static text; never an allocated diagnostic.

    [[nodiscard]] [[clang::always_inline]] inline std::string_view message() const noexcept {
        return detail ? detail : "";
    }
};

template<class From, class To>
[[nodiscard]] consteval bool parcel_codes_correspond() noexcept {
    using F = ParcelErrorCode<From>;
    using T = ParcelErrorCode<To>;
    constexpr std::array from{F::null_parcel(), F::invalid_argument(), F::out_of_bounds(),
        F::data_changed(), F::invalid_data(), F::allocation_limit(), F::native_failure()};
    constexpr std::array to{T::null_parcel(), T::invalid_argument(), T::out_of_bounds(),
        T::data_changed(), T::invalid_data(), T::allocation_limit(), T::native_failure()};
    if (from.size() != detail::ParcelCodeAccess::count<F>() ||
        to.size() != detail::ParcelCodeAccess::count<T>() || from.size() != to.size()) return false;
    for (std::size_t index = 0; index < from.size(); ++index) {
        if (detail::ParcelCodeAccess::ordinal(from[index]) != detail::ParcelCodeAccess::ordinal(to[index])) return false;
    }
    return true;
}

template<class To, class From>
[[nodiscard]] [[clang::always_inline]] inline constexpr ParcelError<To> map_parcel_error(
    ParcelError<From> error) noexcept {
    static_assert(parcel_codes_correspond<From, To>());
    return {detail::ParcelCodeAccess::translate<To>(error.code),
        error.native_status, error.position, error.detail};
}

template<class To, class Value, class From>
[[nodiscard]] [[clang::always_inline]] inline std::expected<Value, ParcelError<To>> map_parcel_result(
    std::expected<Value, ParcelError<From>> result) noexcept {
    if (!result) return std::unexpected(map_parcel_error<To>(result.error()));
    if constexpr (std::is_void_v<Value>) return {};
    else return std::move(*result);
}

} // namespace jl::semantic
