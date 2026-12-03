#pragma once

#include <javaless/core/build.hpp>

#include <cstdint>
#include <string_view>

namespace jl::semantic {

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
    enum class Value { null_parcel, invalid_argument, out_of_bounds, data_changed, invalid_data, allocation_limit, native_failure };
    explicit constexpr ParcelErrorCode(Value value) noexcept : value_(value) {}
    Value value_;
};

template<class CodeValue = ParcelErrorCode>
struct ParcelError {
    using Code = CodeValue;
    Code code;
    std::int32_t native_status;
    std::int32_t position;
    const char* detail; // Implementation-owned static text; outlives every copied error.

    [[nodiscard]] [[clang::always_inline]] inline std::string_view message() const noexcept {
        return detail ? detail : "";
    }
};

} // namespace jl::semantic
